#include "include/generic.h"             // for isnull
#include "include/SW_Carbon.h"           // for SW_CBN_construct, SW_CBN_read
#include "include/SW_datastructs.h"      // for SW_CARBON_INPUTS
#include "include/SW_Defines.h"          // for TimeInt, ForEachVegType
#include "include/SW_Files.h"            // for eCarbon
#include "include/SW_Main_lib.h"         // for sw_fail_on_error, sw_init_logs
#include "include/SW_VegProd.h"          // for BIO_INDEX, WUE_INDEX
#include "tests/gtests/sw_testhelpers.h" // for CarbonFixtureTest
#include "gmock/gmock.h"                 // for HasSubstr
#include "gtest/gtest.h"                 // for Message, Test, CmpHelperGT
#include <stdio.h>                       // for snprintf, fopen, fputs, remove
#include <stdlib.h>                      // for free
#include <string>                        // for string

using ::testing::HasSubstr;
using ::testing::Not;

namespace {
// Read CO2 data of the requested scenario(s) from a carbon file
// for the years 2000-2003 (allocates and frees ppm)
void readCO2Scenarios(
    const char *requested,
    char *fileName,
    TimeInt endYr,
    TimeInt vegYear,
    double ppm[],
    double *ppmVegRef,
    LOG_INFO *LogInfo
) {
    const TimeInt startYr = 2000;
    char *txtInFiles[SW_NFILES] = {nullptr};
    SW_CARBON_INPUTS SW_CarbonIn;

    txtInFiles[eCarbon] = fileName;

    SW_CBN_construct(&SW_CarbonIn);
    (void) snprintf(
        SW_CarbonIn.scenario, sizeof SW_CarbonIn.scenario, "%s", requested
    );

    sw_init_logs(NULL, LogInfo);
    SW_CBN_alloc_ppm(endYr - startYr + 1, &SW_CarbonIn.ppm, LogInfo);
    ASSERT_FALSE(LogInfo->stopRun);

    SW_CBN_read(&SW_CarbonIn, startYr, endYr, txtInFiles, vegYear, LogInfo);

    for (TimeInt yr = 0; yr < endYr - startYr + 1; yr++) {
        ppm[yr] = SW_CarbonIn.ppm[yr];
    }
    *ppmVegRef = SW_CarbonIn.ppmVegRef;

    SW_CBN_deconstruct(&SW_CarbonIn);
}

// Test matching of requested CO2 scenario names with blocks of carbon.in:
// entire names, case-insensitive, separated by '|' with optional white space
TEST(CarbonTest, CarbonInScenarioNames) {
    const std::string fileName =
        testing::TempDir() + "sw2_test_CarbonInScenarioNames.in";
    const char *content = "0 Hist\n"
                          "2000 300\n"
                          "2001 301\n"
                          "0 RCP8\n"
                          "2002 400\n"
                          "2003 401\n"
                          "0 RCP85\n"
                          "2002 500\n"
                          "2003 501\n"
                          "0 Other\n"
                          "2004 600\n";
    char fname[512];
    double ppm[5] = {0.};
    double ppmVegRef = 0.;
    LOG_INFO LogInfo;

    (void) snprintf(fname, sizeof fname, "%s", fileName.c_str());

    FILE *f = fopen(fname, "w");
    ASSERT_NE(f, nullptr);
    EXPECT_GE(fputs(content, f), 0);
    EXPECT_EQ(fclose(f), 0);

    // Different case and white space around '|'; block "RCP8" (a substring
    // of the requested "RCP85") is not used (it was before: duplicate years)
    const char *requestOk[] = {
        "Hist|RCP85", "hist|rcp85", " HIST |  Rcp85 ", "RCP85|Hist|"
    };
    for (const char *req : requestOk) {
        readCO2Scenarios(req, fname, 2003, 2000, ppm, &ppmVegRef, &LogInfo);
        EXPECT_FALSE(LogInfo.stopRun) << req << ": " << LogInfo.errorMsg;
        EXPECT_DOUBLE_EQ(ppm[0], 300.) << req;
        EXPECT_DOUBLE_EQ(ppm[1], 301.) << req;
        EXPECT_DOUBLE_EQ(ppm[2], 500.) << req;
        EXPECT_DOUBLE_EQ(ppm[3], 501.) << req;
        EXPECT_DOUBLE_EQ(ppmVegRef, 300.) << req;
    }

    // Requested name not in file, but all years covered: no error
    readCO2Scenarios(
        "Hist|RCP85|Histt", fname, 2003, 2000, ppm, &ppmVegRef, &LogInfo
    );
    EXPECT_FALSE(LogInfo.stopRun) << LogInfo.errorMsg;
    EXPECT_DOUBLE_EQ(ppm[3], 501.);

    // Requested name is a substring of a block name ("RCP" of "RCP8"):
    // not found, year 2002 is not covered, error names "RCP"
    readCO2Scenarios("Hist|RCP", fname, 2003, 2000, ppm, &ppmVegRef, &LogInfo);
    EXPECT_TRUE(LogInfo.stopRun);
    EXPECT_THAT(LogInfo.errorMsg, HasSubstr("No CO2 data for year 2002"));
    EXPECT_THAT(LogInfo.errorMsg, HasSubstr("name(s) 'RCP' not found"));

    // Block name is a substring of a requested name ("RCP8" of "RCP8x"):
    // block is not used (it was before, silently)
    readCO2Scenarios(
        "Hist|RCP8x", fname, 2003, 2000, ppm, &ppmVegRef, &LogInfo
    );
    EXPECT_TRUE(LogInfo.stopRun);
    EXPECT_THAT(LogInfo.errorMsg, HasSubstr("name(s) 'RCP8x' not found"));

    // Two missing names
    readCO2Scenarios(
        "Hist|rcp_85|RCP-85", fname, 2003, 2000, ppm, &ppmVegRef, &LogInfo
    );
    EXPECT_TRUE(LogInfo.stopRun);
    EXPECT_THAT(LogInfo.errorMsg, HasSubstr("'rcp_85|RCP-85' not found"));

    // All names found, but a simulated year is missing
    readCO2Scenarios(
        "Hist|RCP85", fname, 2004, 2000, ppm, &ppmVegRef, &LogInfo
    );
    EXPECT_TRUE(LogInfo.stopRun);
    EXPECT_THAT(LogInfo.errorMsg, HasSubstr("No CO2 data for year 2004"));
    EXPECT_THAT(LogInfo.errorMsg, HasSubstr("all requested names were found"));

    // All names found, but the vegetation reference year is missing
    readCO2Scenarios(
        "Hist|RCP85", fname, 2003, 2004, ppm, &ppmVegRef, &LogInfo
    );
    EXPECT_TRUE(LogInfo.stopRun);
    EXPECT_THAT(LogInfo.errorMsg, HasSubstr("vegetation reference year 2004"));
    EXPECT_THAT(LogInfo.errorMsg, HasSubstr("all requested names were found"));

    // No requested name found
    readCO2Scenarios("Histo", fname, 2003, 2000, ppm, &ppmVegRef, &LogInfo);
    EXPECT_TRUE(LogInfo.stopRun);
    EXPECT_THAT(LogInfo.errorMsg, HasSubstr("No CO2 data found for years"));
    EXPECT_THAT(LogInfo.errorMsg, HasSubstr("name(s) 'Histo' not found"));
    EXPECT_THAT(
        LogInfo.errorMsg, Not(HasSubstr("all requested names were found"))
    );

    // No name requested
    readCO2Scenarios(" | ", fname, 2003, 2000, ppm, &ppmVegRef, &LogInfo);
    EXPECT_TRUE(LogInfo.stopRun);
    EXPECT_THAT(LogInfo.errorMsg, HasSubstr("No CO2 scenario name requested"));

    EXPECT_EQ(remove(fname), 0);
}

// Test the SW_Carbon constructor 'SW_CBN_construct'
TEST(CarbonTest, CarbonConstructor) {
    int x;
    SW_CARBON_INPUTS SW_CarbonIn;

    SW_CBN_construct(&SW_CarbonIn); // does not allocate memory

    // Test type (and existence)
    EXPECT_EQ(typeid(x), typeid(SW_CarbonIn.use_wue_mult));
    EXPECT_EQ(typeid(x), typeid(SW_CarbonIn.use_bio_mult));
}

// Test reading yearly CO2 data from disk file
TEST_F(CarbonFixtureTest, CarbonInReadInputFile) {
    TimeInt year;
    TimeInt const n_years = SW_Run.ModelIn->endyr - SW_Run.ModelIn->startyr + 1;

    SW_CBN_deconstruct(SW_Run.CarbonIn);

    // Test if CO2-effects are turned off -> no CO2 concentration data are read
    // from file
    SW_CBN_construct(SW_Run.CarbonIn);
    SW_Run.CarbonIn->use_wue_mult = 0;
    SW_Run.CarbonIn->use_bio_mult = 0;

    SW_CBN_setup(
        SW_Run.CarbonIn,
        SW_Run.ModelIn->startyr,
        SW_Run.ModelIn->endyr,
        SW_Domain.SW_PathInputs.txtInFiles,
        SW_Run.VegProdIn->vegYear,
        &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    EXPECT_TRUE(isnull(SW_Run.CarbonIn->ppm));

    SW_CBN_deconstruct(SW_Run.CarbonIn);

    // Test if CO2-effects are turned on -> CO2 concentration data are read from
    // file

    // Set vegYear outside simulation period
    SW_Run.VegProdIn->vegYear = SW_Run.ModelIn->endyr + 5;

    SW_CBN_construct(SW_Run.CarbonIn);
    (void) snprintf(
        SW_Run.CarbonIn->scenario,
        sizeof SW_Run.CarbonIn->scenario,
        "%s",
        "CMIP5_historical|CMIP5_RCP85"
    );

    SW_Run.CarbonIn->use_wue_mult = 1;
    SW_Run.CarbonIn->use_bio_mult = 1;
    SW_Run.CarbonIn->ppmVegRef = -1;

    SW_CBN_setup(
        SW_Run.CarbonIn,
        SW_Run.ModelIn->startyr,
        SW_Run.ModelIn->endyr,
        SW_Domain.SW_PathInputs.txtInFiles,
        SW_Run.VegProdIn->vegYear,
        &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    EXPECT_GT(SW_Run.CarbonIn->ppmVegRef, 0.);

    for (year = 0; year < n_years; year++) {
        EXPECT_GT(SW_Run.CarbonIn->ppm[year], 0.);
        EXPECT_GT(SW_Run.CarbonIn->ppmVegRef, SW_Run.CarbonIn->ppm[year]);
    }
}

// Test the calculation of CO2-effect multipliers
TEST_F(CarbonFixtureTest, CarbonInCO2multipliers) {
    TimeInt yrIdx;
    TimeInt const n_years = SW_Run.ModelIn->endyr - SW_Run.ModelIn->startyr + 1;
    int k;

    SW_CBN_deconstruct(SW_Run.CarbonIn);

    SW_CBN_construct(SW_Run.CarbonIn);
    SW_VPD_init_run_mem(
        SW_Run.VegProdIn->veg_method,
        SW_Run.SiteIn->methodMaxDepthSoilTemperature,
        n_years,
        SW_Run.ModelIn->SW_SpinUp.duration,
        &SW_Run.VegProdSim,
        &LogInfo
    );
    SW_VPD_init_run_calc(&SW_Run, &LogInfo);
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    (void) snprintf(
        SW_Run.CarbonIn->scenario,
        sizeof SW_Run.CarbonIn->scenario,
        "%s",
        "CMIP5_historical|CMIP5_RCP85"
    );
    SW_Run.CarbonIn->use_wue_mult = 1;
    SW_Run.CarbonIn->use_bio_mult = 1;

    SW_CBN_setup(
        SW_Run.CarbonIn,
        SW_Run.ModelIn->startyr,
        SW_Run.ModelIn->endyr,
        SW_Domain.SW_PathInputs.txtInFiles,
        SW_Run.VegProdIn->vegYear,
        &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    SW_CBN_init_run(
        &SW_Run.VegProdIn->veg,
        &SW_Run.VegProdSim.veg,
        SW_Run.CarbonIn,
        SW_Run.ModelIn->startyr,
        SW_Run.ModelIn->endyr,
        &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    for (yrIdx = 0; yrIdx < n_years; yrIdx++) {
        ForEachVegType(k) {
            EXPECT_GT(
                SW_Run.VegProdSim.veg.co2_multipliers[k][BIO_INDEX][yrIdx], 0.
            );
            EXPECT_GT(
                SW_Run.VegProdSim.veg.co2_multipliers[k][WUE_INDEX][yrIdx], 0.
            );
        }
    }

    SW_VPD_deconstruct(&SW_Run.VegProdSim);
    SW_CBN_deconstruct(SW_Run.CarbonIn);
}
} // namespace
