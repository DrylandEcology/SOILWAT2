#if defined(SWNETCDF)
#include "include/generic.h"        // for swTRUE, swFALSE, EQ, isnull
#include "include/myMemory.h"       // for Mem_Malloc
#include "include/SW_datastructs.h" // for SW_KD_NODE, SW_DATA_create_tree...
#include "include/SW_Defines.h"     // for ROOT_PROC
#include "include/SW_Main_lib.h"    // for sw_fail_on_error, sw_init_logs
#include "gtest/gtest.h"            // for Test, EXPECT_EQ, TEST
#include <cmath>                    // for sqrt
#include <float.h>                  // for DBL_MAX
#include <iomanip>                  // for setprecision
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
  For gridded inputs, they assume that the tree query itself returns no
  match (NULL) for a point without a valid input cell; a fix that instead
  rejects such points in `write_indices()` requires adapting these tests.
  For site-based inputs, they expect the nearest input site;
  `write_indices()` rejects a match that is not within `SpatialTolerance`.
*/

namespace {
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

// Query a KD-tree built from site-based (discrete), geographic inputs
SW_KD_NODE *querySites(
    double *lat,
    double *lon,
    size_t nSites,
    double query[],
    SW_KD_NODE **treeRoot,
    LOG_INFO *LogInfo
) {
    SW_KD_NODE *nearest = NULL;
    double bestDist = DBL_MAX;
    sw_converter_t *yxConvs[2] = {NULL, NULL};

    if (*treeRoot == NULL) {
        SW_DATA_create_tree(
            treeRoot,
            lat,
            lon,
            nSites,
            nSites,
            swTRUE,  // isInDomDiscrete
            swFALSE, // has2DCoordVars
            swTRUE,  // inPrimCRSIsGeo
            yxConvs,
            LogInfo
        );
        sw_fail_on_error(ROOT_PROC, LogInfo); // exit if unexpected error
    }

    SW_DATA_queryTree(*treeRoot, query, 0, swTRUE, &nearest, &bestDist);

    return nearest;
}

// Query a KD-tree built from a gridded (non-discrete), geographic input;
// the tree is created if `*treeRoot` is NULL
SW_KD_NODE *queryGrid(
    double *lat,
    double *lon,
    size_t ny,
    size_t nx,
    Bool has2DCoordVars,
    double query[],
    SW_KD_NODE **treeRoot,
    LOG_INFO *LogInfo
) {
    SW_KD_NODE *nearest = NULL;
    double bestDist = DBL_MAX;
    sw_converter_t *yxConvs[2] = {NULL, NULL};

    if (*treeRoot == NULL) {
        SW_DATA_create_tree(
            treeRoot,
            lat,
            lon,
            ny,
            nx,
            swFALSE, // isInDomDiscrete
            has2DCoordVars,
            swTRUE, // inPrimCRSIsGeo
            yxConvs,
            LogInfo
        );
        sw_fail_on_error(ROOT_PROC, LogInfo); // exit if unexpected error
    }

    SW_DATA_queryTree(*treeRoot, query, 0, swTRUE, &nearest, &bestDist);

    return nearest;
}

// Check that two sites of identical latitude don't get swapped.
// Check that site-based inputs have one KD-tree node per site, located at
// the coordinates of the site that it is labeled with.
TEST(KDTreeTest, KDTreeSiteInputsSameLatitude) {
    LOG_INFO LogInfo;
    sw_init_logs(NULL, &LogInfo);

    const size_t nSites = 3;
    // sites 0 and 2 share latitude 37.1
    double lat[] = {37.1, 40.0, 37.1};
    double lon[] = {-118.557, -100.0, -87.83333};
    double query[2];
    SW_KD_NODE *treeRoot = NULL;
    SW_KD_NODE *nearest = NULL;
    unsigned int site;

    // Expect each site to find itself (i.e., is equal to `indices[0]`)
    for (site = 0; site < nSites; site++) {
        query[0] = lat[site];
        query[1] = lon[site];

        nearest = querySites(lat, lon, nSites, query, &treeRoot, &LogInfo);

        EXPECT_TRUE(nearest != NULL && nearest->indices[0] == site)
            << std::setprecision(8) << "query site " << site << ": ("
            << query[0] << ", " << query[1] << ")\n  matched "
            << describeMatch(nearest);
    }

    // Expect one node per site (not lat x lon cross product)
    EXPECT_EQ(countNodes(treeRoot), nSites);

    // Expect every node at the coordinates of its site and each site once;
    // unlike the queries above, this does not depend on which of two
    // identical points the tree returns first
    std::vector<size_t> nNodesPerSite(nSites, 0);
    size_t nMislabeled = 0;
    checkSiteNodes(treeRoot, lat, lon, nNodesPerSite, &nMislabeled);

    EXPECT_EQ(nMislabeled, 0U)
        << "nodes not located at the coordinates of their site";

    for (site = 0; site < nSites; site++) {
        EXPECT_EQ(nNodesPerSite[site], 1U) << "nodes labeled as site " << site;
    }

    treeRoot = SW_DATA_destroyTree(treeRoot);
}

// Check that a simulation site that is not in the input is not matched exactly.
TEST(KDTreeTest, KDTreeSiteInputsNoPhantomSite) {
    LOG_INFO LogInfo;
    sw_init_logs(NULL, &LogInfo);

    double lat[] = {37.1, 40.0};
    double lon[] = {-118.557, -87.83333};
    // query site is not an input site but shares lat/lon with two sites;
    // nearest input site is site 1 (2.9 degrees north, about 320 km)
    double query[2] = {37.1, -87.83333};
    SW_KD_NODE *treeRoot = NULL;

    SW_KD_NODE *nearest = querySites(lat, lon, 2, query, &treeRoot, &LogInfo);

    const bool queryMatchedExactly = nearest != NULL &&
                                     EQ(nearest->coords[0], query[0]) &&
                                     EQ(nearest->coords[1], query[1]);

    EXPECT_FALSE(queryMatchedExactly)
        << std::setprecision(8) << "query (outside inputs): (" << query[0]
        << ", " << query[1] << ")\n"
        << "  matched KD-tree node: (" << nearest->coords[0] << ", "
        << nearest->coords[1] << ") "
        << "with site index " << nearest->indices[0] << ";\n"
        << "  however, input site " << nearest->indices[0] << " is actually ("
        << lat[nearest->indices[0]] << ", " << lon[nearest->indices[0]] << ")";

    // Expected result after a fix: the nearest input site is site 1
    // (not a positive control: this check fails on the current code as well)
    EXPECT_TRUE(nearest != NULL && nearest->indices[0] == 1U)
        << "expected nearest input site 1; matched " << describeMatch(nearest);

    treeRoot = SW_DATA_destroyTree(treeRoot);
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
    SW_KD_NODE *treeRoot = NULL;

    SW_KD_NODE *nearest =
        queryGrid(lat, lon, 3, 3, swFALSE, query, &treeRoot, &LogInfo);

    const bool queryMatched = !isnull(nearest);

    EXPECT_FALSE(queryMatched)
        << std::setprecision(8) << "query (outside the grid): (" << query[0]
        << ", " << query[1] << ")\n  grid: lat [" << lat[0] << ", " << lat[2]
        << "], lon [" << lon[0] << ", " << lon[2] << "], 3 x 3 cells\n"
        << "  matched cell [" << nearest->indices[0] << ", "
        << nearest->indices[1] << "] at (" << nearest->coords[0] << ", "
        << nearest->coords[1] << ")"
        << (EQ(nearest->maxDist, -1.) ? ", an interior cell" : ", an edge cell"
           );

    nearest =
        queryGrid(lat, lon, 3, 3, swFALSE, queryInterior, &treeRoot, &LogInfo);
    EXPECT_TRUE(isMatch(nearest, 1U, 1U))
        << "positive control (inside cell [1, 1]): matched "
        << describeMatch(nearest);

    nearest =
        queryGrid(lat, lon, 3, 3, swFALSE, queryEdge, &treeRoot, &LogInfo);
    EXPECT_TRUE(isMatch(nearest, 2U, 1U))
        << "positive control (inside edge cell [2, 1]): matched "
        << describeMatch(nearest);

    treeRoot = SW_DATA_destroyTree(treeRoot);
}

// Check that a one-row input grid does not read out-of-bounds latitude values
TEST(KDTreeTest, KDTreeGridOneRow) {
    LOG_INFO LogInfo;
    sw_init_logs(NULL, &LogInfo);

    // one-row grid (1 x 3 cells) with 1-degree resolution,
    // centered at (40, -109)
    // lat[1] = 89.0 is not part of the grid (one row): a read beyond the
    // first latitude would inflate the distance limit (maxDist);
    // see `KDTreeGridOneRowHeap` for a variant that sanitizers check
    double lat[] = {40.0, 89.0};
    double lon[] = {-110.0, -109.0, -108.0};
    double query[2] = {40.0, -100.0}; // the query is 8 degrees east of the grid
    // positive control: inside edge cell [0, 2]
    double queryInside[2] = {40.2, -108.1};
    SW_KD_NODE *treeRoot = NULL;

    SW_KD_NODE *nearest =
        queryGrid(lat, lon, 1, 3, swFALSE, query, &treeRoot, &LogInfo);

    const bool queryMatched = !isnull(nearest);

    EXPECT_FALSE(queryMatched)
        << std::setprecision(6) << "query (outside the grid): (" << query[0]
        << ", " << query[1] << ")\n  matched cell [" << nearest->indices[0]
        << ", " << nearest->indices[1] << "] at (" << nearest->coords[0] << ", "
        << nearest->coords[1] << ") based on a distance limit of "
        << std::sqrt(nearest->maxDist) << " km\n"
        << "  (the actual 1-degree resolution of the grid is about 85 km)";

    nearest =
        queryGrid(lat, lon, 1, 3, swFALSE, queryInside, &treeRoot, &LogInfo);
    EXPECT_TRUE(isMatch(nearest, 0U, 2U))
        << "positive control (inside cell [0, 2]): matched "
        << describeMatch(nearest);

    treeRoot = SW_DATA_destroyTree(treeRoot);
}

// Same as `KDTreeGridOneRow`, but with a latitude array of exactly one
// element on the heap: a sanitizer build (`make test_sanitizer`) would report
// an out-of-bounds read; other builds cannot detect it (no expectation on the
// match, because a value read out of bounds would be undefined)
TEST(KDTreeTest, KDTreeGridOneRowHeap) {
    LOG_INFO LogInfo;
    sw_init_logs(NULL, &LogInfo);

    double *lat = (double *) Mem_Malloc(sizeof(double), "test", &LogInfo);
    sw_fail_on_error(ROOT_PROC, &LogInfo); // exit if unexpected error
    lat[0] = 40.0;

    double lon[] = {-110.0, -109.0, -108.0};
    double query[2] = {40.0, -108.1};
    SW_KD_NODE *treeRoot = NULL;

    (void) queryGrid(lat, lon, 1, 3, swFALSE, query, &treeRoot, &LogInfo);

    treeRoot = SW_DATA_destroyTree(treeRoot);
    free(lat);
}

// Check that 2-D and equivalent 1-D coordinate variables give the same match
TEST(KDTreeTest, KDTreeGrid2DCoordsEdge) {
    LOG_INFO LogInfo;
    sw_init_logs(NULL, &LogInfo);

    // 3x3 grid with 1-degree latitude and 0.2-degree longitude resolution,
    // centered at (41, -109); the narrow longitude spacing (about 17 km)
    // makes the wrong edge limit from 2-D coordinates smaller than the
    // distance of the query to the edge cell
    double lat1D[] = {40.0, 41.0, 42.0};
    double lon1D[] = {-109.2, -109.0, -108.8};
    double lat2D[9];
    double lon2D[9];
    // the query lies 0.3 degrees (about 33 km) north of the center of edge
    // cell [2, 1], i.e., inside that cell (which extends to 42.5)
    double query[2] = {42.3, -109.0};
    SW_KD_NODE *treeRoot = NULL;
    SW_KD_NODE *nearest = NULL;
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
            &treeRoot,
            &LogInfo
        );

        EXPECT_TRUE(isMatch(nearest, 2U, 1U))
            << std::setprecision(6) << (is2D ? "2-D" : "1-D")
            << " coordinates: query (inside edge cell [2, 1]): (" << query[0]
            << ", " << query[1] << ")\n"
            << "  matched " << describeMatch(nearest)
            << " instead of the expected edge cell [2, 1] at (42, -109)";

        treeRoot = SW_DATA_destroyTree(treeRoot);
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
    // query at 180.1 degrees, normalized as in `write_indices()`;
    // nearest cell is [1, 1] at 179.8 (0.3 degrees away),
    // not [1, 2] at 180.8 = -179.2 (0.7 degrees away)
    double query[2] = {51.0, -179.9};
    // positive control: same side of the antimeridian as cell [1, 1]
    double queryControl[2] = {51.0, 179.7};
    SW_KD_NODE *treeRoot = NULL;

    SW_KD_NODE *nearest =
        queryGrid(lat, lon, 3, 3, swFALSE, query, &treeRoot, &LogInfo);

    EXPECT_TRUE(isMatch(nearest, 1U, 1U))
        << std::setprecision(6) << "query (across the antimeridian): ("
        << query[0] << ", " << query[1] << ")\n  matched "
        << describeMatch(nearest)
        << " instead of the nearer cell [1, 1] at (51, 179.8)";

    nearest =
        queryGrid(lat, lon, 3, 3, swFALSE, queryControl, &treeRoot, &LogInfo);
    EXPECT_TRUE(isMatch(nearest, 1U, 1U))
        << "positive control (inside cell [1, 1]): matched "
        << describeMatch(nearest);

    treeRoot = SW_DATA_destroyTree(treeRoot);
}

// Check that the search does not skip the nearest point across a longitude
// split; the pruning bound converts the longitude difference to km at the
// mean latitude of query and splitting node, which overestimates the
// distance to points beyond the split that lie closer to the pole
TEST(KDTreeTest, KDTreeGridPruningLongitude) {
    LOG_INFO LogInfo;
    sw_init_logs(NULL, &LogInfo);

    // Tree built by hand (insertion order defines the structure):
    //   level 0 (latitude split):  root  (30.0, 5.0)
    //   level 1 (longitude split): split (31.0, 1.0), right of root
    //   level 2: best on query side (40.79, 0.0), left of split
    //   level 2: nearest            (40.0, 1.0), right of split
    double points[4][2] = {{30.0, 5.0}, {31.0, 1.0}, {40.79, 0.0}, {40.0, 1.0}};
    unsigned int indices[4][2] = {{0, 0}, {1, 0}, {2, 0}, {3, 0}};
    // query: point 2 is 0.79 degrees latitude away (about 87.7 km),
    // point 3 is 1 degree longitude away at 40 N (about 85.4 km);
    // the bound across the split at longitude 1.0 uses the km per degree
    // longitude at 35.5 N (mean of query and split node), i.e., about
    // 90.7 km > 87.7 km, so point 3 is skipped
    double query[2] = {40.0, 0.0};
    // positive control: query at point 3
    double queryControl[2] = {40.0, 1.0};
    SW_KD_NODE *treeRoot = NULL;
    SW_KD_NODE *nearest = NULL;
    double bestDist;
    int k;

    for (k = 0; k < 4; k++) {
        treeRoot =
            SW_DATA_addNode(treeRoot, points[k], indices[k], -1., 0, &LogInfo);
        sw_fail_on_error(ROOT_PROC, &LogInfo); // exit if unexpected error
    }

    bestDist = DBL_MAX;
    SW_DATA_queryTree(treeRoot, query, 0, swTRUE, &nearest, &bestDist);

    EXPECT_TRUE(isMatch(nearest, 3U, 0U))
        << std::setprecision(6) << "query: (" << query[0] << ", " << query[1]
        << ")\n  matched " << describeMatch(nearest) << " at "
        << std::sqrt(bestDist)
        << " km instead of the nearest point [3, 0] at (40, 1), about 85.4 km";

    nearest = NULL;
    bestDist = DBL_MAX;
    SW_DATA_queryTree(treeRoot, queryControl, 0, swTRUE, &nearest, &bestDist);
    EXPECT_TRUE(isMatch(nearest, 3U, 0U))
        << "positive control (at point 3): matched " << describeMatch(nearest);

    (void) SW_DATA_destroyTree(treeRoot);
}

// Check that edge cells accept points only up to half a cell beyond their
// center (i.e., within the cell).
// Note: this test passes only once points outside the grid are rejected as
// well (see `KDTreeGridOutsidePoint`); with only the edge limit fixed, the
// query matches the interior cell [1, 1], which has no distance limit.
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
    SW_KD_NODE *treeRoot = NULL;

    SW_KD_NODE *nearest =
        queryGrid(lat, lon, 3, 3, swFALSE, query, &treeRoot, &LogInfo);

    EXPECT_TRUE(isnull(nearest))
        << std::setprecision(6) << "query (0.2 degrees beyond the grid): ("
        << query[0] << ", " << query[1] << ")\n  matched "
        << describeMatch(nearest) << " with a distance limit of "
        << std::sqrt(nearest->maxDist) << " km (half a cell is about 56 km)";

    nearest =
        queryGrid(lat, lon, 3, 3, swFALSE, queryControl, &treeRoot, &LogInfo);
    EXPECT_TRUE(isMatch(nearest, 2U, 1U))
        << "positive control (inside edge cell [2, 1]): matched "
        << describeMatch(nearest);

    treeRoot = SW_DATA_destroyTree(treeRoot);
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

    // query at the center of cell [1, 1], in m
    double query[2] = {11000.0, 21000.0};
    SW_KD_NODE *treeRoot = NULL;
    SW_KD_NODE *nearest = NULL;
    double bestDist = DBL_MAX;

    SW_DATA_create_tree(
        &treeRoot,
        y2D,
        x2D,
        3,
        3,
        swFALSE, // isInDomDiscrete
        swTRUE,  // has2DCoordVars
        swFALSE, // inPrimCRSIsGeo
        yxConvs,
        &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo); // exit if unexpected error

    SW_DATA_queryTree(treeRoot, query, 0, swFALSE, &nearest, &bestDist);

    // the matched cell must hold converted coordinates (equal to the query);
    // the cell index alone is not sufficient: unconverted interior cells
    // can be matched because they have no distance limit
    const bool matchedConverted = isMatch(nearest, 1U, 1U) &&
                                  EQ(nearest->coords[0], query[0]) &&
                                  EQ(nearest->coords[1], query[1]);

    EXPECT_TRUE(matchedConverted)
        << std::setprecision(8) << "query (center of cell [1, 1], m): ("
        << query[0] << ", " << query[1] << ")\n  matched "
        << describeMatch(nearest)
        << "; expected cell [1, 1] at (11000, 21000), i.e., in m";

    treeRoot = SW_DATA_destroyTree(treeRoot);
    cv_free(km2m);
    ut_free(km);
    ut_free(m);
    ut_free_system(system);
}
#endif // SWUDUNITS
} // namespace
#endif // SWNETCDF
