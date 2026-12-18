/* =================================================== */
/*                INCLUDES / DEFINES                   */
/* --------------------------------------------------- */
#include "include/SW_datastructs.h"
#include "include/filefuncs.h"  // for LogError
#include "include/generic.h"    // for Bool, swTRUE, EQ_w_tol, isnull, LOGERROR
#include "include/myMemory.h"   // for Mem_Malloc
#include "include/SW_Defines.h" // for deg_to_rad, sw_converter_t
#include <float.h>              // for DBL_MAX
#include <limits.h>             // for UINT_MAX
#include <math.h>               // for cos, fabs, floor, sqrt
#include <stdint.h>             // for SIZE_MAX
#include <stdlib.h>             // for free

#if defined(SWNETCDF) && defined(SWUDUNITS)
#include <udunits2.h> // for cv_convert_double
#endif

/* =================================================== */
/*             Local Function Definitions              */
/* --------------------------------------------------- */

/**
@brief Wrap a longitude or a longitude difference to [-180, 180)

@param[in] lon Longitude or longitude difference [degree]

@return Equivalent value in [-180, 180) [degree]
*/
static double wrapLon(double lon) {
    return lon - 360. * floor((lon + 180.) / 360.);
}

/**
@brief Squared distance between a point and a query point

Euclidean distance for projected coordinates; for geographic coordinates,
distance of a local equirectangular projection at the latitude of the
query point, i.e., longitude differences are wrapped to [-180, 180) and
multiplied by the cosine of the query latitude.

@param[in] coords Latitude/y and longitude/x of a point
@param[in] queryCoords Latitude/y and longitude/x of the query point
@param[in] isGeo Coordinates are geographic (otherwise, projected)
@param[in] cosLat Cosine of the latitude of the query point
    (used only if `isGeo`)

@return Squared distance [degree^2] (geographic) or
    [squared coordinate units] (projected)
*/
static double sqDist(
    const double coords[], const double queryCoords[], Bool isGeo, double cosLat
) {
    const double yDiff = coords[0] - queryCoords[0];
    const double xDiff = (isGeo) ?
                             cosLat * wrapLon(coords[1] - queryCoords[1]) :
                             coords[1] - queryCoords[1];

    return yDiff * yDiff + xDiff * xDiff;
}

/**
@brief Smallest distance along longitude from a query longitude to the
longitudes of the other side of a KD-tree split (longitude wraps)

The longitudes of one side of a split lie in [-180, split], those of the
other side in [split, 180).

@param[in] queryLon Longitude of the query point in [-180, 180) [degree]
@param[in] splitLon Longitude of the split in [-180, 180) [degree]

@return Smallest longitude difference [degree] to the side of the split
    that does not contain the query point
*/
static double lonDistToOtherSide(double queryLon, double splitLon) {
    double direct;
    double wrapped;

    if (queryLon < splitLon) {
        /* Other side: [splitLon, 180) */
        direct = splitLon - queryLon;
        wrapped = queryLon + 180.;
    } else {
        /* Other side: [-180, splitLon] */
        direct = queryLon - splitLon;
        wrapped = 180. - queryLon;
    }

    return (direct < wrapped) ? direct : wrapped;
}

/**
@brief Median of three values

@param[in] a First value
@param[in] b Second value
@param[in] c Third value

@return Median of the three values
*/
static double median3(double a, double b, double c) {
    if (a < b) {
        if (b < c) {
            return b;
        }
        return (a < c) ? c : a;
    }

    if (a < c) {
        return a;
    }
    return (b < c) ? c : b;
}

/**
@brief Swap two KD-tree nodes (contents)

@param[in,out] nodeOne First node
@param[in,out] nodeTwo Second node
*/
static void swapNodes(SW_KD_NODE *nodeOne, SW_KD_NODE *nodeTwo) {
    const SW_KD_NODE temp = *nodeOne;
    *nodeOne = *nodeTwo;
    *nodeTwo = temp;
}

/**
@brief Partially sort nodes so that the n-th node holds the value that it
would hold if all nodes were sorted by one coordinate

Nodes before the n-th node have coordinates up to, nodes after the n-th node
from the coordinate of the n-th node on.
Quickselect (FIND of Hoare 1961) with a median-of-three pivot and a
three-way partition (cf. Bentley & McIlroy 1993), i.e.,
linear time on average, also for presorted coordinates and duplicates
(e.g., regular grids), and constant stack depth.

Coordinates are compared exactly, i.e., not with `LT()` and `GT()`, because
equality within a tolerance is not transitive. Thus, these macros would not
sort values close to the pivot, but `searchNearest()` requires that
each split correctly separates the coordinates of its two sides.

@param[in,out] nodes Array of nodes
@param[in] begin First node of the range to partition
@param[in] end One past the last node of the range to partition
@param[in] nth Position (within the range) of the node to select
@param[in] axis Coordinate to sort by (0, latitude/y; 1, longitude/x)
*/
static void selectNth(
    SW_KD_NODE *nodes, size_t begin, size_t end, size_t nth, int axis
) {
    size_t lessEnd;
    size_t greaterBegin;
    size_t pos;
    double pivot;
    double value;

    while (end - begin > 1) {
        pivot = median3(
            nodes[begin].coords[axis],
            nodes[begin + (end - begin) / 2].coords[axis],
            nodes[end - 1].coords[axis]
        );

        /* Three-way partition:
           [begin, lessEnd) < pivot; [lessEnd, greaterBegin) == pivot;
           [greaterBegin, end) > pivot */
        lessEnd = begin;
        pos = begin;
        greaterBegin = end;

        while (pos < greaterBegin) {
            value = nodes[pos].coords[axis];

            if (value < pivot) {
                swapNodes(&nodes[lessEnd], &nodes[pos]);
                lessEnd++;
                pos++;
            } else if (value > pivot) {
                greaterBegin--;
                swapNodes(&nodes[pos], &nodes[greaterBegin]);
            } else {
                pos++;
            }
        }

        if (nth < lessEnd) {
            end = lessEnd;
        } else if (nth >= greaterBegin) {
            begin = greaterBegin;
        } else {
            return; /* n-th node holds the pivot value */
        }
    }
}

/**
@brief Construct a balanced KD-tree from a range of nodes

The median node (by latitude/y at even depths and longitude/x at odd depths)
becomes the root of the subtree; nodes before it form the left subtree
and nodes after it the right subtree (KD-tree of Bentley 1975, with median
splits as in Friedman et al. 1977).

@param[in,out] nodes Array of nodes that are reordered and linked
@param[in] begin First node of the range
@param[in] end One past the last node of the range
@param[in] depth Depth of the subtree root within the tree

@return Root node of the subtree (NULL for an empty range)
*/
// NOLINTBEGIN(misc-no-recursion)
static SW_KD_NODE *constructTree(
    SW_KD_NODE *nodes, size_t begin, size_t end, int depth
) {
    size_t middle;

    if (begin >= end) {
        return NULL;
    }

    middle = begin + (end - begin) / 2;
    selectNth(nodes, begin, end, middle, depth % KD_NDIMS);

    /* Each subtree only reorders its own range; thus, links stay valid */
    nodes[middle].left = constructTree(nodes, begin, middle, depth + 1);
    nodes[middle].right = constructTree(nodes, middle + 1, end, depth + 1);

    return &nodes[middle];
}

/**
@brief Recursively search a KD-tree for the node nearest to a query point

The search descends first into the side of a split that contains the
query point, and into the other side only if that side can contain a
point nearer than the nearest one so far (Friedman et al. 1977); the bound
is exact also for longitude splits (longitude wraps).

Distances are compared exactly, i.e., not with `LT()`: they are squared; thus,
the absolute tolerance `D_DELTA` (about 2e-15) would correspond to a distance
of about 5e-8 coordinate units, and a node with a slightly smaller distance
could be missed.

@param[in] node Current node
@param[in] queryCoords Latitude/y and longitude/x of the query point
    (longitude normalized to [-180, 180))
@param[in] depth Depth of the current node within the tree
@param[in] isGeo Coordinates are geographic (otherwise, projected)
@param[in] cosLat Cosine of the latitude of the query point
@param[in,out] bestNode Nearest node so far
@param[in,out] bestSqDist Squared distance to the nearest node so far
*/
static void searchNearest(
    const SW_KD_NODE *node,
    const double queryCoords[],
    int depth,
    Bool isGeo,
    double cosLat,
    const SW_KD_NODE **bestNode,
    double *bestSqDist
) {
    const int axis = depth % KD_NDIMS;
    Bool goLeft;
    double currSqDist;
    double distOtherSide;

    if (isnull(node)) {
        return;
    }

    goLeft = (Bool) (queryCoords[axis] < node->coords[axis]);

    searchNearest(
        (goLeft) ? node->left : node->right,
        queryCoords,
        depth + 1,
        isGeo,
        cosLat,
        bestNode,
        bestSqDist
    );

    currSqDist = sqDist(node->coords, queryCoords, isGeo, cosLat);

    if (currSqDist < *bestSqDist) {
        *bestNode = node;
        *bestSqDist = currSqDist;
    }

    /* Smallest distance from the query point to the other side */
    distOtherSide =
        (isGeo && axis == 1) ?
            cosLat * lonDistToOtherSide(queryCoords[1], node->coords[1]) :
            fabs(queryCoords[axis] - node->coords[axis]);

    if (distOtherSide * distOtherSide < *bestSqDist) {
        searchNearest(
            (goLeft) ? node->right : node->left,
            queryCoords,
            depth + 1,
            isGeo,
            cosLat,
            bestNode,
            bestSqDist
        );
    }
}

// NOLINTEND(misc-no-recursion)

/**
@brief Coordinates of an input site or grid cell center

@param[in] tree KD-tree with input coordinates
@param[in] yIndex Site index or grid row
@param[in] xIndex Grid column (ignored for sites)
@param[out] coords Latitude/y and longitude/x
*/
static void getCoords(
    const SW_KD_TREE *tree, size_t yIndex, size_t xIndex, double coords[]
) {
    size_t yPos = yIndex;
    size_t xPos = xIndex;

    if (tree->isInDomDiscrete) {
        xPos = yIndex;
    } else if (tree->has2DCoordVars) {
        yPos = xPos = yIndex * tree->xSize + xIndex;
    }

    coords[0] = tree->yCoords[yPos];
    coords[1] = tree->xCoords[xPos];
}

/**
@brief Is a query point at least as near to a cell center as to another
(neighboring) cell center, within the spatial tolerance?

@param[in] tree KD-tree with input coordinates
@param[in] queryCoords Latitude/y and longitude/x of the query point
@param[in] cosLat Cosine of the latitude of the query point
@param[in] distCell Distance from the query point to the cell center
@param[in] neighbor Latitude/y and longitude/x of the other cell center

@return swTRUE if the cell center is not farther away than the other cell
    center plus the spatial tolerance
*/
static Bool isNearerThan(
    const SW_KD_TREE *tree,
    const double queryCoords[],
    double cosLat,
    double distCell,
    const double neighbor[]
) {
    const double distNeighbor =
        sqrt(sqDist(neighbor, queryCoords, tree->inPrimCRSIsGeo, cosLat));

    return (Bool) (distCell <= distNeighbor + tree->spatialTol);
}

/**
@brief Is a query point within a grid cell of a gridded input?

The query point is within a cell if the cell center is (within the spatial
tolerance) at least as near as the centers of the neighboring cells along
rows and columns; at the edge of the grid, a missing neighbor is replaced by
the mirror image of the opposite neighbor, i.e., a cell extends half a cell
beyond its center also at the edge of the grid. For a grid with one row
(column), cells are assumed to extend across the row (column) by as many
units (degrees) as along it, i.e., by half of the coordinate difference to the
neighboring cell.

@param[in] tree KD-tree of a gridded input with more than one cell
@param[in] row Row of the cell
@param[in] col Column of the cell
@param[in] queryCoords Latitude/y and longitude/x of the query point
    (longitude normalized to [-180, 180))
@param[in] cosLat Cosine of the latitude of the query point

@return swTRUE if the query point is within the cell
*/
static Bool isInGridCell(
    const SW_KD_TREE *tree,
    size_t row,
    size_t col,
    const double queryCoords[],
    double cosLat
) {
    const Bool isGeo = tree->inPrimCRSIsGeo;
    const size_t sizes[KD_NDIMS] = {tree->ySize, tree->xSize};
    const size_t pos[KD_NDIMS] = {row, col};

    double cell[KD_NDIMS];
    double neighbor[KD_NDIMS];
    double step[KD_NDIMS];
    double distCell;
    size_t nbPos[KD_NDIMS];
    int axis;
    int dir;
    int sign;
    Bool hasNeighbor;

    getCoords(tree, row, col, cell);
    distCell = sqrt(sqDist(cell, queryCoords, isGeo, cosLat));

    for (axis = 0; axis < KD_NDIMS; axis++) {
        if (sizes[axis] > 1) {
            for (dir = -1; dir <= 1; dir += 2) {
                /* Neighbor, or the opposite neighbor (for the mirror image) */
                nbPos[0] = row;
                nbPos[1] = col;

                if (dir < 0) {
                    hasNeighbor = (Bool) (pos[axis] > 0);
                    nbPos[axis] = (hasNeighbor) ? pos[axis] - 1 : pos[axis] + 1;
                } else {
                    hasNeighbor = (Bool) (pos[axis] + 1 < sizes[axis]);
                    nbPos[axis] = (hasNeighbor) ? pos[axis] + 1 : pos[axis] - 1;
                }

                getCoords(tree, nbPos[0], nbPos[1], neighbor);

                if (!hasNeighbor) {
                    /* Mirror image of the opposite neighbor */
                    neighbor[0] = 2. * cell[0] - neighbor[0];
                    neighbor[1] =
                        cell[1] + ((isGeo) ? wrapLon(cell[1] - neighbor[1]) :
                                             cell[1] - neighbor[1]);
                }

                if (!isNearerThan(
                        tree, queryCoords, cosLat, distCell, neighbor
                    )) {
                    return swFALSE;
                }
            }
        } else {
            /* One row (column): neighbor along the other axis */
            nbPos[0] = row;
            nbPos[1] = col;
            nbPos[1 - axis] =
                (pos[1 - axis] > 0) ? pos[1 - axis] - 1 : pos[1 - axis] + 1;
            getCoords(tree, nbPos[0], nbPos[1], neighbor);

            step[0] = neighbor[0] - cell[0];
            step[1] = (isGeo) ? wrapLon(neighbor[1] - cell[1]) :
                                neighbor[1] - cell[1];

            /* Virtual neighbors across the row (column): rotate the step to
               the neighbor along the row (column) by +/-90 degrees */
            for (sign = -1; sign <= 1; sign += 2) {
                neighbor[0] = cell[0] + sign * step[1];
                neighbor[1] = cell[1] - sign * step[0];

                if (!isNearerThan(
                        tree, queryCoords, cosLat, distCell, neighbor
                    )) {
                    return swFALSE;
                }
            }
        }
    }

    return swTRUE;
}

/**
@brief Copy input coordinates, convert units (projected) or normalize
longitude (geographic)

@param[in] src Coordinate values
@param[in] nVals Number of values
@param[in] isLon Values are longitudes (normalized if `isGeo`)
@param[in] isGeo Coordinates are geographic (otherwise, projected)
@param[in] conv Unit converter (projected coordinates; NULL if none)
@param[out] dest Resulting array (allocated here)
@param[out] LogInfo Holds information on warnings and errors
*/
static void copyCoords(
    const double *src,
    size_t nVals,
    Bool isLon,
    Bool isGeo,
    sw_converter_t *conv,
    double **dest,
    LOG_INFO *LogInfo
) {
    size_t index;

    *dest =
        (double *) Mem_Malloc(sizeof(double) * nVals, "copyCoords", LogInfo);
    if (LogInfo->stopRun) {
        return; /* Exit function prematurely due to error */
    }

    for (index = 0; index < nVals; index++) {
        (*dest)[index] = (isGeo && isLon) ? wrapLon(src[index]) : src[index];

#if defined(SWNETCDF) && defined(SWUDUNITS)
        if (!isGeo && !isnull(conv)) {
            (*dest)[index] = cv_convert_double(conv, src[index]);
        }
#endif
    }

#if !(defined(SWNETCDF) && defined(SWUDUNITS))
    (void) conv;
#endif
}

/**
@brief Recursively search a KD-tree for another node within the spatial
tolerance of a node along each coordinate

@param[in] node Root of the (sub)tree to search
@param[in] self Node whose neighbors are searched (it is skipped)
@param[in] depth Depth of the current node within the tree
@param[in] isGeo Coordinates are geographic (longitude differences wrap)
@param[in] tol Spatial tolerance

@return A node within the tolerance of `self`, or NULL if there is none
*/
// NOLINTBEGIN(misc-no-recursion)
static const SW_KD_NODE *findNodeWithinTol(
    const SW_KD_NODE *node,
    const SW_KD_NODE *self,
    int depth,
    Bool isGeo,
    double tol
) {
    const int axis = depth % KD_NDIMS;
    const double *coords = self->coords;
    const SW_KD_NODE *found = NULL;
    double xDiff;
    Bool boxWraps;

    if (isnull(node)) {
        return NULL;
    }

    xDiff = (isGeo) ? wrapLon(node->coords[1] - coords[1]) :
                      node->coords[1] - coords[1];

    if (node != self && EQ_w_tol(node->coords[0], coords[0], tol) &&
        EQ_w_tol(xDiff, 0., tol)) {
        return node;
    }

    /* A box that crosses the antimeridian may extend to both sides */
    boxWraps = (Bool) (isGeo && axis == 1 &&
                       (coords[1] - tol < -180. || coords[1] + tol >= 180.));

    if (boxWraps || coords[axis] - tol <= node->coords[axis]) {
        found = findNodeWithinTol(node->left, self, depth + 1, isGeo, tol);
    }

    if (isnull(found) &&
        (boxWraps || coords[axis] + tol >= node->coords[axis])) {
        found = findNodeWithinTol(node->right, self, depth + 1, isGeo, tol);
    }

    return found;
}

// NOLINTEND(misc-no-recursion)

/**
@brief Check that no two input sites are within the spatial tolerance of
each other along each coordinate

A site of the simulation domain cannot be matched unambiguously with one of
two input sites at the same location.

@param[in] tree KD-tree of a site-based input
@param[out] LogInfo Holds information on warnings and errors
*/
static void checkUniqueSites(const SW_KD_TREE *tree, LOG_INFO *LogInfo) {
    size_t node;
    size_t nDuplicates = 0;
    unsigned int sites[2] = {UINT_MAX, UINT_MAX};
    const SW_KD_NODE *other;

    for (node = 0; node < tree->nNodes; node++) {
        other = findNodeWithinTol(
            tree->root,
            &tree->nodes[node],
            0,
            tree->inPrimCRSIsGeo,
            tree->spatialTol
        );

        if (!isnull(other)) {
            nDuplicates++;

            /* Report the duplicate with the smallest site index */
            if (tree->nodes[node].indices[0] < sites[0]) {
                sites[0] = tree->nodes[node].indices[0];
                sites[1] = other->indices[0];
            }
        }
    }

    if (nDuplicates > 0) {
        LogError(
            LogInfo,
            LOGERROR,
            "Input sites must not be within the spatial tolerance of each "
            "other: %zu sites are, e.g., input sites %u and %u (base 0).",
            nDuplicates,
            sites[0],
            sites[1]
        );
    }
}

/* =================================================== */
/*             Global Function Definitions             */
/* --------------------------------------------------- */

/**
@brief Construct a KD-tree of the sites or grid cells of an input

The tree holds one node per site, i.e., the pairs (yCoords[i], xCoords[i]),
for site-based inputs; one node per grid cell for gridded inputs, i.e.,
the pairs (yCoords[row], xCoords[col]) for 1-D coordinates or
(yCoords[k], xCoords[k]) with k = row * xSize + col for 2-D coordinates.

The KD-tree (k-dimensional binary search tree) @cite bentley1975CACM
is balanced: each node splits its subtree at the median coordinate
@cite friedman1977ACMTMS, which is found by quickselect
@cite hoare1961CACM with a median-of-three pivot and a three-way
partition (cf. @cite bentley1993SPE).

If the tree is constructed, two sites of a site-based input must not be
within `spatialTol` of each other along both coordinates (longitude
differences wrap).

@param[out] tree KD-tree that is constructed
    (release with `SW_DATA_destroyTree()`, also after an error)
@param[in] yCoords Latitude/y coordinates of the input
@param[in] xCoords Longitude/x coordinates of the input
@param[in] ySize Number of sites, or number of grid rows
@param[in] xSize Number of sites, or number of grid columns
@param[in] isInDomDiscrete Is input domain discrete (site-based)?
    Otherwise, the input domain is gridded.
@param[in] has2DCoordVars Coordinates of a gridded input are 2-D
    (flattened arrays of size ySize * xSize, row-major)
@param[in] inPrimCRSIsGeo Input coordinates are geographic
    (otherwise, projected)
@param[in] spatialTol Tolerance for a match of a site or of the cell of a
    1x1 grid (coordinate units of the simulation domain)
@param[in] yxConvs Two unit converters (y and x) from the units of the
    projected input coordinates to those of the simulation domain
    (NULL if no conversion)
@param[in] buildNodes Construct the tree; otherwise, prepare only the
    coordinates, which is sufficient for `SW_DATA_isMatch()`
@param[out] LogInfo Holds information on warnings and errors
*/
void SW_DATA_create_tree(
    SW_KD_TREE *tree,
    const double *yCoords,
    const double *xCoords,
    size_t ySize,
    size_t xSize,
    Bool isInDomDiscrete,
    Bool has2DCoordVars,
    Bool inPrimCRSIsGeo,
    double spatialTol,
    sw_converter_t *yxConvs[],
    Bool buildNodes,
    LOG_INFO *LogInfo
) {
    size_t nYVals;
    size_t nXVals;
    size_t node;
    size_t row;
    size_t col;
    sw_converter_t *convs[KD_NDIMS] = {NULL, NULL};

    tree->nodes = tree->root = NULL;
    tree->yCoords = tree->xCoords = NULL;
    tree->ySize = ySize;
    tree->xSize = xSize;
    tree->spatialTol = spatialTol;
    tree->isInDomDiscrete = isInDomDiscrete;
    tree->has2DCoordVars = (Bool) (!isInDomDiscrete && has2DCoordVars);
    tree->inPrimCRSIsGeo = inPrimCRSIsGeo;

    if (!inPrimCRSIsGeo && !isnull(yxConvs)) {
        convs[0] = yxConvs[0];
        convs[1] = yxConvs[1];
    }

    if (ySize == 0 || xSize == 0 || (isInDomDiscrete && ySize != xSize) ||
        ySize > UINT_MAX || xSize > UINT_MAX ||
        (!isInDomDiscrete && ySize > SIZE_MAX / sizeof(SW_KD_NODE) / xSize)) {
        LogError(
            LogInfo,
            LOGERROR,
            "Unsupported number of input coordinates (%zu x %zu) "
            "for a spatial index.",
            ySize,
            xSize
        );
        return; /* Exit function prematurely due to error */
    }

    tree->nNodes = (isInDomDiscrete) ? ySize : ySize * xSize;

    if (isInDomDiscrete) {
        nYVals = nXVals = ySize;
    } else if (tree->has2DCoordVars) {
        nYVals = nXVals = tree->nNodes;
    } else {
        nYVals = ySize;
        nXVals = xSize;
    }

    copyCoords(
        yCoords,
        nYVals,
        swFALSE,
        inPrimCRSIsGeo,
        convs[0],
        &tree->yCoords,
        LogInfo
    );
    if (LogInfo->stopRun) {
        return; /* Exit function prematurely due to error */
    }

    copyCoords(
        xCoords,
        nXVals,
        swTRUE,
        inPrimCRSIsGeo,
        convs[1],
        &tree->xCoords,
        LogInfo
    );
    if (LogInfo->stopRun || !buildNodes) {
        return; /* Exit function prematurely due to error or as requested */
    }

    tree->nodes = (SW_KD_NODE *) Mem_Malloc(
        sizeof(SW_KD_NODE) * tree->nNodes, "SW_DATA_create_tree", LogInfo
    );
    if (LogInfo->stopRun) {
        return; /* Exit function prematurely due to error */
    }

    for (node = 0; node < tree->nNodes; node++) {
        row = (isInDomDiscrete) ? node : node / xSize;
        col = (isInDomDiscrete) ? 0 : node % xSize;

        getCoords(tree, row, col, tree->nodes[node].coords);
        tree->nodes[node].indices[0] = (unsigned int) row;
        tree->nodes[node].indices[1] = (unsigned int) col;
        tree->nodes[node].left = tree->nodes[node].right = NULL;
    }

    tree->root = constructTree(tree->nodes, 0, tree->nNodes, 0);

    if (isInDomDiscrete) {
        checkUniqueSites(tree, LogInfo);
    }
}

/**
@brief Release the memory of a KD-tree

@param[in,out] tree KD-tree to release (may be partially constructed)
*/
void SW_DATA_destroyTree(SW_KD_TREE *tree) {
    free(tree->nodes);
    free(tree->yCoords);
    free(tree->xCoords);

    tree->nodes = tree->root = NULL;
    tree->yCoords = tree->xCoords = NULL;
    tree->nNodes = 0;
}

/**
@brief Find the input site or grid cell center nearest to a query point

Branch-and-bound search of the KD-tree @cite friedman1977ACMTMS with the
distance metric of the input (see `SW_DATA_queryTree()`).

@param[in] tree KD-tree of an input
@param[in] queryCoords Latitude/y and longitude/x of the query point

@return Nearest node (NULL if the tree is empty); see `SW_DATA_queryTree()`
for a node that also matches the query point
*/
const SW_KD_NODE *SW_DATA_nearestNode(
    const SW_KD_TREE *tree, const double queryCoords[]
) {
    const SW_KD_NODE *bestNode = NULL;
    double bestSqDist = DBL_MAX;
    double query[KD_NDIMS] = {queryCoords[0], queryCoords[1]};
    double cosLat = 1.;

    if (tree->inPrimCRSIsGeo) {
        query[1] = wrapLon(query[1]);
        cosLat = cos(query[0] * deg_to_rad);
    }

    searchNearest(
        tree->root,
        query,
        0,
        tree->inPrimCRSIsGeo,
        cosLat,
        &bestNode,
        &bestSqDist
    );

    return bestNode;
}

/**
@brief Find the input site or grid cell that matches a query point

@param[in] tree KD-tree of an input
@param[in] queryCoords Latitude/y and longitude/x of the query point

@return Node of the matching site or grid cell, i.e., the nearest node if
    `SW_DATA_isMatch()` accepts it, otherwise NULL
*/
const SW_KD_NODE *SW_DATA_queryTree(
    const SW_KD_TREE *tree, const double queryCoords[]
) {
    const SW_KD_NODE *nearest = SW_DATA_nearestNode(tree, queryCoords);

    return (!isnull(nearest) &&
            SW_DATA_isMatch(tree, nearest->indices, queryCoords)) ?
               nearest :
               NULL;
}

/**
@brief Does an input site or grid cell match a query point?

A site matches if its latitude/y and longitude/x are each within the
spatial tolerance of those of the query point; this also applies to
the cell of a 1x1 grid. A grid cell (of a grid with more than one cell)
matches if it contains the query point, see `isInGridCell()`.

@param[in] tree KD-tree of an input (nodes are not required)
@param[in] indices Site index, or row and column of a grid cell
@param[in] queryCoords Latitude/y and longitude/x of the query point

@return swTRUE if the indices are within the input and the site or grid cell
    matches the query point
*/
Bool SW_DATA_isMatch(
    const SW_KD_TREE *tree,
    const unsigned int indices[],
    const double queryCoords[]
) {
    const Bool isGeo = tree->inPrimCRSIsGeo;
    double query[KD_NDIMS] = {queryCoords[0], queryCoords[1]};
    double coords[KD_NDIMS];
    double xDiff;
    double cosLat = 1.;

    if (indices[0] >= tree->ySize ||
        (!tree->isInDomDiscrete && indices[1] >= tree->xSize)) {
        return swFALSE;
    }

    if (isGeo) {
        query[1] = wrapLon(query[1]);
        cosLat = cos(query[0] * deg_to_rad);
    }

    if (tree->isInDomDiscrete || tree->ySize * tree->xSize == 1) {
        getCoords(tree, indices[0], indices[1], coords);
        xDiff = (isGeo) ? wrapLon(coords[1] - query[1]) : coords[1] - query[1];

        return (Bool) (EQ_w_tol(coords[0], query[0], tree->spatialTol) &&
                       EQ_w_tol(xDiff, 0., tree->spatialTol));
    }

    return isInGridCell(tree, indices[0], indices[1], query, cosLat);
}
