#include "include/generic.h"             // for Bool, swFALSE
#include "include/SW_datastructs.h"      // for LOG_INFO, SW_RUN
#include "include/SW_Defines.h"          // for SWRC_PARAM_NMAX, SW_MISSING
#include "include/SW_Main_lib.h"         // for sw_fail_on_error, sw_init_logs
#include "include/SW_Site.h"             // for SWRC_check_parameters, chec...
#include "tests/gtests/sw_testhelpers.h" // for SiteFixtureTest, length
#include "gmock/gmock.h"                 // for HasSubstr, MakePredicateFor...
#include "gtest/gtest.h"                 // for Test, EXPECT_FALSE, TestInf...
#include <math.h>                        // for NAN, INFINITY, fmax, fmin
#include <stdio.h>                       // for NULL
#include <string.h>                      // for memset

using ::testing::HasSubstr;
using ::testing::Not;

// NOLINTBEGIN(cppcoreguidelines-avoid-non-const-global-variables)
extern double (*test_soilLayerWeightRange)(double, double, double, double);

// NOLINTEND(cppcoreguidelines-avoid-non-const-global-variables)


namespace {
// List SWRC Campbell1974: all PTFs
const char *const ns_ptfca2C1974[] = {
    "Campbell1974", "Cosby1984AndOthers", "Cosby1984"
};

// List SWRC vanGenuchten1980: all PTFs
const char *const ns_ptfa2vG1980[] = {"vanGenuchten1980", "Rosetta3"};

// List SWRC vanGenuchten1980: PTFs implemented in SOILWAT2
const char *const ns_ptfc2vG1980[] = {"vanGenuchten1980"};

// List SWRC FXW: all PTFs
const char *const ns_ptfa2FXW[] = {"FXW", "neuroFX2021"};

// List SWRC FXW: PTFs implemented in SOILWAT2
const char *const ns_ptfc2FXW[] = {"FXW"};

// Test pedotransfer functions
TEST(SiteTest, SitePTFs) {
    LOG_INFO LogInfo;
    // Initialize logs and silence warn/error reporting
    sw_init_logs(NULL, &LogInfo);

    // inputs
    double swrcp[SWRC_PARAM_NMAX];
    double const sand = 0.33;
    double const clay = 0.33;
    double const gravel = 0.1;
    double const bdensity = 1.4;
    unsigned int swrc_type;
    unsigned int k;


    //--- Matching PTF-SWRC pairs
    // (k starts at 1 because 0 holds the SWRC)

    swrc_type = encode_str2swrc((char *) ns_ptfca2C1974[0], &LogInfo);
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    for (k = 1; k < sw_length(ns_ptfca2C1974); k++) {
        SWRC_PTF_estimate_parameters(
            encode_str2ptf((char *) ns_ptfca2C1974[k]),
            swrcp,
            sand,
            clay,
            gravel,
            bdensity,
            &LogInfo
        );
        sw_fail_on_error(
            ROOT_PROC, &LogInfo
        ); // exit test program if unexpected error

        EXPECT_TRUE((bool) SWRC_check_parameters(swrc_type, swrcp, &LogInfo));
        sw_fail_on_error(
            ROOT_PROC, &LogInfo
        ); // exit test program if unexpected error
    }

    swrc_type = encode_str2swrc((char *) ns_ptfc2vG1980[0], &LogInfo);
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    for (k = 1; k < sw_length(ns_ptfc2vG1980); k++) {
        SWRC_PTF_estimate_parameters(
            encode_str2ptf((char *) ns_ptfc2vG1980[k]),
            swrcp,
            sand,
            clay,
            gravel,
            bdensity,
            &LogInfo
        );
        sw_fail_on_error(
            ROOT_PROC, &LogInfo
        ); // exit test program if unexpected error

        EXPECT_TRUE((bool) SWRC_check_parameters(swrc_type, swrcp, &LogInfo));
        sw_fail_on_error(
            ROOT_PROC, &LogInfo
        ); // exit test program if unexpected error
    }

    swrc_type = encode_str2swrc((char *) ns_ptfc2FXW[0], &LogInfo);
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    for (k = 1; k < sw_length(ns_ptfc2FXW); k++) {
        SWRC_PTF_estimate_parameters(
            encode_str2ptf((char *) ns_ptfc2FXW[k]),
            swrcp,
            sand,
            clay,
            gravel,
            bdensity,
            &LogInfo
        );
        sw_fail_on_error(
            ROOT_PROC, &LogInfo
        ); // exit test program if unexpected error

        EXPECT_TRUE((bool) SWRC_check_parameters(swrc_type, swrcp, &LogInfo));
        sw_fail_on_error(
            ROOT_PROC, &LogInfo
        ); // exit test program if unexpected error
    }
}

// Test fatal failures of PTF estimation
TEST(SiteTest, SitePTFsDeathTest) {
    LOG_INFO LogInfo;
    // Initialize logs and silence warn/error reporting
    sw_init_logs(NULL, &LogInfo);

    double swrcp[SWRC_PARAM_NMAX];
    double const sand = 0.33;
    double const clay = 0.33;
    double const gravel = 0.1;
    double const bdensity = 1.4;
    unsigned int ptf_type;


    //--- Test unimplemented PTF
    ptf_type = N_PTFs + 1;

    SWRC_PTF_estimate_parameters(
        ptf_type, swrcp, sand, clay, gravel, bdensity, &LogInfo
    );
    // expect error: don't exit test program via `sw_fail_on_error(ROOT_PROC,
    // &LogInfo)`

    // Detect failure by error message
    EXPECT_THAT(
        LogInfo.errorMsg, HasSubstr("PTF is not implemented in SOILWAT2")
    );
}

// Test PTF-SWRC pairings
TEST(SiteTest, SitePTF2SWRC) {
    unsigned int k; // `sw_length()` returns "size_t"
    Bool res = swFALSE;

    for (k = 1; k < sw_length(ns_ptfca2C1974); k++) {
        res = check_SWRC_vs_PTF(
            (char *) ns_ptfca2C1974[0], (char *) ns_ptfca2C1974[k]
        );
        EXPECT_TRUE((bool) res);

        res = check_SWRC_vs_PTF(
            (char *) ns_ptfa2vG1980[0], (char *) ns_ptfca2C1974[k]
        );
        EXPECT_FALSE((bool) res);

        res = check_SWRC_vs_PTF(
            (char *) ns_ptfa2FXW[0], (char *) ns_ptfca2C1974[k]
        );
        EXPECT_FALSE((bool) res);
    }

    for (k = 1; k < sw_length(ns_ptfa2vG1980); k++) {
        res = check_SWRC_vs_PTF(
            (char *) ns_ptfa2vG1980[0], (char *) ns_ptfa2vG1980[k]
        );
        EXPECT_FALSE((bool) res);

        res = check_SWRC_vs_PTF(
            (char *) ns_ptfca2C1974[0], (char *) ns_ptfa2vG1980[k]
        );
        EXPECT_FALSE((bool) res);

        res = check_SWRC_vs_PTF(
            (char *) ns_ptfa2FXW[0], (char *) ns_ptfa2vG1980[k]
        );
        EXPECT_FALSE((bool) res);
    }


    for (k = 1; k < sw_length(ns_ptfa2FXW); k++) {
        res =
            check_SWRC_vs_PTF((char *) ns_ptfa2FXW[0], (char *) ns_ptfa2FXW[k]);
        EXPECT_FALSE((bool) res);

        res = check_SWRC_vs_PTF(
            (char *) ns_ptfca2C1974[0], (char *) ns_ptfa2FXW[k]
        );
        EXPECT_FALSE((bool) res);

        res = check_SWRC_vs_PTF(
            (char *) ns_ptfa2vG1980[0], (char *) ns_ptfa2FXW[k]
        );
        EXPECT_FALSE((bool) res);
    }
}

// Test fatal failures of SWRC parameter checks
TEST(SiteTest, SiteSWRCpChecksDeathTest) {
    LOG_INFO LogInfo;
    // Initialize logs and silence warn/error reporting
    sw_init_logs(NULL, &LogInfo);

    // inputs
    double swrcp[SWRC_PARAM_NMAX];
    unsigned int swrc_type;


    //--- Test unimplemented SWRC
    swrc_type = N_SWRCs + 1;

    SWRC_check_parameters(swrc_type, swrcp, &LogInfo);
    // expect error: don't exit test program via `sw_fail_on_error(ROOT_PROC,
    // &LogInfo)`

    // Detect failure by error message
    EXPECT_THAT(LogInfo.errorMsg, HasSubstr("is not implemented"));
}

// Test nonfatal failures of SWRC parameter checks
TEST(SiteTest, SiteSWRCpChecks) {
    LOG_INFO LogInfo;
    // Initialize logs and silence warn/error reporting
    sw_init_logs(NULL, &LogInfo);

    // inputs
    double swrcp[SWRC_PARAM_NMAX];
    double tmp;
    unsigned int swrc_type;


    //--- SWRC: Campbell1974
    swrc_type = encode_str2swrc((char *) "Campbell1974", &LogInfo);
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error
    memset(swrcp, 0, SWRC_PARAM_NMAX * sizeof(swrcp[0]));
    swrcp[0] = 24.2159;
    swrcp[1] = 0.4436;
    swrcp[2] = 10.3860;
    swrcp[3] = 14.14351;
    EXPECT_TRUE((bool) SWRC_check_parameters(swrc_type, swrcp, &LogInfo));
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    // Param1 = psi_sat (> 0)
    tmp = swrcp[0];
    swrcp[0] = NAN;
    EXPECT_FALSE((bool) SWRC_check_parameters(swrc_type, swrcp, &LogInfo));
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error
    swrcp[0] = -1.;
    EXPECT_FALSE((bool) SWRC_check_parameters(swrc_type, swrcp, &LogInfo));
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error
    swrcp[0] = tmp;

    // Param2 = theta_sat (0-1)
    tmp = swrcp[1];
    swrcp[1] = -1.;
    EXPECT_FALSE((bool) SWRC_check_parameters(swrc_type, swrcp, &LogInfo));
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error
    swrcp[1] = 1.5;
    EXPECT_FALSE((bool) SWRC_check_parameters(swrc_type, swrcp, &LogInfo));
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error
    swrcp[1] = tmp;

    // Param3 = beta (!= 0)
    tmp = swrcp[2];
    swrcp[2] = 0.;
    EXPECT_FALSE((bool) SWRC_check_parameters(swrc_type, swrcp, &LogInfo));
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error
    swrcp[2] = tmp;


    //--- Fail SWRC: vanGenuchten1980
    swrc_type = encode_str2swrc((char *) "vanGenuchten1980", &LogInfo);
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error
    memset(swrcp, 0, SWRC_PARAM_NMAX * sizeof(swrcp[0]));
    swrcp[0] = 0.1246;
    swrcp[1] = 0.4445;
    swrcp[2] = 0.0112;
    swrcp[3] = 1.2673;
    swrcp[4] = 7.7851;
    EXPECT_TRUE((bool) SWRC_check_parameters(swrc_type, swrcp, &LogInfo));
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error


    // Param1 = theta_res (0-1)
    tmp = swrcp[0];
    swrcp[0] = NAN;
    EXPECT_FALSE((bool) SWRC_check_parameters(swrc_type, swrcp, &LogInfo));
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error
    swrcp[0] = -1.;
    EXPECT_FALSE((bool) SWRC_check_parameters(swrc_type, swrcp, &LogInfo));
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error
    swrcp[0] = 1.5;
    EXPECT_FALSE((bool) SWRC_check_parameters(swrc_type, swrcp, &LogInfo));
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error
    swrcp[0] = tmp;

    // Param2 = theta_sat (0-1 & > theta_res)
    tmp = swrcp[1];
    swrcp[1] = -1.;
    EXPECT_FALSE((bool) SWRC_check_parameters(swrc_type, swrcp, &LogInfo));
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error
    swrcp[1] = 1.5;
    EXPECT_FALSE((bool) SWRC_check_parameters(swrc_type, swrcp, &LogInfo));
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error
    swrcp[1] = 0.5 * swrcp[0];
    EXPECT_FALSE((bool) SWRC_check_parameters(swrc_type, swrcp, &LogInfo));
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error
    swrcp[1] = tmp;

    // Param3 = alpha (> 0)
    tmp = swrcp[2];
    swrcp[2] = 0.;
    EXPECT_FALSE((bool) SWRC_check_parameters(swrc_type, swrcp, &LogInfo));
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error
    swrcp[2] = tmp;

    // Param4 = n (> 1)
    tmp = swrcp[3];
    swrcp[3] = 1.;
    EXPECT_FALSE((bool) SWRC_check_parameters(swrc_type, swrcp, &LogInfo));
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error
    swrcp[3] = tmp;


    //--- Fail SWRC: FXW
    swrc_type = encode_str2swrc((char *) "FXW", &LogInfo);
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error
    memset(swrcp, 0, SWRC_PARAM_NMAX * sizeof(swrcp[0]));
    swrcp[0] = 0.437461;
    swrcp[1] = 0.050757;
    swrcp[2] = 1.247689;
    swrcp[3] = 0.308681;
    swrcp[4] = 22.985379;
    swrcp[5] = 2.697338;
    EXPECT_TRUE((bool) SWRC_check_parameters(swrc_type, swrcp, &LogInfo));
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error


    // Param1 = theta_sat (0-1)
    tmp = swrcp[0];
    swrcp[0] = NAN;
    EXPECT_FALSE((bool) SWRC_check_parameters(swrc_type, swrcp, &LogInfo));
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error
    swrcp[0] = -1.;
    EXPECT_FALSE((bool) SWRC_check_parameters(swrc_type, swrcp, &LogInfo));
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error
    swrcp[0] = 1.5;
    EXPECT_FALSE((bool) SWRC_check_parameters(swrc_type, swrcp, &LogInfo));
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error
    swrcp[0] = tmp;

    // Param2 = alpha (> 0)
    tmp = swrcp[1];
    swrcp[1] = 0.;
    EXPECT_FALSE((bool) SWRC_check_parameters(swrc_type, swrcp, &LogInfo));
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error
    swrcp[1] = tmp;

    // Param3 = n (> 1)
    tmp = swrcp[2];
    swrcp[2] = 1.;
    EXPECT_FALSE((bool) SWRC_check_parameters(swrc_type, swrcp, &LogInfo));
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error
    swrcp[2] = tmp;

    // Param4 = m (> 0)
    tmp = swrcp[3];
    swrcp[3] = 0.;
    EXPECT_FALSE((bool) SWRC_check_parameters(swrc_type, swrcp, &LogInfo));
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error
    swrcp[3] = tmp;

    // Param5 = Ksat (> 0)
    tmp = swrcp[4];
    swrcp[4] = 0.;
    EXPECT_FALSE((bool) SWRC_check_parameters(swrc_type, swrcp, &LogInfo));
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error
    swrcp[4] = tmp;

    // Param6 = L (> 0)
    tmp = swrcp[5];
    swrcp[5] = 0.;
    EXPECT_FALSE((bool) SWRC_check_parameters(swrc_type, swrcp, &LogInfo));
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error
    swrcp[5] = tmp;
}

// Test 'SWRC_bulkSoilParameters'
TEST(SiteTest, SWRCBulkSoilParameters) {
    double swrcp[SWRC_PARAM_NMAX];
    double swrcpMin[SWRC_PARAM_NMAX];
    double swrcpOrg[2][SWRC_PARAM_NMAX];
    double fom;
    const double depthSapric = 50.;
    double depthT = 0.;
    double depthB = 10.;

    unsigned int k;
    const unsigned int swrc_type = 1;

    // Initialize swrcps
    for (k = 0; k < SWRC_PARAM_NMAX; k++) {
        swrcpMin[k] = 1.;
        swrcpOrg[0][k] = 10.;
        swrcpOrg[1][k] = 20.;
    }

    // Expect swrcp = mineral if organic matter is 0
    fom = 0.;
    SWRC_bulkSoilParameters(
        swrc_type, swrcp, swrcpMin, swrcpOrg, fom, depthSapric, depthT, depthB
    );

    for (k = 0; k < SWRC_PARAM_NMAX; k++) {
        EXPECT_DOUBLE_EQ(swrcp[k], swrcpMin[k]);
    }

    // Expect swrcp = fibric if organic matter is 1 and layer at surface
    fom = 1.;
    depthT = 0.;
    depthB = 0.;
    SWRC_bulkSoilParameters(
        swrc_type, swrcp, swrcpMin, swrcpOrg, fom, depthSapric, depthT, depthB
    );

    for (k = 0; k < SWRC_PARAM_NMAX; k++) {
        EXPECT_DOUBLE_EQ(swrcp[k], swrcpOrg[0][k]);
    }

    // Expect fibric < swrcp < sapric if organic matter is 1 and layer medium
    fom = 1.;
    depthT = depthSapric / 4.;
    depthB = depthT + depthSapric / 4.;
    SWRC_bulkSoilParameters(
        swrc_type, swrcp, swrcpMin, swrcpOrg, fom, depthSapric, depthT, depthB
    );

    for (k = 0; k < SWRC_PARAM_NMAX; k++) {
        EXPECT_GT(swrcp[k], swrcpOrg[0][k]);
        EXPECT_LT(swrcp[k], swrcpOrg[1][k]);
    }

    // Expect swrcp = sapric if organic matter is 1 and layer is at depth
    fom = 1.;
    depthT = depthSapric;
    depthB = depthT + 10.;
    SWRC_bulkSoilParameters(
        swrc_type, swrcp, swrcpMin, swrcpOrg, fom, depthSapric, depthT, depthB
    );

    for (k = 0; k < SWRC_PARAM_NMAX; k++) {
        EXPECT_DOUBLE_EQ(swrcp[k], swrcpOrg[1][k]);
    }

    // Expect min < swrcp < fibric if organic matter is 0-1 and layer at surface
    fom = 0.5;
    depthT = 0.;
    depthB = 0.;
    SWRC_bulkSoilParameters(
        swrc_type, swrcp, swrcpMin, swrcpOrg, fom, depthSapric, depthT, depthB
    );

    for (k = 0; k < SWRC_PARAM_NMAX; k++) {
        EXPECT_GT(swrcp[k], swrcpMin[k]);
        EXPECT_LT(swrcp[k], swrcpOrg[0][k]);
    }
}

// Test 'PTF_RawlsBrakensiek1985'
TEST(SiteTest, SitePTFRawlsBrakensiek1985) {
    LOG_INFO LogInfo;
    // Initialize logs and silence warn/error reporting
    sw_init_logs(NULL, &LogInfo);

    // declare mock INPUTS
    double theta_min;
    double clay = 0.1;
    double sand = 0.6;
    const double fom = 0.;
    double porosity = 0.4;
    int k1;
    int k2;
    int k3;

    //--- EXPECT SW_MISSING if soil texture is out of range
    // within range: sand [0.05, 0.7], clay [0.05, 0.6], porosity [0.1, 1[
    PTF_RawlsBrakensiek1985(&theta_min, 0., clay, fom, porosity, &LogInfo);
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error
    EXPECT_DOUBLE_EQ(theta_min, SW_MISSING);

    PTF_RawlsBrakensiek1985(&theta_min, 0.75, clay, fom, porosity, &LogInfo);
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error
    EXPECT_DOUBLE_EQ(theta_min, SW_MISSING);

    PTF_RawlsBrakensiek1985(&theta_min, sand, 0., fom, porosity, &LogInfo);
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error
    EXPECT_DOUBLE_EQ(theta_min, SW_MISSING);

    PTF_RawlsBrakensiek1985(&theta_min, sand, 0.65, fom, porosity, &LogInfo);
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error
    EXPECT_DOUBLE_EQ(theta_min, SW_MISSING);

    PTF_RawlsBrakensiek1985(&theta_min, sand, clay, fom, 0., &LogInfo);
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error
    EXPECT_DOUBLE_EQ(theta_min, SW_MISSING);

    PTF_RawlsBrakensiek1985(&theta_min, sand, clay, fom, 1., &LogInfo);
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error
    EXPECT_DOUBLE_EQ(theta_min, SW_MISSING);

    //--- EXPECT SW_MISSING and a warning (not an error) if organic matter > 0
    sw_init_logs(NULL, &LogInfo); // reset warnings
    PTF_RawlsBrakensiek1985(&theta_min, sand, clay, 0.01, porosity, &LogInfo);
    // exit test program if unexpected error
    sw_fail_on_error(ROOT_PROC, &LogInfo);
    EXPECT_DOUBLE_EQ(theta_min, SW_MISSING);
    ASSERT_EQ(LogInfo.numWarnings, 1);
    EXPECT_THAT(
        LogInfo.warningMsgs[0], HasSubstr("organic matter is not supported")
    );


    // Check that `theta_min` is reasonable over ranges of soil properties
    for (k1 = 0; k1 <= 5; k1++) {
        sand = 0.05 + (double) k1 / 5. * (0.7 - 0.05);

        for (k2 = 0; k2 <= 5; k2++) {
            clay = 0.05 + (double) k2 / 5. * (0.6 - 0.05);

            for (k3 = 0; k3 <= 5; k3++) {
                porosity = 0.1 + (double) k3 / 5. * (0.99 - 0.1);

                PTF_RawlsBrakensiek1985(
                    &theta_min, sand, clay, fom, porosity, &LogInfo
                );
                // exit test program if unexpected error
                sw_fail_on_error(ROOT_PROC, &LogInfo);

                EXPECT_GE(theta_min, 0.);
                EXPECT_LT(theta_min, porosity);
            }
        }
    }

    // Expect theta_min = 0 if sand = 0.4, clay = 0.5, fom = 0., porosity = 0.1
    PTF_RawlsBrakensiek1985(&theta_min, 0.4, 0.5, 0.0, 0.1, &LogInfo);
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error
    EXPECT_DOUBLE_EQ(theta_min, 0);
}

TEST(SiteTest, EstimateSoilEvaporationParameters) {
    const double maxDepthEs = 15.;
    double sevco;
    double prevco;
    // Six test datasets, see example code of rSW2data::calc_BareSoilEvapCoefs()
    const int nTestCases = 8;
    const LyrIndex nMaxSoilLayers = 9;
    double evco[9];
    const double expectedEvCo[8][9] = {
        {0.8111, 0.1532, 0.0357},
        {0.8574, 0.1223, 0.0203},
        {0.8716, 0.1119, 0.0165},
        {0.9363, 0.0637, 0.0000},
        {0.8111, 0.1532, 0.0357},
        {1.},
        {0.8111, 0.1532, 0.0357},
        {1.}
    };
    const LyrIndex nSoilLayers[8] = {
        nMaxSoilLayers, 3, 3, 3, 3, 3, nMaxSoilLayers, nMaxSoilLayers
    };
    const double depth[8][9] = {
        {5, 10, 20, 30, 40, 60, 80, 100, 150},
        {5, 10, 20},
        {5, 10, 15},
        {5, 15, 30},
        {5, 10, 15},
        {20, 30, 100},
        {5, 10, 20, 30, 40, 60, 80, 100, 150},
        {5, 10, 20, 30, 40, 60, 80, 100, 150}
    };
    const double width[8][9] = {
        {5, 5, 10, 10, 10, 20, 20, 20, 50},
        {5, 5, 10},
        {5, 5, 5},
        {5, 10, 15},
        {5, 5, 5},
        {20, 10, 70},
        {5, 5, 10, 10, 10, 20, 20, 20, 50},
        {5, 5, 10, 10, 10, 20, 20, 20, 50}
    };
    const double sand[8][9] = {
        {0.51, 0.44, 0.35, 0.32, 0.31, 0.32, 0.57, 0.57},
        {0.50, 0.40, 0.30},
        {0.25, 0.30, 0.35},
        {1.00, 0.30, 0.00},
        {1.25, 1.00, 0.00}, // estimate_evco() does not check for bad inputs
        {0.25, 0.30, 0.35},
        {0.51, 0.44, 0.35, 0.32, 0.31, 0.32, 0.57, 0.57},
        {0.51, 0.44, 0.35, 0.32, 0.31, 0.32, 0.57, 0.57}
    };
    const double clay[8][9] = {
        {0.15, 0.26, 0.41, 0.45, 0.47, 0.47, 0.28, 0.28},
        {0.20, 0.20, 0.25},
        {0.15, 0.25, 0.25},
        {0.00, 0.25, 1.00},
        {0.15, 0.00, 1.00},
        {0.15, 0.25, 0.25},
        {0.15, 0.26, 0.41, 0.45, 0.47, 0.47, 0.28, 0.28},
        {0.15, 0.26, 0.41, 0.45, 0.47, 0.47, 0.28, 0.28}
    };
    const double impermeability[8][9] = {
        {0.}, {0.}, {0.}, {0.}, {0.}, {0.}, {0., 0., 0., 1.}, {0., 1.}
    };


    for (int kt = 0; kt < nTestCases; kt++) {
        estimate_evco(
            evco,
            depth[kt],
            width[kt],
            sand[kt],
            clay[kt],
            impermeability[kt],
            nSoilLayers[kt]
        );

        sevco = 0.;  // sum acros evcos
        prevco = 1.; // previous evco per unit soil depth

        for (LyrIndex ks = 0; ks < nSoilLayers[kt]; ks++) {
            sevco += evco[ks];

            // Check for identical value as rSW2data::calc_BareSoilEvapCoefs()
            EXPECT_DOUBLE_EQ(evco[ks], expectedEvCo[kt][ks])
                << "test = " << kt << ": layer = " << ks;

            if (ks == 0 || LE(depth[kt][ks], maxDepthEs) ||
                (ks > 0 && LT(depth[kt][ks - 1], maxDepthEs))) {
                // Check that evco within [0, 1] if layer is less than max depth
                EXPECT_GE(evco[ks], 0.)
                    << "test = " << kt << ": layer = " << ks;
                EXPECT_LE(evco[ks], 1.)
                    << "test = " << kt << ": layer = " << ks;
            } else {
                // Check that evcos are 0 if layer deeper than max depth
                EXPECT_DOUBLE_EQ(evco[ks], 0.)
                    << "test = " << kt << ": layer = " << ks;
            }

            // Check for weak monotonic decrease of evcos per depth unit
            EXPECT_LE(evco[ks] / depth[kt][ks], prevco)
                << "test = " << kt << ": layer = " << ks;
            prevco = evco[ks] / depth[kt][ks];
        }

        // Check that evcos sum to 1 across soil profile
        EXPECT_NEAR(sevco, 1., 1e-4) << "test = " << kt;
    }
}

// Test estimated evco for shallow soils and impermeable top layers (W3C-10)
TEST(SiteTest, EstimateSoilEvaporationParametersShallowImpermeable) {
    const int nTestCases = 4;
    double evco[3];
    const LyrIndex nSoilLayers[4] = {1, 2, 3, 1};
    const double depth[4][3] = {{10}, {5, 10}, {5, 10, 20}, {10}};
    const double width[4][3] = {{10}, {5, 5}, {5, 5, 10}, {10}};
    const double sand[4][3] = {{0.5}, {0.5, 0.4}, {0.5, 0.4, 0.3}, {0.5}};
    const double clay[4][3] = {{0.2}, {0.2, 0.2}, {0.2, 0.2, 0.25}, {0.2}};
    const double impermeability[4][3] = {{0.}, {0., 0.}, {1.}, {1.}};
    // Soils shallower than maximum depth of 15 cm (cases 0, 1):
    // evco are positive within and sum to 1 across the soil profile;
    // impermeable top layer (cases 2, 3): all evco are 0 (and not NaN)
    const double expectedSum[4] = {1., 1., 0., 0.};

    for (int kt = 0; kt < nTestCases; kt++) {
        estimate_evco(
            evco,
            depth[kt],
            width[kt],
            sand[kt],
            clay[kt],
            impermeability[kt],
            nSoilLayers[kt]
        );

        double sevco = 0.;
        for (LyrIndex ks = 0; ks < nSoilLayers[kt]; ks++) {
            EXPECT_TRUE(isfinite(evco[ks]))
                << "test = " << kt << ": layer = " << ks;
            EXPECT_GE(evco[ks], 0.) << "test = " << kt << ": layer = " << ks;
            if (expectedSum[kt] > 0.) {
                EXPECT_GT(evco[ks], 0.)
                    << "test = " << kt << ": layer = " << ks;
            }
            sevco += evco[ks];
        }

        EXPECT_NEAR(sevco, expectedSum[kt], 1e-4) << "test = " << kt;
    }
}

// Test that `SW_SIT_init_run` fails on bad soil inputs
TEST_F(SiteFixtureTest, SiteSoilEvaporationParametersDeathTest) {

    // Check error for bad bare-soil evaporation coefficient (should be [0-1])
    SW_Run.SiteIn->methodEvCo = 0; // do not estimate evco
    SW_Run.RunIn.SoilRunIn.evap_coeff[0] = -0.5;

    SW_SIT_init_run(
        SW_Run.VegProdIn,
        &SW_Run.VegProdSim,
        SW_Run.SiteIn,
        &SW_Run.RunIn.SiteRunIn,
        &SW_Run.SiteSim,
        &SW_Run.RunIn.SoilRunIn,
        SW_Run.RunIn.SiteRunIn.n_layers,
        &LogInfo
    );
    // expect error: don't exit test program via `sw_fail_on_error(ROOT_PROC,
    // &LogInfo)`

    // Detect failure by error message
    EXPECT_THAT(
        LogInfo.errorMsg,
        HasSubstr("'bare-soil evaporation coefficient' has an invalid value")
    );
}

// Test the number of soil layers with bare-soil evaporation potential
TEST(SiteTest, SiteNLayersBareSoilEvaporation) {
    const LyrIndex nl = 5;
    double evco0[nl] = {0., 0., 0., 0., 0.};
    double evco1[nl] = {0.5, 0.5, 0., 0., 0.};
    double evco2[nl] = {0.5, 0., 0.5, 0., 0.};
    double evco3[nl] = {0., 0., 0., 0., 1.};

    EXPECT_EQ(nlayers_bsevap(evco0, nl), 0u);
    EXPECT_EQ(nlayers_bsevap(evco1, nl), 2u);
    EXPECT_EQ(nlayers_bsevap(evco2, nl), 3u);
    EXPECT_EQ(nlayers_bsevap(evco3, nl), 5u);
}

// Test that zero bare-soil evaporation coefficients remain zero
TEST_F(SiteFixtureTest, SiteSoilEvaporationParametersZero) {
    LyrIndex s;

    SW_Run.SiteIn->methodEvCo = 0; // do not estimate evco
    ForEachSoilLayer(s, SW_Run.RunIn.SiteRunIn.n_layers) {
        SW_Run.RunIn.SoilRunIn.evap_coeff[s] = 0.;
    }

    SW_SIT_init_run(
        SW_Run.VegProdIn,
        &SW_Run.VegProdSim,
        SW_Run.SiteIn,
        &SW_Run.RunIn.SiteRunIn,
        &SW_Run.SiteSim,
        &SW_Run.RunIn.SoilRunIn,
        SW_Run.RunIn.SiteRunIn.n_layers,
        &LogInfo
    );
    // exit test program if unexpected error
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    EXPECT_EQ(SW_Run.SiteSim.n_evap_lyrs, 0u);
    ForEachSoilLayer(s, SW_Run.RunIn.SiteRunIn.n_layers) {
        EXPECT_DOUBLE_EQ(SW_Run.RunIn.SoilRunIn.evap_coeff[s], 0.)
            << "layer = " << s + 1;
    }
}

// Test that organic matter with the legacy PTF (Cosby1984AndOthers, i.e.,
// PTF_RawlsBrakensiek1985()) and estimated swc_min does not stop the run
// (W3C-07): swc_min falls back to the "realistic" lower limit
TEST_F(SiteFixtureTest, SiteLegacyPTFWithOrganicMatter) {
    ASSERT_EQ(
        SW_Run.SiteIn->site_ptf_type, (unsigned int) sw_Cosby1984AndOthers
    );
    ASSERT_LT(SW_Run.SiteIn->SWCMinVal, 0.); // swc_min is estimated

    SW_Run.RunIn.SoilRunIn.fractionWeight_om[0] = 0.01;

    SW_SIT_init_run(
        SW_Run.VegProdIn,
        &SW_Run.VegProdSim,
        SW_Run.SiteIn,
        &SW_Run.RunIn.SiteRunIn,
        &SW_Run.SiteSim,
        &SW_Run.RunIn.SoilRunIn,
        SW_Run.RunIn.SiteRunIn.n_layers,
        &LogInfo
    );
    // exit test program if unexpected error
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    EXPECT_TRUE(isfinite(SW_Run.SiteSim.swcBulk_min[0]));
    EXPECT_GT(SW_Run.SiteSim.swcBulk_min[0], 0.);
    EXPECT_LT(SW_Run.SiteSim.swcBulk_min[0], SW_Run.SiteSim.swcBulk_wiltpt[0]);
}

// Test estimated evco with an impermeable top layer (W3C-10):
// no bare-soil evaporation, no NaN, and no normalization warning
TEST_F(SiteFixtureTest, SiteSoilEvaporationParametersImpermeableTop) {
    LyrIndex s;

    SW_Run.SiteIn->methodEvCo = 1; // estimate evco
    SW_Run.RunIn.SoilRunIn.impermeability[0] = 1.;

    SW_SIT_init_run(
        SW_Run.VegProdIn,
        &SW_Run.VegProdSim,
        SW_Run.SiteIn,
        &SW_Run.RunIn.SiteRunIn,
        &SW_Run.SiteSim,
        &SW_Run.RunIn.SoilRunIn,
        SW_Run.RunIn.SiteRunIn.n_layers,
        &LogInfo
    );
    // exit test program if unexpected error
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    EXPECT_EQ(SW_Run.SiteSim.n_evap_lyrs, 0u);
    ForEachSoilLayer(s, SW_Run.RunIn.SiteRunIn.n_layers) {
        EXPECT_DOUBLE_EQ(SW_Run.RunIn.SoilRunIn.evap_coeff[s], 0.)
            << "layer = " << s + 1;
    }

    for (int k = 0; k < LogInfo.numWarnings && k < MAX_MSGS; k++) {
        EXPECT_THAT(
            LogInfo.warningMsgs[k],
            Not(HasSubstr("Normalization was applied to evaporation"))
        );
    }
}

TEST_F(SiteFixtureTest, EstimateRootingProfileParameters) {
    // Seven test datasets
    const int nTestCases = 7;
    const LyrIndex nMaxSoilLayers = 8;
    unsigned int kv;
    LyrIndex ks;
    double strco;
    double expectedSumTrco;
    double trco[NVEGTYPES][MAX_LAYERS];
    const LyrIndex nSoilLayers[7] = {
        nMaxSoilLayers, nMaxSoilLayers, 3, 3, 3, 1, 1
    };
    const double depth[7][8] = {
        {5, 10, 20, 30, 40, 60, 80, 100},
        {5, 10, 20, 30, 40, 60, 80, 100},
        {100, 150, 500},
        {100, 150, 500},
        {1, 5, 10},
        {10},
        {10}
    };
    const double impermeability[7][8] = {
        {0.},
        {0., 0., 0., 0.8, 0., 0., 1., 0.},
        {0.},
        {1., 0., 0.},
        {0.},
        {0.},
        {0.9}
    };


    for (int kt = 0; kt < nTestCases; kt++) {
        estimate_trco(
            trco,
            depth[kt],
            impermeability[kt],
            &SW_Run.VegProdIn->veg,
            nSoilLayers[kt]
        );

        ForEachVegType(kv) {
            strco = 0.; // sum trco across soil profile

            ForEachSoilLayer(ks, nMaxSoilLayers) {
                strco += trco[kv][ks];

                // Check that trco within [0, 1]
                EXPECT_GE(trco[kv][ks], 0.)
                    << "test " << kt << "/veg " << kv << ": layer = " << ks;
                EXPECT_LE(trco[kv][ks], 1.)
                    << "test " << kt << "/veg " << kv << ": layer = " << ks;
            }

            // Check that trcos sum to 1 across soil profile unless no roots
            expectedSumTrco = (EQ(impermeability[kt][0], 1.)) ? 0. : 1.;
            EXPECT_DOUBLE_EQ(strco, expectedSumTrco)
                << "test " << kt << "/veg " << kv;
        }
    }
}

TEST_F(SiteFixtureTest, SiteSoilTranspirationParametersDeathTest) {

    // Check error for bad transpiration coefficient (should be [0-1])
    SW_Run.SiteIn->methodTrCo = 0; // use transp_coeff -- do not estimate trco

    SW_Run.RunIn.SoilRunIn.transp_coeff[SW_GRASS3][1] = 1.5;
    SW_SIT_init_run(
        SW_Run.VegProdIn,
        &SW_Run.VegProdSim,
        SW_Run.SiteIn,
        &SW_Run.RunIn.SiteRunIn,
        &SW_Run.SiteSim,
        &SW_Run.RunIn.SoilRunIn,
        SW_Run.RunIn.SiteRunIn.n_layers,
        &LogInfo
    );
    // expect error: don't exit test program via `sw_fail_on_error(ROOT_PROC,
    // &LogInfo)`

    // Detect failure by error message
    EXPECT_THAT(
        LogInfo.errorMsg,
        HasSubstr("'transpiration coefficient' has an invalid value")
    );
}

// Test that soil transpiration regions are derived well
TEST_F(SiteFixtureTest, SiteSoilTranspirationRegions) {
    /* Notes:
        - SW_Site.n_layers is base1
        - TranspRgnBounds is base1
    */

    LyrIndex i;
    LyrIndex nRegions;
    LyrIndex expectedNRegions;
    const LyrIndex expectedTranspRgnBounds[MAX_TRANSP_REGIONS] = {3, 5, 8, 999};
    double soildepth[MAX_LAYERS] = {0};
    double sd = 0;

    // Quickly calculate soil depth for current region as output information
    for (i = 0; i < SW_Run.RunIn.SiteRunIn.n_layers; i++) {
        sd += SW_Run.RunIn.SoilRunIn.width[i];
        soildepth[i] = sd;
    }


    for (i = 0; i < MAX_TRANSP_REGIONS; ++i) {
        EXPECT_EQ(expectedTranspRgnBounds[i], SW_Run.SiteSim.TranspRgnBounds[i])
            << "for default transpiration region = " << i + 1
            << " at a soil depth of "
            << soildepth[SW_Run.SiteSim.TranspRgnBounds[i]] << " cm";
    }


    // Check that "default" values do not change region bounds
    nRegions = 3;
    expectedNRegions = 3;
    double regionLowerBounds1[] = {20., 40., 100.};
    derive_TranspRgnBounds(
        &SW_Run.SiteIn->n_transp_rgn,
        SW_Run.SiteSim.TranspRgnBounds,
        nRegions,
        regionLowerBounds1,
        SW_Run.RunIn.SiteRunIn.n_layers,
        SW_Run.RunIn.SoilRunIn.width,
        &LogInfo
    );
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    for (i = 0; i < SW_Run.SiteIn->n_transp_rgn; ++i) {
        EXPECT_EQ(expectedTranspRgnBounds[i], SW_Run.SiteSim.TranspRgnBounds[i])
            << "for transpiration region = " << i + 1 << " at a soil depth of "
            << soildepth[SW_Run.SiteSim.TranspRgnBounds[i]] << " cm";
    }

    EXPECT_EQ(SW_Run.SiteIn->n_transp_rgn, expectedNRegions);


    // Check that setting one region for all soil layers works
    nRegions = 1;
    expectedNRegions = 1;
    const LyrIndex expectedTranspRgnBounds2[] = {SW_Run.RunIn.SiteRunIn.n_layers
    };
    double regionLowerBounds2[] = {100.};

    derive_TranspRgnBounds(
        &SW_Run.SiteIn->n_transp_rgn,
        SW_Run.SiteSim.TranspRgnBounds,
        nRegions,
        regionLowerBounds2,
        SW_Run.RunIn.SiteRunIn.n_layers,
        SW_Run.RunIn.SoilRunIn.width,
        &LogInfo
    );
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    for (i = 0; i < SW_Run.SiteIn->n_transp_rgn; ++i) {
        EXPECT_EQ(
            expectedTranspRgnBounds2[i], SW_Run.SiteSim.TranspRgnBounds[i]
        ) << "for a single transpiration region across all soil layers";
    }

    EXPECT_EQ(SW_Run.SiteIn->n_transp_rgn, expectedNRegions);


    // Check that setting one region for one soil layer works
    nRegions = 1;
    expectedNRegions = 1;
    const LyrIndex expectedTranspRgnBounds3[] = {1};
    double regionLowerBounds3[] = {SW_Run.RunIn.SoilRunIn.width[0]};

    derive_TranspRgnBounds(
        &SW_Run.SiteIn->n_transp_rgn,
        SW_Run.SiteSim.TranspRgnBounds,
        nRegions,
        regionLowerBounds3,
        SW_Run.RunIn.SiteRunIn.n_layers,
        SW_Run.RunIn.SoilRunIn.width,
        &LogInfo
    );
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    for (i = 0; i < SW_Run.SiteIn->n_transp_rgn; ++i) {
        EXPECT_EQ(
            expectedTranspRgnBounds3[i], SW_Run.SiteSim.TranspRgnBounds[i]
        ) << "for a single transpiration region for the shallowest soil layer";
    }

    EXPECT_EQ(SW_Run.SiteIn->n_transp_rgn, expectedNRegions);


    // Check that setting the maximal number of regions works
    nRegions = MAX_TRANSP_REGIONS;
    expectedNRegions = MAX_TRANSP_REGIONS;
    double *regionLowerBounds4 = new double[nRegions];
    // Example: one region each for the topmost soil layers
    sd = 0.;
    for (i = 0; i < nRegions; ++i) {
        sd += SW_Run.RunIn.SoilRunIn.width[i];
        regionLowerBounds4[i] = sd;
    }

    derive_TranspRgnBounds(
        &SW_Run.SiteIn->n_transp_rgn,
        SW_Run.SiteSim.TranspRgnBounds,
        nRegions,
        regionLowerBounds4,
        SW_Run.RunIn.SiteRunIn.n_layers,
        SW_Run.RunIn.SoilRunIn.width,
        &LogInfo
    );
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    for (i = 0; i < SW_Run.SiteIn->n_transp_rgn; ++i) {
        EXPECT_EQ(i + 1, SW_Run.SiteSim.TranspRgnBounds[i])
            << "for transpiration region for the " << i + 1 << "-th soil layer";
    }

    EXPECT_EQ(SW_Run.SiteIn->n_transp_rgn, expectedNRegions);


    // Check region assignment of deeper soil layers
    nRegions = 4;
    expectedNRegions = 3;
    const LyrIndex expectedTranspRgnBounds5[] = {3, 5, 8};
    double regionLowerBounds5[] = {25., 45., 150., 200.};

    derive_TranspRgnBounds(
        &SW_Run.SiteIn->n_transp_rgn,
        SW_Run.SiteSim.TranspRgnBounds,
        nRegions,
        regionLowerBounds5,
        SW_Run.RunIn.SiteRunIn.n_layers,
        SW_Run.RunIn.SoilRunIn.width,
        &LogInfo
    );
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    for (i = 0; i < SW_Run.SiteIn->n_transp_rgn; ++i) {
        EXPECT_EQ(
            expectedTranspRgnBounds5[i], SW_Run.SiteSim.TranspRgnBounds[i]
        ) << "for transpiration region = "
          << i + 1 << " at a soil depth of "
          << soildepth[SW_Run.SiteSim.TranspRgnBounds[i]] << " cm";
    }

    EXPECT_EQ(SW_Run.SiteIn->n_transp_rgn, expectedNRegions);

    delete[] regionLowerBounds4;
}

// Test bulk and matric soil density functionality
TEST(SiteTest, SiteSoilDensity) {
    LOG_INFO LogInfo;
    // Initialize logs and silence warn/error reporting
    sw_init_logs(NULL, &LogInfo);

    double const soildensity = 1.4;
    double const fcoarse = 0.1;


    // Check that matric density is zero if coarse fragments is 100%
    EXPECT_DOUBLE_EQ(
        calculate_soilMatricDensity(soildensity, 1., &LogInfo), 0.
    );
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error


    // Check that bulk and matric soil density are equal if no coarse fragments
    EXPECT_DOUBLE_EQ(
        calculate_soilBulkDensity(soildensity, 0.),
        calculate_soilMatricDensity(soildensity, 0., &LogInfo)
    );
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error


    // Check that bulk and matric density calculations are inverse to each other
    EXPECT_DOUBLE_EQ(
        calculate_soilBulkDensity(
            calculate_soilMatricDensity(soildensity, fcoarse, &LogInfo), fcoarse
        ),
        soildensity
    );
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    EXPECT_DOUBLE_EQ(
        calculate_soilMatricDensity(
            calculate_soilBulkDensity(soildensity, fcoarse), fcoarse, &LogInfo
        ),
        soildensity
    );
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error


    // Check that bulk density is larger than matric density if coarse fragments
    EXPECT_GT(calculate_soilBulkDensity(soildensity, fcoarse), soildensity);
}

TEST_F(SiteFixtureTest, SiteSoilDensityTypes) {
    double const fcoarse = 0.1;

    // Inputs represent matric density
    SW_Run.SiteIn->type_soilDensityInput = SW_MATRIC;
    SW_Run.RunIn.SoilRunIn.fractionVolBulk_gravel[0] = fcoarse;
    SW_SIT_init_run(
        SW_Run.VegProdIn,
        &SW_Run.VegProdSim,
        SW_Run.SiteIn,
        &SW_Run.RunIn.SiteRunIn,
        &SW_Run.SiteSim,
        &SW_Run.RunIn.SoilRunIn,
        SW_Run.RunIn.SiteRunIn.n_layers,
        &LogInfo
    );
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    EXPECT_GT(
        SW_Run.SiteSim.soilBulk_density[0], SW_Run.SiteSim.soilMatric_density[0]
    );


    // Inputs represent bulk density
    SW_Run.SiteIn->type_soilDensityInput = SW_BULK;
    SW_Run.RunIn.SoilRunIn.fractionVolBulk_gravel[0] = fcoarse;
    SW_SIT_init_run(
        SW_Run.VegProdIn,
        &SW_Run.VegProdSim,
        SW_Run.SiteIn,
        &SW_Run.RunIn.SiteRunIn,
        &SW_Run.SiteSim,
        &SW_Run.RunIn.SoilRunIn,
        SW_Run.RunIn.SiteRunIn.n_layers,
        &LogInfo
    );
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    EXPECT_GT(
        SW_Run.SiteSim.soilBulk_density[0], SW_Run.SiteSim.soilMatric_density[0]
    );
}

// Test that bulk and matric soil density fail
TEST(SiteTest, SiteSoilDensityTooLowDeathTest) {
    LOG_INFO LogInfo;
    // Initialize logs and silence warn/error reporting
    sw_init_logs(NULL, &LogInfo);

    // Create an error if bulk density too low for coarse fragments
    calculate_soilMatricDensity(1.65, 0.7, &LogInfo);
    // expect error: don't exit test program via `sw_fail_on_error(ROOT_PROC,
    // &LogInfo)`

    // Detect failure by error message
    EXPECT_THAT(LogInfo.errorMsg, HasSubstr("is lower than expected"));
}

TEST_F(SiteFixtureTest, SiteSoilDensityMissingDeathTest) {
    // Create an error if type_soilDensityInput not implemented

    SW_Run.SiteIn->type_soilDensityInput = SW_MISSING;

    SW_SIT_init_run(
        SW_Run.VegProdIn,
        &SW_Run.VegProdSim,
        SW_Run.SiteIn,
        &SW_Run.RunIn.SiteRunIn,
        &SW_Run.SiteSim,
        &SW_Run.RunIn.SoilRunIn,
        SW_Run.RunIn.SiteRunIn.n_layers,
        &LogInfo
    );

    // Detect failure by error message
    EXPECT_THAT(
        LogInfo.errorMsg, HasSubstr("Soil density type not recognized")
    );
}

namespace {
// Create three soil layers with set_soillayers() and a given soil density type
// (and two transpiration regions if `regionLowerBounds` is NULL)
void setThreeSoilLayers(
    SW_RUN *sw,
    unsigned int type_soilDensityInput,
    LOG_INFO *LogInfo,
    LyrIndex nRegions = 2,
    const double *regionLowerBounds = nullptr
) {
    const double dmax[] = {10., 20., 50.};
    const double soilDensity[] = {1.4, 1.4, 1.4};
    const double f_gravel[] = {0.2, 0.2, 0.2};
    const double evco[] = {0.6, 0.3, 0.1};
    const double trco[] = {0.3, 0.3, 0.4};
    const double psand[] = {0.5, 0.5, 0.5};
    const double pclay[] = {0.2, 0.2, 0.2};
    const double zeros[] = {0., 0., 0.};
    const double defaultRegionLowerBounds[] = {20., 50.};

    if (regionLowerBounds == nullptr) {
        regionLowerBounds = defaultRegionLowerBounds;
    }

    set_soillayers(
        sw->VegProdIn,
        &sw->VegProdSim,
        sw->SiteIn,
        &sw->RunIn.SiteRunIn,
        &sw->SiteSim,
        &sw->RunIn.SoilRunIn,
        3,
        dmax,
        soilDensity,
        type_soilDensityInput,
        f_gravel,
        evco,
        trco,
        trco,
        trco,
        trco,
        trco,
        trco,
        psand,
        pclay,
        zeros,
        zeros,
        zeros,
        nRegions,
        regionLowerBounds,
        &sw->RunIn.SiteRunIn.n_layers,
        LogInfo
    );
}
} // namespace

// Test that set_soillayers() uses the soil density type it is given
TEST_F(SiteFixtureTest, SiteSetSoilLayersDensityType) {
    // Inputs represent matric density
    setThreeSoilLayers(&SW_Run, SW_MATRIC, &LogInfo);
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    EXPECT_EQ(SW_Run.SiteIn->type_soilDensityInput, SW_MATRIC);
    EXPECT_DOUBLE_EQ(SW_Run.SiteSim.soilMatric_density[0], 1.4);
    EXPECT_GT(
        SW_Run.SiteSim.soilBulk_density[0], SW_Run.SiteSim.soilMatric_density[0]
    );


    // Inputs represent bulk density
    setThreeSoilLayers(&SW_Run, SW_BULK, &LogInfo);
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    EXPECT_EQ(SW_Run.SiteIn->type_soilDensityInput, SW_BULK);
    EXPECT_DOUBLE_EQ(SW_Run.SiteSim.soilBulk_density[0], 1.4);
    EXPECT_GT(
        SW_Run.SiteSim.soilBulk_density[0], SW_Run.SiteSim.soilMatric_density[0]
    );
}

// Test that set_soillayers() rejects an unknown soil density type
TEST_F(SiteFixtureTest, SiteSetSoilLayersDensityTypeDeathTest) {
    SW_Run.SiteIn->type_soilDensityInput = SW_MATRIC;

    setThreeSoilLayers(
        &SW_Run, static_cast<unsigned int>(SW_MISSING), &LogInfo
    );

    // Detect failure by error message
    EXPECT_THAT(
        LogInfo.errorMsg,
        HasSubstr("Soil density type in `set_soillayers()` not recognized")
    );

    // Shared input is not modified
    EXPECT_EQ(SW_Run.SiteIn->type_soilDensityInput, SW_MATRIC);
}

// Test that set_soillayers() rejects too many transpiration regions
TEST_F(SiteFixtureTest, SiteSetSoilLayersTranspRegionsDeathTest) {
    const double regionLowerBounds[MAX_TRANSP_REGIONS + 1] = {0.};
    const LyrIndex n_transp_rgn = SW_Run.SiteIn->n_transp_rgn;

    setThreeSoilLayers(
        &SW_Run, SW_MATRIC, &LogInfo, MAX_TRANSP_REGIONS + 1, regionLowerBounds
    );

    // Detect failure by error message
    EXPECT_THAT(
        LogInfo.errorMsg,
        HasSubstr("Number of transpiration regions in `set_soillayers()`")
    );

    // Shared input is not modified
    EXPECT_EQ(SW_Run.SiteIn->n_transp_rgn, n_transp_rgn);
}

// Test that invalid soil temperature profiles are rejected
TEST_F(SiteFixtureTest, SiteSoilTemperatureProfileDeathTest) {
    // {stMaxDepth, stDeltaX}
    const double values[][2] = {
        {0., 0.},
        {0., 15.},
        {0., 1e-15},
        {990., 0.},
        {-990., 15.},
        {990., -15.},
        {10., 15.},
        {NAN, 15.},
        {990., NAN},
        {INFINITY, 15.},
        {990., INFINITY}
    };

    for (const auto &v : values) {
        LOG_INFO local_LogInfo;
        sw_init_logs(NULL, &local_LogInfo);

        SW_Run.SiteIn->stMaxDepth = v[0];
        SW_Run.SiteIn->stDeltaX = v[1];

        checkSiteParameters(SW_Run.SiteIn, &local_LogInfo);

        EXPECT_TRUE(local_LogInfo.stopRun)
            << "stMaxDepth = " << v[0] << "; stDeltaX = " << v[1];
        EXPECT_THAT(
            local_LogInfo.errorMsg,
            HasSubstr("Invalid soil temperature parameters")
        );
    }
}

// Test that checkSiteParameters() resets soil temperature profiles with
// too many layers or partial layers to default values (with a warning)
TEST_F(SiteFixtureTest, SiteSoilTemperatureProfileReset) {
    struct StProfile {
        double stMaxDepth;
        double stDeltaX;
        double stMaxDepthUsed; // expected depth, e.g., reset to default
        double stDeltaXUsed;   // expected width, e.g., reset to default
        Bool expectWarning;
    };

    const StProfile cases[] = {
        // valid profiles
        {990., 15., 990., 15., swFALSE},
        {1485., 15., 1485., 15., swFALSE}, // largest accepted number of layers
        {15., 15., 15., 15., swFALSE},
        // reset to default values: too many layers
        {1500., 15., 990., 15., swTRUE},
        {990., 1., 990., 15., swTRUE},
        // reset to default values: not divisible
        {1000., 15., 990., 15., swTRUE},
        {20., 15., 990., 15., swTRUE}
    };

    for (const auto &c : cases) {
        LOG_INFO local_LogInfo;
        sw_init_logs(NULL, &local_LogInfo);

        SW_Run.SiteIn->stMaxDepth = c.stMaxDepth;
        SW_Run.SiteIn->stDeltaX = c.stDeltaX;

        checkSiteParameters(SW_Run.SiteIn, &local_LogInfo);
        // exit test program if unexpected error
        sw_fail_on_error(ROOT_PROC, &local_LogInfo);

        EXPECT_EQ(local_LogInfo.numWarnings > 0, c.expectWarning != swFALSE)
            << "stMaxDepth = " << c.stMaxDepth << "; stDeltaX = " << c.stDeltaX;
        EXPECT_DOUBLE_EQ(SW_Run.SiteIn->stMaxDepth, c.stMaxDepthUsed)
            << "stMaxDepth = " << c.stMaxDepth << "; stDeltaX = " << c.stDeltaX;
        EXPECT_DOUBLE_EQ(SW_Run.SiteIn->stDeltaX, c.stDeltaXUsed)
            << "stMaxDepth = " << c.stMaxDepth << "; stDeltaX = " << c.stDeltaX;
    }
}

// Test number of soil temperature layers, including values that
// `checkSiteParameters()` rejects or resets: no unsigned wrap, and
// SW_SIT_init_run() does not modify the (shared) soil temperature inputs
TEST_F(SiteFixtureTest, SiteSoilTemperatureNumberOfLayers) {
    struct StProfile {
        double stMaxDepth;
        double stDeltaX;
        unsigned int stNRGR; // expected number
    };

    const StProfile cases[] = {
        // valid profiles
        {990., 15., 65u},
        {1485., 15., 98u}, // largest accepted number of layers
        // too many layers (rejected by soil_temperature_setup())
        {1500., 15., MAX_ST_RGR},
        {990., 1e-15, MAX_ST_RGR},
        {990., 0., MAX_ST_RGR},
        // not divisible: truncated
        {1000., 15., 65u},
        // less than one layer or NaN
        {10., 15., 0u},
        {0., 0., 0u},
        {NAN, 15., 0u},
        {0., 15., 0u},
        {1e-15, 3e-15, 0u},
        {-990., 15., 0u}
    };

    for (const auto &c : cases) {
        LOG_INFO local_LogInfo;
        sw_init_logs(NULL, &local_LogInfo);

        SW_Run.SiteIn->stMaxDepth = c.stMaxDepth;
        SW_Run.SiteIn->stDeltaX = c.stDeltaX;

        SW_SIT_init_run(
            SW_Run.VegProdIn,
            &SW_Run.VegProdSim,
            SW_Run.SiteIn,
            &SW_Run.RunIn.SiteRunIn,
            &SW_Run.SiteSim,
            &SW_Run.RunIn.SoilRunIn,
            SW_Run.RunIn.SiteRunIn.n_layers,
            &local_LogInfo
        );
        // exit test program if unexpected error
        sw_fail_on_error(ROOT_PROC, &local_LogInfo);

        EXPECT_EQ(SW_Run.SiteSim.stNRGR, c.stNRGR)
            << "stMaxDepth = " << c.stMaxDepth << "; stDeltaX = " << c.stDeltaX;

        // Inputs are not modified
        if (isnan(c.stMaxDepth)) {
            EXPECT_TRUE(isnan(SW_Run.SiteIn->stMaxDepth));
        } else {
            EXPECT_DOUBLE_EQ(SW_Run.SiteIn->stMaxDepth, c.stMaxDepth);
        }
        EXPECT_DOUBLE_EQ(SW_Run.SiteIn->stDeltaX, c.stDeltaX);
    }
}

// Test that a one-layer soil requires a soil temperature profile that is
// deeper than the soil layer if soil temperature is simulated
TEST_F(SiteFixtureTest, SiteSoilTemperatureProfileOneLayerDeathTest) {
    struct OneLayerCase {
        LyrIndex nLayers;
        double soilDepth; // depth of soil profile [cm]
        double stMaxDepth;
        Bool useSoilTemp;
        Bool expectError;
    };

    const OneLayerCase cases[] = {
        // one layer as deep as the soil temperature profile
        {1, 60., 60., swTRUE, swTRUE},
        {1, 60., 60., swFALSE, swFALSE}, // soil temperature is turned off
        // soil temperature profile is deeper
        {1, 60., 75., swTRUE, swFALSE},
        // soil temperature profile is reset to its default depth of 990 cm
        {1, 100., 100., swTRUE, swFALSE},
        {1, 990., 1000., swTRUE, swTRUE},
        // several layers
        {2, 60., 60., swTRUE, swFALSE}
    };

    for (const auto &c : cases) {
        LyrIndex s;
        LOG_INFO local_LogInfo;
        sw_init_logs(NULL, &local_LogInfo);

        SW_Run.SiteIn->use_soil_temp = c.useSoilTemp;
        SW_Run.SiteIn->stMaxDepth = c.stMaxDepth;
        SW_Run.SiteIn->stDeltaX = 15.;

        // Resets inconsistent profiles to default values
        checkSiteParameters(SW_Run.SiteIn, &local_LogInfo);
        // exit test program if unexpected error
        sw_fail_on_error(ROOT_PROC, &local_LogInfo);

        SW_Run.RunIn.SiteRunIn.n_layers = c.nLayers;
        ForEachSoilLayer(s, c.nLayers) {
            // `SW_SIT_init_run()` calculates depths from widths
            SW_Run.RunIn.SoilRunIn.width[s] = c.soilDepth / c.nLayers;
            SW_Run.RunIn.SoilRunIn.depths[s] =
                (s + 1) * c.soilDepth / c.nLayers;
        }

        SW_SIT_init_run(
            SW_Run.VegProdIn,
            &SW_Run.VegProdSim,
            SW_Run.SiteIn,
            &SW_Run.RunIn.SiteRunIn,
            &SW_Run.SiteSim,
            &SW_Run.RunIn.SoilRunIn,
            c.nLayers,
            &local_LogInfo
        );

        EXPECT_EQ(local_LogInfo.stopRun, c.expectError)
            << "n_layers = " << c.nLayers << "; soil depth = " << c.soilDepth
            << "; stMaxDepth = " << c.stMaxDepth
            << "; use_soil_temp = " << c.useSoilTemp << "; "
            << local_LogInfo.errorMsg;

        if (c.expectError != swFALSE) {
            EXPECT_THAT(
                local_LogInfo.errorMsg,
                HasSubstr("must be deeper than a one-layer soil profile")
            );
        }
    }
}

// Test fraction of a soil layer within a depth range
TEST(SiteTest, SoilLayerWeightRange) {
    // Layer fully within range
    EXPECT_DOUBLE_EQ(test_soilLayerWeightRange(0., 100., 20., 40.), 1.);
    EXPECT_DOUBLE_EQ(test_soilLayerWeightRange(0., 20., 0., 20.), 1.);

    // Layer outside range, including layers that only touch the range
    EXPECT_DOUBLE_EQ(test_soilLayerWeightRange(40., 60., 20., 40.), 0.);
    EXPECT_DOUBLE_EQ(test_soilLayerWeightRange(20., 60., 0., 20.), 0.);
    EXPECT_DOUBLE_EQ(test_soilLayerWeightRange(0., 20., 60., 80.), 0.);

    // Layer partially within range
    EXPECT_DOUBLE_EQ(test_soilLayerWeightRange(0., 2.5, 0., 5.), 0.5);
    EXPECT_DOUBLE_EQ(test_soilLayerWeightRange(0., 17.5, 10., 20.), 0.75);
    EXPECT_DOUBLE_EQ(test_soilLayerWeightRange(20., 60., 10., 30.), 0.5);
    EXPECT_DOUBLE_EQ(test_soilLayerWeightRange(60., 100., 50., 150.), 0.4);

    // Range within layer
    EXPECT_DOUBLE_EQ(test_soilLayerWeightRange(20., 60., 0., 100.), 0.4);

    // Range or layer with zero or negative thickness
    EXPECT_DOUBLE_EQ(test_soilLayerWeightRange(60., 60., 40., 80.), 0.);
    EXPECT_DOUBLE_EQ(test_soilLayerWeightRange(60., 50., 40., 80.), 0.);
    EXPECT_DOUBLE_EQ(test_soilLayerWeightRange(0., 100., 20., 20.), 0.);
    EXPECT_DOUBLE_EQ(test_soilLayerWeightRange(0., 100., 40., 20.), 0.);
}

// Test soil layer weights of depth ranges for soil profiles of varying depth
TEST_F(SiteFixtureTest, SiteSoilLayerWeights) {
    LyrIndex s;
    LyrIndex const n_layers = SW_Run.RunIn.SiteRunIn.n_layers;
    double width0[MAX_LAYERS];
    double soilDepth;
    double sumW;
    double sum000to100;
    double sum000to020;
    double sum020to060;
    double sum060toMAX;

    // Scale factors of layer widths: example soil profile is 100 cm deep;
    // profiles 15 cm, 40 cm, 100 cm, and 200 cm deep
    double const scales[] = {0.15, 0.4, 1., 2.};

    ForEachSoilLayer(s, n_layers) {
        width0[s] = SW_Run.RunIn.SoilRunIn.width[s];
    }

    for (double const scale : scales) {
        ForEachSoilLayer(s, n_layers) {
            SW_Run.RunIn.SoilRunIn.width[s] = scale * width0[s];
        }

        SW_SIT_init_run(
            SW_Run.VegProdIn,
            &SW_Run.VegProdSim,
            SW_Run.SiteIn,
            &SW_Run.RunIn.SiteRunIn,
            &SW_Run.SiteSim,
            &SW_Run.RunIn.SoilRunIn,
            n_layers,
            &LogInfo
        );
        sw_fail_on_error(
            ROOT_PROC, &LogInfo
        ); // exit test program if unexpected error

        soilDepth = SW_Run.RunIn.SoilRunIn.depths[n_layers - 1];

        sum000to100 = 0.;
        sum000to020 = 0.;
        sum020to060 = 0.;
        sum060toMAX = 0.;

        ForEachSoilLayer(s, n_layers) {
            // Weights of non-overlapping ranges that cover the soil profile
            // sum to 1 for each layer
            sumW = SW_Run.SiteSim.slWeight000to020[s] +
                   SW_Run.SiteSim.slWeight020to060[s] +
                   SW_Run.SiteSim.slWeight060toMAX[s];
            EXPECT_NEAR(sumW, 1., tol9) << "scale = " << scale << "; s = " << s;

            sum000to100 +=
                SW_Run.SiteSim.slWeight100[s] * SW_Run.RunIn.SoilRunIn.width[s];
            sum000to020 += SW_Run.SiteSim.slWeight000to020[s] *
                           SW_Run.RunIn.SoilRunIn.width[s];
            sum020to060 += SW_Run.SiteSim.slWeight020to060[s] *
                           SW_Run.RunIn.SoilRunIn.width[s];
            sum060toMAX += SW_Run.SiteSim.slWeight060toMAX[s] *
                           SW_Run.RunIn.SoilRunIn.width[s];
        }

        // Weighted layer widths sum to the thickness of the depth range
        // that is within the soil profile (0 if the soil is too shallow)
        EXPECT_NEAR(sum000to100, fmin(100., soilDepth), tol9);
        EXPECT_NEAR(sum000to020, fmin(20., soilDepth), tol9);
        EXPECT_NEAR(sum020to060, fmax(0., fmin(60., soilDepth) - 20.), tol9);
        EXPECT_NEAR(sum060toMAX, fmax(0., soilDepth - 60.), tol9);

        // Depth ranges are defined if the soil extends below their top
        EXPECT_EQ(SW_Run.SiteSim.hasLyrs020to060, (Bool) GT(soilDepth, 20.))
            << "scale = " << scale;
        EXPECT_EQ(SW_Run.SiteSim.hasLyrs060toMAX, (Bool) GT(soilDepth, 60.))
            << "scale = " << scale;
    }
}
} // namespace
