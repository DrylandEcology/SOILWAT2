#if defined(SWNETCDF)
#include "include/generic.h"        // for swTRUE, swFALSE, EQ
#include "include/myMemory.h"       // for Mem_Malloc
#include "include/SW_datastructs.h" // for SW_KD_NODE, SW_DATA_create_tree...
#include "include/SW_Defines.h"     // for ROOT_PROC, deg_to_rad
#include "include/SW_Main_lib.h"    // for sw_fail_on_error, sw_init_logs
#include "gtest/gtest.h"            // for Test, EXPECT_EQ, TEST
#include <climits>                  // for UINT_MAX
#include <cmath>                    // for cos, fmin, remainder
#include <iomanip>                  // for setprecision
#include <random>                   // for mt19937, uniform_real_distribution
#include <sstream>                  // for ostringstream
#include <stddef.h>                 // for NULL, size_t
#include <stdlib.h>                 // for free
#include <string>                   // for string
#include <vector>                   // for vector

#if defined(SWUDUNITS)
#include <udunits2.h> // for ut_read_xml, ut_get_converter, cv_free
#endif

/*
  The KD-tree tests call `SW_DATA_create_tree()` and `SW_DATA_queryTree()`
  with the arguments that `write_indices()` uses.
  `SW_DATA_queryTree()` returns no match (NULL) for a point without a valid
  input site or cell: for site-based inputs, no input site within the
  spatial tolerance; for gridded inputs, a point outside the input grid.
*/

namespace {
const double spatialTol = 1e-6; // as in tests/example/Input/domain.in

// Count nodes of a KD-tree
// NOLINTNEXTLINE(misc-no-recursion)
size_t countNodes(const SW_KD_NODE *node) {
    return (node == NULL) ?
               0 :
               1 + countNodes(node->left) + countNodes(node->right);
}

// Check the nodes of a KD-tree built from site-based inputs:
// count nodes that are not located at the coordinates of the site that they
// are labeled with (or whose site index is out of range), and count how often
// each site index occurs
// NOLINTNEXTLINE(misc-no-recursion)
void checkSiteNodes(
    const SW_KD_NODE *node,
    const double lat[],
    const double lon[],
    std::vector<size_t> &nNodesPerSite,
    size_t *nMislabeled
) {
    if (node == NULL) {
        return;
    }

    const unsigned int site = node->indices[0];

    if (site < nNodesPerSite.size()) {
        nNodesPerSite[site]++;
    }

    if (site >= nNodesPerSite.size() || !EQ(node->coords[0], lat[site]) ||
        !EQ(node->coords[1], lon[site])) {
        (*nMislabeled)++;
    }

    checkSiteNodes(node->left, lat, lon, nNodesPerSite, nMislabeled);
    checkSiteNodes(node->right, lat, lon, nNodesPerSite, nMislabeled);
}

// Describe a query result for test messages
std::string describeMatch(const SW_KD_NODE *node) {
    std::ostringstream out;

    if (node == NULL) {
        out << "no match";
    } else {
        out << std::setprecision(8) << "cell/site [" << node->indices[0] << ", "
            << node->indices[1] << "] at (" << node->coords[0] << ", "
            << node->coords[1] << ")";
    }

    return out.str();
}

// Does a query result match the expected indices?
bool isMatch(const SW_KD_NODE *node, unsigned int i0, unsigned int i1) {
    return node != NULL && node->indices[0] == i0 && node->indices[1] == i1;
}

// Create a KD-tree of a geographic input (if not yet created)
void createTree(
    SW_KD_TREE *tree,
    const double *lat,
    const double *lon,
    size_t ny,
    size_t nx,
    Bool isInDomDiscrete,
    Bool has2DCoordVars,
    LOG_INFO *LogInfo
) {
    sw_converter_t *yxConvs[2] = {NULL, NULL};

    if (tree->nodes == NULL) {
        SW_DATA_create_tree(
            tree,
            lat,
            lon,
            ny,
            nx,
            isInDomDiscrete,
            has2DCoordVars,
            swTRUE, // inPrimCRSIsGeo
            spatialTol,
            yxConvs,
            swTRUE, // buildNodes
            LogInfo
        );
        sw_fail_on_error(ROOT_PROC, LogInfo); // exit if unexpected error
    }
}

// Query a KD-tree built from site-based (discrete), geographic inputs;
// the tree is created if it does not yet exist
const SW_KD_NODE *querySites(
    const double *lat,
    const double *lon,
    size_t nSites,
    const double query[],
    SW_KD_TREE *tree,
    LOG_INFO *LogInfo
) {
    createTree(tree, lat, lon, nSites, nSites, swTRUE, swFALSE, LogInfo);
    return SW_DATA_queryTree(tree, query);
}

// Query a KD-tree built from a gridded (non-discrete), geographic input;
// the tree is created if it does not yet exist
const SW_KD_NODE *queryGrid(
    const double *lat,
    const double *lon,
    size_t ny,
    size_t nx,
    Bool has2DCoordVars,
    const double query[],
    SW_KD_TREE *tree,
    LOG_INFO *LogInfo
) {
    createTree(tree, lat, lon, ny, nx, swFALSE, has2DCoordVars, LogInfo);
    return SW_DATA_queryTree(tree, query);
}

// Check that site-based inputs have one KD-tree node per site, located at
// the coordinates of the site that it is labeled with, and that two sites of
// identical latitude are not swapped.
TEST(KDTreeTest, KDTreeSiteInputsSameLatitude) {
    LOG_INFO LogInfo;
    sw_init_logs(NULL, &LogInfo);

    const size_t nSites = 3;
    // sites 0 and 2 share latitude 37.1
    double lat[] = {37.1, 40.0, 37.1};
    double lon[] = {-118.557, -100.0, -87.83333};
    double query[2];
    SW_KD_TREE tree = {};
    const SW_KD_NODE *nearest = NULL;
    unsigned int site;

    // Expect each site to find itself (i.e., is equal to `indices[0]`)
    for (site = 0; site < nSites; site++) {
        query[0] = lat[site];
        query[1] = lon[site];

        nearest = querySites(lat, lon, nSites, query, &tree, &LogInfo);

        EXPECT_TRUE(nearest != NULL && nearest->indices[0] == site)
            << std::setprecision(8) << "query site " << site << ": ("
            << query[0] << ", " << query[1] << ")\n  matched "
            << describeMatch(nearest);
    }

    // Expect one node per site (not lat x lon cross product)
    EXPECT_EQ(countNodes(tree.root), nSites);

    // Expect every node at the coordinates of its site and each site once;
    // unlike the queries above, this does not depend on which of two
    // identical points the tree returns first
    std::vector<size_t> nNodesPerSite(nSites, 0);
    size_t nMislabeled = 0;
    checkSiteNodes(tree.root, lat, lon, nNodesPerSite, &nMislabeled);

    EXPECT_EQ(nMislabeled, 0U)
        << "nodes not located at the coordinates of their site";

    for (site = 0; site < nSites; site++) {
        EXPECT_EQ(nNodesPerSite[site], 1U) << "nodes labeled as site " << site;
    }

    SW_DATA_destroyTree(&tree);
}

// Check that two input sites within the spatial tolerance of each other
// (longitudes that differ by 360 degrees are equal) are an error when the
// tree is built, but not two sites beyond the tolerance
TEST(KDTreeTest, KDTreeSiteInputsDuplicateError) {
    LOG_INFO LogInfo;

    // site 2 lies within the tolerance of site 0 (250 = -110 degrees east)
    double lat[] = {40.0, 41.0, 40.0 + spatialTol / 2.};
    double lon[] = {-110.0, -110.0, 250.0};
    sw_converter_t *yxConvs[2] = {NULL, NULL};
    SW_KD_TREE tree = {};

    for (int k = 0; k <= 1; k++) {
        const bool isBeyondTol = (k == 1);

        // positive control: site 2 beyond the tolerance of site 0
        lat[2] = 40.0 + (isBeyondTol ? 2. * spatialTol : spatialTol / 2.);

        sw_init_logs(NULL, &LogInfo);

        SW_DATA_create_tree(
            &tree,
            lat,
            lon,
            3,
            3,
            swTRUE,  // isInDomDiscrete
            swFALSE, // has2DCoordVars
            swTRUE,  // inPrimCRSIsGeo
            spatialTol,
            yxConvs,
            swTRUE, // buildNodes
            &LogInfo
        );

        if (isBeyondTol) {
            EXPECT_FALSE(LogInfo.stopRun) << LogInfo.errorMsg;
        } else {
            EXPECT_TRUE(LogInfo.stopRun);
            EXPECT_NE(
                std::string(LogInfo.errorMsg).find("sites 0 and 2"),
                std::string::npos
            ) << LogInfo.errorMsg;
        }

        SW_DATA_destroyTree(&tree);
    }
}

// Check that a simulation site that is not in the input has no match.
TEST(KDTreeTest, KDTreeSiteInputsNoPhantomSite) {
    LOG_INFO LogInfo;
    sw_init_logs(NULL, &LogInfo);

    double lat[] = {37.1, 40.0};
    double lon[] = {-118.557, -87.83333};
    // query site is not an input site but shares lat/lon with two sites
    double query[2] = {37.1, -87.83333};
    // positive control: site 1 within the spatial tolerance
    double queryControl[2] = {40.0 + spatialTol / 2., -87.83333};
    SW_KD_TREE tree = {};

    const SW_KD_NODE *nearest = querySites(lat, lon, 2, query, &tree, &LogInfo);

    EXPECT_TRUE(nearest == NULL)
        << std::setprecision(8) << "query (not an input site): (" << query[0]
        << ", " << query[1] << ")\n  matched " << describeMatch(nearest);

    nearest = querySites(lat, lon, 2, queryControl, &tree, &LogInfo);
    EXPECT_TRUE(isMatch(nearest, 1U, 0U))
        << "positive control (site 1): matched " << describeMatch(nearest);

    SW_DATA_destroyTree(&tree);
}

// Check that a query point far outside the input grid does not match any
// (interior) cell.
TEST(KDTreeTest, KDTreeGridOutsidePoint) {
    LOG_INFO LogInfo;
    sw_init_logs(NULL, &LogInfo);

    // 3x3 grid with 1-degree resolution, centered at (41, -109)
    double lat[] = {40.0, 41.0, 42.0};
    double lon[] = {-110.0, -109.0, -108.0};
    double query[2] = {60.0, -80.0}; // about 2950 km from the grid center
    // positive controls: inside interior cell [1, 1] and edge cell [2, 1]
    double queryInterior[2] = {41.2, -108.9};
    double queryEdge[2] = {42.2, -109.0};
    SW_KD_TREE tree = {};

    const SW_KD_NODE *nearest =
        queryGrid(lat, lon, 3, 3, swFALSE, query, &tree, &LogInfo);

    EXPECT_TRUE(nearest == NULL)
        << std::setprecision(8) << "query (outside the grid): (" << query[0]
        << ", " << query[1] << ")\n  matched " << describeMatch(nearest);

    nearest =
        queryGrid(lat, lon, 3, 3, swFALSE, queryInterior, &tree, &LogInfo);
    EXPECT_TRUE(isMatch(nearest, 1U, 1U))
        << "positive control (inside cell [1, 1]): matched "
        << describeMatch(nearest);

    nearest = queryGrid(lat, lon, 3, 3, swFALSE, queryEdge, &tree, &LogInfo);
    EXPECT_TRUE(isMatch(nearest, 2U, 1U))
        << "positive control (inside edge cell [2, 1]): matched "
        << describeMatch(nearest);

    SW_DATA_destroyTree(&tree);
}

// Check that a one-row input grid does not read out-of-bounds latitude values
// and that its cells extend across the row by half a cell
TEST(KDTreeTest, KDTreeGridOneRow) {
    LOG_INFO LogInfo;
    sw_init_logs(NULL, &LogInfo);

    // one-row grid (1 x 3 cells) with 1-degree resolution,
    // centered at (40, -109)
    // lat[1] = 89.0 is not part of the grid (one row): it must not be read;
    // see `KDTreeGridOneRowHeap` for a variant that sanitizers check
    double lat[] = {40.0, 89.0};
    double lon[] = {-110.0, -109.0, -108.0};
    double query[2] = {40.0, -100.0}; // the query is 8 degrees east of the grid
    // cells are assumed to extend 0.5 degrees north and south of the row
    double queryNorth[2] = {40.6, -109.0};
    // positive control: inside edge cell [0, 2]
    double queryInside[2] = {40.2, -108.1};
    SW_KD_TREE tree = {};

    const SW_KD_NODE *nearest =
        queryGrid(lat, lon, 1, 3, swFALSE, query, &tree, &LogInfo);

    EXPECT_TRUE(nearest == NULL)
        << std::setprecision(6) << "query (east of the grid): (" << query[0]
        << ", " << query[1] << ")\n  matched " << describeMatch(nearest);

    nearest = queryGrid(lat, lon, 1, 3, swFALSE, queryNorth, &tree, &LogInfo);
    EXPECT_TRUE(nearest == NULL)
        << std::setprecision(6) << "query (north of the grid): ("
        << queryNorth[0] << ", " << queryNorth[1] << ")\n  matched "
        << describeMatch(nearest);

    nearest = queryGrid(lat, lon, 1, 3, swFALSE, queryInside, &tree, &LogInfo);
    EXPECT_TRUE(isMatch(nearest, 0U, 2U))
        << "positive control (inside cell [0, 2]): matched "
        << describeMatch(nearest);

    SW_DATA_destroyTree(&tree);
}

// Same as `KDTreeGridOneRow`, but with a latitude array of exactly one
// element on the heap: a sanitizer build (`make test_sanitizer`) would report
// an out-of-bounds read; other builds cannot detect it
TEST(KDTreeTest, KDTreeGridOneRowHeap) {
    LOG_INFO LogInfo;
    sw_init_logs(NULL, &LogInfo);

    double *lat = (double *) Mem_Malloc(sizeof(double), "test", &LogInfo);
    sw_fail_on_error(ROOT_PROC, &LogInfo); // exit if unexpected error
    lat[0] = 40.0;

    double lon[] = {-110.0, -109.0, -108.0};
    double query[2] = {40.0, -108.1};
    SW_KD_TREE tree = {};

    const SW_KD_NODE *nearest =
        queryGrid(lat, lon, 1, 3, swFALSE, query, &tree, &LogInfo);
    EXPECT_TRUE(isMatch(nearest, 0U, 2U))
        << "query (inside cell [0, 2]): matched " << describeMatch(nearest);

    SW_DATA_destroyTree(&tree);
    free(lat);
}

// Check that 2-D and equivalent 1-D coordinate variables give the same match
TEST(KDTreeTest, KDTreeGrid2DCoordsEdge) {
    LOG_INFO LogInfo;
    sw_init_logs(NULL, &LogInfo);

    // 3x3 grid with 1-degree latitude and 0.2-degree longitude resolution,
    // centered at (41, -109); the narrow longitude spacing (about 17 km)
    // made the edge limit from wrongly indexed 2-D coordinates smaller than
    // the distance of the query to the edge cell
    double lat1D[] = {40.0, 41.0, 42.0};
    double lon1D[] = {-109.2, -109.0, -108.8};
    double lat2D[9];
    double lon2D[9];
    // the query lies 0.3 degrees (about 33 km) north of the center of edge
    // cell [2, 1], i.e., inside that cell (which extends to 42.5)
    double query[2] = {42.3, -109.0};
    SW_KD_TREE tree = {};
    const SW_KD_NODE *nearest = NULL;
    unsigned int y;
    unsigned int x;

    for (y = 0; y < 3; y++) {
        for (x = 0; x < 3; x++) {
            lat2D[y * 3 + x] = lat1D[y];
            lon2D[y * 3 + x] = lon1D[x];
        }
    }

    // expect edge cell [2, 1] with 1-D and with 2-D coordinates
    for (int k = 0; k <= 1; k++) {
        const bool is2D = (k == 1);

        nearest = queryGrid(
            is2D ? lat2D : lat1D,
            is2D ? lon2D : lon1D,
            3,
            3,
            is2D ? swTRUE : swFALSE,
            query,
            &tree,
            &LogInfo
        );

        EXPECT_TRUE(isMatch(nearest, 2U, 1U))
            << std::setprecision(6) << (is2D ? "2-D" : "1-D")
            << " coordinates: query (inside edge cell [2, 1]): (" << query[0]
            << ", " << query[1] << ")\n"
            << "  matched " << describeMatch(nearest)
            << " instead of the expected edge cell [2, 1] at (42, -109)";

        SW_DATA_destroyTree(&tree);
    }
}

// Check that distances wrap at the antimeridian (+/-180 degrees longitude)
TEST(KDTreeTest, KDTreeGridAntimeridian) {
    LOG_INFO LogInfo;
    sw_init_logs(NULL, &LogInfo);

    // 3x3 grid with 1-degree resolution that crosses the antimeridian;
    // the tree normalizes 180.8 to -179.2
    double lat[] = {50.0, 51.0, 52.0};
    double lon[] = {178.8, 179.8, 180.8};
    // query at 180.1 degrees (normalized to -179.9);
    // nearest cell is [1, 1] at 179.8 (0.3 degrees away),
    // not [1, 2] at 180.8 = -179.2 (0.7 degrees away)
    double query[2] = {51.0, 180.1};
    // positive control: same side of the antimeridian as cell [1, 1]
    double queryControl[2] = {51.0, 179.7};
    SW_KD_TREE tree = {};

    const SW_KD_NODE *nearest =
        queryGrid(lat, lon, 3, 3, swFALSE, query, &tree, &LogInfo);

    EXPECT_TRUE(isMatch(nearest, 1U, 1U))
        << std::setprecision(6) << "query (across the antimeridian): ("
        << query[0] << ", " << query[1] << ")\n  matched "
        << describeMatch(nearest)
        << " instead of the nearer cell [1, 1] at (51, 179.8)";

    nearest = queryGrid(lat, lon, 3, 3, swFALSE, queryControl, &tree, &LogInfo);
    EXPECT_TRUE(isMatch(nearest, 1U, 1U))
        << "positive control (inside cell [1, 1]): matched "
        << describeMatch(nearest);

    SW_DATA_destroyTree(&tree);
}

// Check that the search finds the nearest node (as an exhaustive search does)
// for random sites and queries, i.e., that the search does not skip a branch
// that holds the nearest node, also across the antimeridian
TEST(KDTreeTest, KDTreeNearestBruteForce) {
    LOG_INFO LogInfo;
    sw_init_logs(NULL, &LogInfo);

    const size_t nSites = 500;
    const int nQueries = 2000;
    std::mt19937 rng(42); // NOLINT(cert-msc32-c,cert-msc51-cpp)
    std::uniform_real_distribution<double> unifLat(-89.0, 89.0);
    // longitudes beyond [-180, 180) test the normalization
    std::uniform_real_distribution<double> unifLon(-200.0, 200.0);
    std::vector<double> lat(nSites);
    std::vector<double> lon(nSites);
    double query[2];
    SW_KD_TREE tree = {};
    size_t site;
    int nWrong = 0;

    // distance of `SW_DATA_create_tree()` for geographic coordinates:
    // local equirectangular projection at the query latitude
    auto sqDist = [](double lat1, double lon1, const double q[]) {
        const double dLat = lat1 - q[0];
        const double dLon =
            std::cos(q[0] * deg_to_rad) * std::remainder(lon1 - q[1], 360.0);
        return dLat * dLat + dLon * dLon;
    };

    for (site = 0; site < nSites; site++) {
        lat[site] = unifLat(rng);
        lon[site] = unifLon(rng);
    }

    createTree(
        &tree, lat.data(), lon.data(), nSites, nSites, swTRUE, swFALSE, &LogInfo
    );

    for (int k = 0; k < nQueries; k++) {
        query[0] = unifLat(rng);
        query[1] = unifLon(rng);

        double bestSqDist = sqDist(lat[0], lon[0], query);
        for (site = 1; site < nSites; site++) {
            bestSqDist =
                std::fmin(bestSqDist, sqDist(lat[site], lon[site], query));
        }

        const SW_KD_NODE *nearest = SW_DATA_nearestNode(&tree, query);
        const unsigned int i = (nearest == NULL) ? 0 : nearest->indices[0];

        // allow for rounding (C code and test wrap longitude differently)
        if (nearest == NULL ||
            sqDist(lat[i], lon[i], query) > bestSqDist * (1. + 1e-12)) {
            nWrong++;
        }
    }

    EXPECT_EQ(nWrong, 0) << "queries without the nearest site";

    SW_DATA_destroyTree(&tree);
}

// Check that edge cells accept points only up to half a cell beyond their
// center (i.e., within the cell).
TEST(KDTreeTest, KDTreeGridEdgeLimitHalfCell) {
    LOG_INFO LogInfo;
    sw_init_logs(NULL, &LogInfo);

    // 3x3 grid with 1-degree resolution, centered at (41, -109);
    // edge cell [2, 1] extends north to 42.5
    double lat[] = {40.0, 41.0, 42.0};
    double lon[] = {-110.0, -109.0, -108.0};
    // the query lies 0.7 degrees (about 78 km) north of the center of edge
    // cell [2, 1], i.e., 0.2 degrees beyond the grid
    double query[2] = {42.7, -109.0};
    // positive control: 0.4 degrees north of the center, inside the cell
    double queryControl[2] = {42.4, -109.0};
    SW_KD_TREE tree = {};

    const SW_KD_NODE *nearest =
        queryGrid(lat, lon, 3, 3, swFALSE, query, &tree, &LogInfo);

    EXPECT_TRUE(nearest == NULL)
        << std::setprecision(6) << "query (0.2 degrees beyond the grid): ("
        << query[0] << ", " << query[1] << ")\n  matched "
        << describeMatch(nearest);

    nearest = queryGrid(lat, lon, 3, 3, swFALSE, queryControl, &tree, &LogInfo);
    EXPECT_TRUE(isMatch(nearest, 2U, 1U))
        << "positive control (inside edge cell [2, 1]): matched "
        << describeMatch(nearest);

    SW_DATA_destroyTree(&tree);
}

// Check that index values of an existing index file are checked against
// the input (as for a reused index file): only the cell that contains
// a point matches; a stale (neighboring) cell or a fill value does not
TEST(KDTreeTest, KDTreeIsMatch) {
    LOG_INFO LogInfo;
    sw_init_logs(NULL, &LogInfo);

    // 3x3 grid with 1-degree resolution, centered at (41, -109)
    double lat[] = {40.0, 41.0, 42.0};
    double lon[] = {-110.0, -109.0, -108.0};
    double query[2] = {41.2, -108.9}; // inside cell [1, 1]
    unsigned int cell[2] = {1, 1};
    unsigned int neighbor[2] = {1, 2};
    unsigned int fillValue[2] = {UINT_MAX, UINT_MAX};
    sw_converter_t *yxConvs[2] = {NULL, NULL};
    SW_KD_TREE tree = {};

    // coordinates only, as for checking a reused index file
    SW_DATA_create_tree(
        &tree,
        lat,
        lon,
        3,
        3,
        swFALSE, // isInDomDiscrete
        swFALSE, // has2DCoordVars
        swTRUE,  // inPrimCRSIsGeo
        spatialTol,
        yxConvs,
        swFALSE, // buildNodes
        &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo); // exit if unexpected error

    EXPECT_TRUE(SW_DATA_isMatch(&tree, cell, query));
    EXPECT_FALSE(SW_DATA_isMatch(&tree, neighbor, query));
    EXPECT_FALSE(SW_DATA_isMatch(&tree, fillValue, query));

    SW_DATA_destroyTree(&tree);
}

// Check that the cell of a 1x1 input grid matches a point only within the
// spatial tolerance (the cell has no extent)
TEST(KDTreeTest, KDTreeGridOneCell) {
    LOG_INFO LogInfo;
    sw_init_logs(NULL, &LogInfo);

    double lat[] = {40.0};
    double lon[] = {-110.0};
    // within the spatial tolerance (longitude given as 250 degrees east)
    double queryWithin[2] = {40.0 + spatialTol / 2., 250.0};
    // beyond the spatial tolerance
    double queryBeyond[2] = {40.0 + 2. * spatialTol, -110.0};
    SW_KD_TREE tree = {};

    const SW_KD_NODE *nearest =
        queryGrid(lat, lon, 1, 1, swFALSE, queryWithin, &tree, &LogInfo);
    EXPECT_TRUE(isMatch(nearest, 0U, 0U))
        << "query (within the tolerance): matched " << describeMatch(nearest);

    nearest = queryGrid(lat, lon, 1, 1, swFALSE, queryBeyond, &tree, &LogInfo);
    EXPECT_TRUE(nearest == NULL)
        << "query (beyond the tolerance): matched " << describeMatch(nearest);

    SW_DATA_destroyTree(&tree);
}

#if defined(SWUDUNITS)
// Check that all values of 2-D projected coordinates are converted to the
// units of the simulation domain
TEST(KDTreeTest, KDTreeGridProjected2DConversion) {
    LOG_INFO LogInfo;
    sw_init_logs(NULL, &LogInfo);

    // silence udunits2 error messages; load unit database
    ut_set_error_message_handler(ut_ignore);
    ut_system *system = ut_read_xml(NULL);
    ASSERT_NE(system, nullptr) << "could not load the udunits2 database";
    ut_unit *km = ut_parse(system, "km", UT_ASCII);
    ut_unit *m = ut_parse(system, "m", UT_ASCII);
    cv_converter *km2m = ut_get_converter(km, m);
    sw_converter_t *yxConvs[2] = {km2m, km2m};

    // 3x3 projected grid with 1-km resolution, 2-D coordinates in km
    // (y = 10, 11, 12 km; x = 20, 21, 22 km); domain units are m
    double y2D[9];
    double x2D[9];
    unsigned int y;
    unsigned int x;
    for (y = 0; y < 3; y++) {
        for (x = 0; x < 3; x++) {
            y2D[y * 3 + x] = 10.0 + y;
            x2D[y * 3 + x] = 20.0 + x;
        }
    }

    // query in cell [1, 1], in m
    double query[2] = {11000.0, 21000.0};
    // query in edge cell [2, 2], 400 m from its center
    double queryEdge[2] = {12400.0, 22000.0};
    SW_KD_TREE tree = {};

    SW_DATA_create_tree(
        &tree,
        y2D,
        x2D,
        3,
        3,
        swFALSE, // isInDomDiscrete
        swTRUE,  // has2DCoordVars
        swFALSE, // inPrimCRSIsGeo
        spatialTol,
        yxConvs,
        swTRUE, // buildNodes
        &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo); // exit if unexpected error

    const SW_KD_NODE *nearest = SW_DATA_queryTree(&tree, query);

    // the matched cell must hold converted coordinates (equal to the query)
    const bool matchedConverted = isMatch(nearest, 1U, 1U) &&
                                  EQ(nearest->coords[0], query[0]) &&
                                  EQ(nearest->coords[1], query[1]);

    EXPECT_TRUE(matchedConverted)
        << std::setprecision(8) << "query (center of cell [1, 1], m): ("
        << query[0] << ", " << query[1] << ")\n  matched "
        << describeMatch(nearest)
        << "; expected cell [1, 1] at (11000, 21000), i.e., in m";

    nearest = SW_DATA_queryTree(&tree, queryEdge);
    EXPECT_TRUE(isMatch(nearest, 2U, 2U))
        << "query (inside edge cell [2, 2]): matched "
        << describeMatch(nearest);

    SW_DATA_destroyTree(&tree);
    cv_free(km2m);
    ut_free(km);
    ut_free(m);
    ut_free_system(system);
}
#endif // SWUDUNITS
} // namespace
#endif // SWNETCDF
