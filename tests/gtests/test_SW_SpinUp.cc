#include "include/generic.h"    // for swTRUE
#include "include/rands.h"      // for RandUniIntRange
#include "include/SW_Control.h" // for SW_CTL_prepare_simulation, SW_CTL_run_spinup
#include "include/SW_datastructs.h" // for SW_RUN
#include "include/SW_Defines.h"     // for TimeInt
#include "include/SW_Domain.h"      // for SW_DOM_check_time
#include "include/SW_Main_lib.h"    // for sw_fail_on_error
#include "include/SW_Times.h"       // for Today, Time_get_lastdoy_y
#include "include/SW_VegProd.h"     // for SW_VPD_init_run, SW_VPD_deconstruct
#include "include/SW_Weather.h"     // for wgLOCF, SW_WTH_allocateAllWeather
#include "include/Times.h"          // for Time_get_lastdoy_y
#include "tests/gtests/sw_testhelpers.h" // for SpinUpFixtureTest
#include "gmock/gmock.h"                 // for HasSubstr
#include "gtest/gtest.h"                 // for Test, Message, TestPartResul...
#include <string.h>                      // for memcpy, strstr

using ::testing::HasSubstr;

#if defined(SW2_SpinupEvaluation)
#include "include/filefuncs.h"    // for OpenFile, CloseFile
#include "include/SW_Site.h"      // for SW_SIT_init_run
#include "include/SW_SoilWater.h" // for SW_SWC_init_run
#include <stdio.h>                // for fprintf, fflush, snprintf
#endif


namespace {
// Test SpinUp with mode = 1 and scope > duration
TEST_F(SpinUpFixtureTest, Mode1WithScopeGreaterThanDuration) {
    int i;
    int const n = 4; // n = number of soil layers to test
    double *prevTemp = new double[n];
    double *prevMoist = new double[n];
    double *tempVals = NULL;

    const TimeInt startyr = SW_Run.ModelIn->startyr;
    const TimeInt endyr = SW_Run.ModelIn->endyr;

    const TimeInt n_years = endyr - startyr + 1;

    SW_VPD_init_run_mem(
        SW_Run.VegProdIn->veg_method,
        SW_Run.SiteIn->methodMaxDepthSoilTemperature,
        n_years,
        SW_Run.ModelIn->SW_SpinUp.duration,
        &SW_Run.VegProdSim,
        &LogInfo
    );

    SW_Run.ModelIn->SW_SpinUp.mode = 1;
    SW_Run.ModelIn->SW_SpinUp.scope = 27;
    SW_Run.ModelIn->SW_SpinUp.duration = 3;

    // Turn on soil temperature simulations
    SW_Run.SiteIn->use_soil_temp = swTRUE;
    // Get initial soil temp and soil moisture levels
    for (i = 0; i < n; i++) {
        prevTemp[i] = SW_Run.RunIn.SoilRunIn.avgLyrTempInit[i];
        prevMoist[i] = SW_Run.SoilWatSim.swcBulk[Today][i];
    }
    // Turn on spinup flag
    SW_Run.ModelIn->SW_SpinUp.spinup = swTRUE;

    SW_CTL_prepare_simulation(
        &SW_Domain, NULL, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    // Run the spinup
    SW_CTL_run_spinup(
        &SW_Domain, tempVals, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    memcpy(
        &SW_Run.RunIn.weathRunAllHist[0],
        &SW_Run_Template.RunIn.weathRunAllHist[0],
        sizeof(SW_WEATHER_HIST)
    );

    // Run (a short) simulation
    swtest_set_simulation_years(&SW_Domain, 1980, 1981);
    SW_Domain.SW_ConstInfo.ModelSim.doOutput = swFALSE;
    SW_CTL_run_single_site(
        SW_Run.ModelIn->startyr,
        SW_Run.ModelIn->endyr,
        &SW_Domain,
        &SW_Run_Template,
        &SW_Run,
        &LogInfo
    );
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    for (i = 0; i < n; i++) {
        // Check soil temp after spinup
        EXPECT_NE(prevTemp[i], SW_Run.SoilWatSim.avgLyrTemp[i])
            << "Soil temp error in test " << i << ": "
            << SW_Run.SoilWatSim.avgLyrTemp[i];

        // Check soil moisture after spinup
        EXPECT_NE(prevMoist[i], SW_Run.SoilWatSim.swcBulk[Today][i])
            << "Soil moisture error in test " << i << ": "
            << SW_Run.SoilWatSim.swcBulk[Today][i];
    }

    // Deallocate arrays
    delete[] prevTemp;
    delete[] prevMoist;

    SW_VPD_deconstruct(&SW_Run.VegProdSim);
}

// Test SpinUp with mode = 1 and scope = duration
TEST_F(SpinUpFixtureTest, Mode1WithScopeEqualToDuration) {
    int i;
    int const n = 4; // n = number of soil layers to test
    double *prevTemp = new double[n];
    double *prevMoist = new double[n];
    double *tempVals = NULL;

    const TimeInt startyr = SW_Run.ModelIn->startyr;
    const TimeInt endyr = SW_Run.ModelIn->endyr;

    const TimeInt n_years = endyr - startyr + 1;

    SW_VPD_init_run_mem(
        SW_Run.VegProdIn->veg_method,
        SW_Run.SiteIn->methodMaxDepthSoilTemperature,
        n_years,
        SW_Run.ModelIn->SW_SpinUp.duration,
        &SW_Run.VegProdSim,
        &LogInfo
    );

    SW_Run.ModelIn->SW_SpinUp.mode = 1;
    SW_Run.ModelIn->SW_SpinUp.scope = 3;
    SW_Run.ModelIn->SW_SpinUp.duration = 3;

    // Turn on soil temperature simulations
    SW_Run.SiteIn->use_soil_temp = swTRUE;
    // Get initial soil temp and soil moisture levels
    for (i = 0; i < n; i++) {
        prevTemp[i] = SW_Run.RunIn.SoilRunIn.avgLyrTempInit[i];
        prevMoist[i] = SW_Run.SoilWatSim.swcBulk[Today][i];
    }
    // Turn on spinup flag
    SW_Run.ModelIn->SW_SpinUp.spinup = swTRUE;

    SW_CTL_prepare_simulation(
        &SW_Domain, NULL, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    // Run the spinup
    SW_CTL_run_spinup(
        &SW_Domain, tempVals, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    // Run (a short) simulation
    swtest_set_simulation_years(&SW_Domain, 1980, 1981);
    SW_Domain.SW_ConstInfo.ModelSim.doOutput = swFALSE;
    SW_CTL_run_single_site(
        SW_Run.ModelIn->startyr,
        SW_Run.ModelIn->endyr,
        &SW_Domain,
        &SW_Run_Template,
        &SW_Run,
        &LogInfo
    );
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    for (i = 0; i < n; i++) {
        // Check soil temp after spinup
        EXPECT_NE(prevTemp[i], SW_Run.SoilWatSim.avgLyrTemp[i])
            << "Soil temp error in test " << i << ": "
            << SW_Run.SoilWatSim.avgLyrTemp[i];

        // Check soil moisture after spinup
        EXPECT_NE(prevMoist[i], SW_Run.SoilWatSim.swcBulk[Today][i])
            << "Soil moisture error in test " << i << ": "
            << SW_Run.SoilWatSim.swcBulk[Today][i];
    }

    // Deallocate arrays
    delete[] prevTemp;
    delete[] prevMoist;
    SW_VPD_deconstruct(&SW_Run.VegProdSim);
}

// Test SpinUp with mode = 1 and scope < duration
TEST_F(SpinUpFixtureTest, Mode1WithScopeLessThanDuration) {
    int i;
    int const n = 4; // n = number of soil layers to test
    double *prevTemp = new double[n];
    double *prevMoist = new double[n];
    double *tempVals = NULL;

    const TimeInt startyr = SW_Run.ModelIn->startyr;
    const TimeInt endyr = SW_Run.ModelIn->endyr;

    const TimeInt n_years = endyr - startyr + 1;

    SW_VPD_init_run_mem(
        SW_Run.VegProdIn->veg_method,
        SW_Run.SiteIn->methodMaxDepthSoilTemperature,
        n_years,
        SW_Run.ModelIn->SW_SpinUp.duration,
        &SW_Run.VegProdSim,
        &LogInfo
    );

    SW_Run.ModelIn->SW_SpinUp.mode = 1;
    SW_Run.ModelIn->SW_SpinUp.scope = 1;
    SW_Run.ModelIn->SW_SpinUp.duration = 3;

    // Turn on soil temperature simulations
    SW_Run.SiteIn->use_soil_temp = swTRUE;
    // Get initial soil temp and soil moisture levels
    for (i = 0; i < n; i++) {
        prevTemp[i] = SW_Run.RunIn.SoilRunIn.avgLyrTempInit[i];
        prevMoist[i] = SW_Run.SoilWatSim.swcBulk[Today][i];
    }
    // Turn on spinup flag
    SW_Run.ModelIn->SW_SpinUp.spinup = swTRUE;

    SW_CTL_prepare_simulation(
        &SW_Domain, NULL, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    // Run the spinup
    SW_CTL_run_spinup(
        &SW_Domain, tempVals, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    // Run (a short) simulation
    swtest_set_simulation_years(&SW_Domain, 1980, 1981);
    SW_Domain.SW_ConstInfo.ModelSim.doOutput = swFALSE;
    SW_CTL_run_single_site(
        SW_Run.ModelIn->startyr,
        SW_Run.ModelIn->endyr,
        &SW_Domain,
        &SW_Run_Template,
        &SW_Run,
        &LogInfo
    );
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    for (i = 0; i < n; i++) {
        // Check soil temp after spinup
        EXPECT_NE(prevTemp[i], SW_Run.SoilWatSim.avgLyrTemp[i])
            << "Soil temp error in test " << i << ": "
            << SW_Run.SoilWatSim.avgLyrTemp[i];

        // Check soil moisture after spinup
        EXPECT_NE(prevMoist[i], SW_Run.SoilWatSim.swcBulk[Today][i])
            << "Soil moisture error in test " << i << ": "
            << SW_Run.SoilWatSim.swcBulk[Today][i];
    }

    // Deallocate arrays
    delete[] prevTemp;
    delete[] prevMoist;

    SW_VPD_deconstruct(&SW_Run.VegProdSim);
}

// Test SpinUp with mode = 2 and scope > duration
TEST_F(SpinUpFixtureTest, Mode2WithScopeGreaterThanDuration) {
    int i;
    int const n = 4; // n = number of soil layers to test
    double *prevTemp = new double[n];
    double *prevMoist = new double[n];
    double *tempVals = NULL;

    const TimeInt startyr = SW_Run.ModelIn->startyr;
    const TimeInt endyr = SW_Run.ModelIn->endyr;

    const TimeInt n_years = endyr - startyr + 1;

    SW_VPD_init_run_mem(
        SW_Run.VegProdIn->veg_method,
        SW_Run.SiteIn->methodMaxDepthSoilTemperature,
        n_years,
        SW_Run.ModelIn->SW_SpinUp.duration,
        &SW_Run.VegProdSim,
        &LogInfo
    );

    SW_Run.ModelIn->SW_SpinUp.mode = 2;
    SW_Run.ModelIn->SW_SpinUp.scope = 27;
    SW_Run.ModelIn->SW_SpinUp.duration = 3;

    // Turn on soil temperature simulations
    SW_Run.SiteIn->use_soil_temp = swTRUE;
    // Get initial soil temp and soil moisture levels
    for (i = 0; i < n; i++) {
        prevTemp[i] = SW_Run.RunIn.SoilRunIn.avgLyrTempInit[i];
        prevMoist[i] = SW_Run.SoilWatSim.swcBulk[Today][i];
    }
    // Turn on spinup flag
    SW_Run.ModelIn->SW_SpinUp.spinup = swTRUE;

    SW_CTL_prepare_simulation(
        &SW_Domain, NULL, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    // Run the spinup
    SW_CTL_run_spinup(
        &SW_Domain, tempVals, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    // Run (a short) simulation
    swtest_set_simulation_years(&SW_Domain, 1980, 1981);
    SW_Domain.SW_ConstInfo.ModelSim.doOutput = swFALSE;
    SW_CTL_run_single_site(
        SW_Run.ModelIn->startyr,
        SW_Run.ModelIn->endyr,
        &SW_Domain,
        &SW_Run_Template,
        &SW_Run,
        &LogInfo
    );
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    for (i = 0; i < n; i++) {
        // Check soil temp after spinup
        EXPECT_NE(prevTemp[i], SW_Run.SoilWatSim.avgLyrTemp[i])
            << "Soil temp error in test " << i << ": "
            << SW_Run.SoilWatSim.avgLyrTemp[i];

        // Check soil moisture after spinup
        EXPECT_NE(prevMoist[i], SW_Run.SoilWatSim.swcBulk[Today][i])
            << "Soil moisture error in test " << i << ": "
            << SW_Run.SoilWatSim.swcBulk[Today][i];
    }

    // Deallocate arrays
    delete[] prevTemp;
    delete[] prevMoist;

    SW_VPD_deconstruct(&SW_Run.VegProdSim);
}

// Test SpinUp with mode = 2 and scope = duration
TEST_F(SpinUpFixtureTest, Mode2WithScopeEqualToDuration) {
    int i;
    int const n = 4; // n = number of soil layers to test
    double *prevTemp = new double[n];
    double *prevMoist = new double[n];
    double *tempVals = NULL;

    const TimeInt startyr = SW_Run.ModelIn->startyr;
    const TimeInt endyr = SW_Run.ModelIn->endyr;

    const TimeInt n_years = endyr - startyr + 1;

    SW_VPD_init_run_mem(
        SW_Run.VegProdIn->veg_method,
        SW_Run.SiteIn->methodMaxDepthSoilTemperature,
        n_years,
        SW_Run.ModelIn->SW_SpinUp.duration,
        &SW_Run.VegProdSim,
        &LogInfo
    );

    SW_Run.ModelIn->SW_SpinUp.mode = 2;
    SW_Run.ModelIn->SW_SpinUp.scope = 3;
    SW_Run.ModelIn->SW_SpinUp.duration = 3;

    // Turn on soil temperature simulations
    SW_Run.SiteIn->use_soil_temp = swTRUE;
    // Get initial soil temp and soil moisture levels
    for (i = 0; i < n; i++) {
        prevTemp[i] = SW_Run.RunIn.SoilRunIn.avgLyrTempInit[i];
        prevMoist[i] = SW_Run.SoilWatSim.swcBulk[Today][i];
    }
    // Turn on spinup flag
    SW_Run.ModelIn->SW_SpinUp.spinup = swTRUE;

    SW_CTL_prepare_simulation(
        &SW_Domain, NULL, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    // Run the spinup
    SW_CTL_run_spinup(
        &SW_Domain, tempVals, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    // Run (a short) simulation
    swtest_set_simulation_years(&SW_Domain, 1980, 1981);
    SW_Domain.SW_ConstInfo.ModelSim.doOutput = swFALSE;
    SW_CTL_run_single_site(
        SW_Run.ModelIn->startyr,
        SW_Run.ModelIn->endyr,
        &SW_Domain,
        &SW_Run_Template,
        &SW_Run,
        &LogInfo
    );
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    for (i = 0; i < n; i++) {
        // Check soil temp after spinup
        EXPECT_NE(prevTemp[i], SW_Run.SoilWatSim.avgLyrTemp[i])
            << "Soil temp error in test " << i << ": "
            << SW_Run.SoilWatSim.avgLyrTemp[i];

        // Check soil moisture after spinup
        EXPECT_NE(prevMoist[i], SW_Run.SoilWatSim.swcBulk[Today][i])
            << "Soil moisture error in test " << i << ": "
            << SW_Run.SoilWatSim.swcBulk[Today][i];
    }

    // Deallocate arrays
    delete[] prevTemp;
    delete[] prevMoist;

    SW_VPD_deconstruct(&SW_Run.VegProdSim);
}

// Test SpinUp with mode = 2 and scope < duration
TEST_F(SpinUpFixtureTest, Mode2WithScopeLessThanDuration) {
    int i;
    int const n = 4; // n = number of soil layers to test
    double *prevTemp = new double[n];
    double *prevMoist = new double[n];
    double *tempVals = NULL;

    const TimeInt startyr = SW_Run.ModelIn->startyr;
    const TimeInt endyr = SW_Run.ModelIn->endyr;

    const TimeInt n_years = endyr - startyr + 1;

    SW_VPD_init_run_mem(
        SW_Run.VegProdIn->veg_method,
        SW_Run.SiteIn->methodMaxDepthSoilTemperature,
        n_years,
        SW_Run.ModelIn->SW_SpinUp.duration,
        &SW_Run.VegProdSim,
        &LogInfo
    );

    SW_Run.ModelIn->SW_SpinUp.mode = 2;
    SW_Run.ModelIn->SW_SpinUp.scope = 1;
    SW_Run.ModelIn->SW_SpinUp.duration = 3;

    // Turn on soil temperature simulations
    SW_Run.SiteIn->use_soil_temp = swTRUE;
    // Get initial soil temp and soil moisture levels
    for (i = 0; i < n; i++) {
        prevTemp[i] = SW_Run.RunIn.SoilRunIn.avgLyrTempInit[i];
        prevMoist[i] = SW_Run.SoilWatSim.swcBulk[Today][i];
    }
    // Turn on spinup flag
    SW_Run.ModelIn->SW_SpinUp.spinup = swTRUE;

    SW_CTL_prepare_simulation(
        &SW_Domain, NULL, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    // Run the spinup
    SW_CTL_run_spinup(
        &SW_Domain, tempVals, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    // Run (a short) simulation
    swtest_set_simulation_years(&SW_Domain, 1980, 1981);
    SW_Domain.SW_ConstInfo.ModelSim.doOutput = swFALSE;
    SW_CTL_run_single_site(
        SW_Run.ModelIn->startyr,
        SW_Run.ModelIn->endyr,
        &SW_Domain,
        &SW_Run_Template,
        &SW_Run,
        &LogInfo
    );
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    for (i = 0; i < n; i++) {
        // Check soil temp after spinup
        EXPECT_NE(prevTemp[i], SW_Run.SoilWatSim.avgLyrTemp[i])
            << "Soil temp error in test " << i << ": "
            << SW_Run.SoilWatSim.avgLyrTemp[i];

        // Check soil moisture after spinup
        EXPECT_NE(prevMoist[i], SW_Run.SoilWatSim.swcBulk[Today][i])
            << "Soil moisture error in test " << i << ": "
            << SW_Run.SoilWatSim.swcBulk[Today][i];
    }

    // Deallocate arrays
    delete[] prevTemp;
    delete[] prevMoist;

    SW_VPD_deconstruct(&SW_Run.VegProdSim);
}

// Spin-up samples complete years only; first simulated day with a bridge
TEST_F(SpinUpFixtureTest, SpinupCompleteYearsAndFirstSimDay) {
    LOG_INFO LogInfo2;

    // First simulated day: day 1 with spin-up and a delayed start (bridge)
    EXPECT_EQ(SW_DOM_calc_firstSimDoy(100, swTRUE, 3), 1);
    EXPECT_EQ(SW_DOM_calc_firstSimDoy(100, swFALSE, 0), 100);
    EXPECT_EQ(SW_DOM_calc_firstSimDoy(1, swTRUE, 3), 1);

    SW_Domain.SW_SpinUp.spinup = swTRUE;
    SW_Domain.SW_SpinUp.duration = 3;
    SW_Domain.SW_SpinUp.scope = 1;

    // Single year with a delayed start: no complete year to sample
    SW_Domain.startyr = 1980;
    SW_Domain.endyr = 1980;
    SW_Domain.startstart = 100;
    SW_Domain.endend = 366;
    sw_init_logs(NULL, &LogInfo2);
    SW_DOM_check_time(&SW_Domain, &LogInfo2);
    EXPECT_TRUE(LogInfo2.stopRun);

    // Partial first and last year: one complete year (1981)
    SW_Domain.endyr = 1982;
    SW_Domain.endend = 300;
    sw_init_logs(NULL, &LogInfo2);
    SW_DOM_check_time(&SW_Domain, &LogInfo2);
    EXPECT_FALSE(LogInfo2.stopRun);

    SW_Domain.SW_SpinUp.scope = 2;
    sw_init_logs(NULL, &LogInfo2);
    SW_DOM_check_time(&SW_Domain, &LogInfo2);
    EXPECT_TRUE(LogInfo2.stopRun);

    // StartDoy after EndDoy in a single-year simulation
    SW_Domain.SW_SpinUp.duration = 0;
    SW_Domain.endyr = 1980;
    SW_Domain.endend = 50;
    sw_init_logs(NULL, &LogInfo2);
    SW_DOM_check_time(&SW_Domain, &LogInfo2);
    EXPECT_TRUE(LogInfo2.stopRun);
}

// Weather of a year that spin-up and simulation visit repeatedly is
// finalized (imputed and scaled) only once
TEST_F(SpinUpFixtureTest, SpinupFinalizesWeatherOncePerYear) {
    double *tempVals = NULL;
    TimeInt month;
    TimeInt day;

    const double scaleTmax = 2.;
    const TimeInt n_years = SW_Run.ModelIn->endyr - SW_Run.ModelIn->startyr + 1;
    const TimeInt nDays1980 = Time_get_lastdoy_y(1980);
    double *rawTmax = new double[nDays1980];

    SW_VPD_init_run_mem(
        SW_Run.VegProdIn->veg_method,
        SW_Run.SiteIn->methodMaxDepthSoilTemperature,
        n_years,
        SW_Run.ModelIn->SW_SpinUp.duration,
        &SW_Run.VegProdSim,
        &LogInfo
    );

    // Treat current values of 1980 as read (not yet finalized)
    SW_Run.RunIn.weathRunAllHist[0].finalized = swFALSE;
    for (day = 0; day < nDays1980; day++) {
        rawTmax[day] = SW_Run.RunIn.weathRunAllHist[0].temp_max[day];
    }
    // nc mode copies the weather of each year from the template
    SW_Run_Template.RunIn.weathRunAllHist[0] = SW_Run.RunIn.weathRunAllHist[0];

    // Non-trivial scaling
    for (month = 0; month < MAX_MONTHS; month++) {
        SW_Run.WeatherIn->scale_temp_max[month] = scaleTmax;
    }
    SW_Run.WeatherSim.trivialScaling = swFALSE;

    // Spin-up visits 1980 three times, then simulate 1980
    SW_Run.ModelIn->SW_SpinUp.mode = 2;
    SW_Run.ModelIn->SW_SpinUp.scope = 1;
    SW_Run.ModelIn->SW_SpinUp.duration = 3;
    SW_Run.ModelIn->SW_SpinUp.spinup = swTRUE;

    SW_CTL_prepare_simulation(
        &SW_Domain, NULL, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    SW_CTL_run_spinup(
        &SW_Domain, tempVals, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    SW_Domain.SW_ConstInfo.ModelSim.doOutput = swFALSE;
    SW_CTL_run_single_site(
        1980, 1980, &SW_Domain, &SW_Run_Template, &SW_Run, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    EXPECT_TRUE(SW_Run.RunIn.weathRunAllHist[0].finalized);
    for (day = 0; day < nDays1980; day++) {
        const bool isMissing = missing(rawTmax[day]);

        if (!isMissing) {
            EXPECT_NEAR(
                SW_Run.RunIn.weathRunAllHist[0].temp_max[day],
                rawTmax[day] + scaleTmax,
                tol9
            ) << "day "
              << day + 1;
        }
    }

    delete[] rawTmax;
    SW_VPD_deconstruct(&SW_Run.VegProdSim);
}

// With spin-up, days before StartDoy are simulated without output (bridge):
// the state at the end of the first year does not depend on StartDoy
TEST_F(SpinUpFixtureTest, SpinupBridgeStateIndependentOfStartDoy) {
    SW_RUN SW_Run2;
    SW_RUN *runs[2] = {&SW_Run, &SW_Run2};
    double *tempVals = NULL;
    int k;
    LyrIndex i;

    const TimeInt startDoy[2] = {2, 100};
    const TimeInt n_years = SW_Run.ModelIn->endyr - SW_Run.ModelIn->startyr + 1;
    const SW_MODEL_SIM savedModelSim = SW_Domain.SW_ConstInfo.ModelSim;

#if defined(SWNETCDF)
    SW_WTH_allocateAllWeather(
        &SW_Run2.RunIn.weathRunAllHist, n_years, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);
#endif

    SW_RUN_deepCopy(&SW_Run, &SW_Run2, swTRUE, n_years, &LogInfo);
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    SW_Run.SiteIn->use_soil_temp = swTRUE;
    SW_Run.ModelIn->SW_SpinUp.spinup = swTRUE;
    SW_Run.ModelIn->SW_SpinUp.mode = 2;
    SW_Run.ModelIn->SW_SpinUp.scope = 1;
    SW_Run.ModelIn->SW_SpinUp.duration = 2;

    for (k = 0; k < 2; k++) {
        SW_Domain.startstart = startDoy[k];
        SW_Run.ModelIn->startstart = startDoy[k];
        SW_Domain.firstSimDoy = SW_DOM_calc_firstSimDoy(
            startDoy[k], swTRUE, SW_Run.ModelIn->SW_SpinUp.duration
        );
        SW_Run.ModelIn->firstSimDoy = SW_Domain.firstSimDoy;
        SW_Domain.SW_ConstInfo.ModelSim = savedModelSim;

        SW_VPD_init_run_mem(
            runs[k]->VegProdIn->veg_method,
            runs[k]->SiteIn->methodMaxDepthSoilTemperature,
            n_years,
            runs[k]->ModelIn->SW_SpinUp.duration,
            &runs[k]->VegProdSim,
            &LogInfo
        );

        SW_CTL_prepare_simulation(
            &SW_Domain, NULL, &SW_Run_Template, runs[k], &LogInfo, &LogInfo
        );
        sw_fail_on_error(ROOT_PROC, &LogInfo);

        SW_CTL_run_spinup(
            &SW_Domain, tempVals, &SW_Run_Template, runs[k], &LogInfo, &LogInfo
        );
        sw_fail_on_error(ROOT_PROC, &LogInfo);

        SW_Domain.SW_ConstInfo.ModelSim.doOutput = swFALSE;
        SW_CTL_run_single_site(
            1980, 1980, &SW_Domain, &SW_Run_Template, runs[k], &LogInfo
        );
        sw_fail_on_error(ROOT_PROC, &LogInfo);
    }

    for (i = 0; i < SW_Run.RunIn.SiteRunIn.n_layers; i++) {
        EXPECT_DOUBLE_EQ(
            SW_Run.SoilWatSim.swcBulk[Today][i],
            SW_Run2.SoilWatSim.swcBulk[Today][i]
        ) << "layer "
          << i;
        EXPECT_DOUBLE_EQ(
            SW_Run.SoilWatSim.avgLyrTemp[i], SW_Run2.SoilWatSim.avgLyrTemp[i]
        ) << "layer "
          << i;
    }
    EXPECT_DOUBLE_EQ(
        SW_Run.SoilWatSim.snowpack[Today], SW_Run2.SoilWatSim.snowpack[Today]
    );

    SW_VPD_deconstruct(&SW_Run.VegProdSim);
    SW_CTL_clear_model(swTRUE, SW_Domain.OutDom.nvar_OUT, &SW_Run2);
}

// Weather before StartDoy that remains missing after imputation (more
// missing days than LOCF imputes) is filled from the last spin-up year
TEST_F(SpinUpFixtureTest, SpinupFillsMissingWeatherBeforeStartDoy) {
    double *tempVals = NULL;
    TimeInt doy;
    TimeInt month;
    int k;
    Bool hasWarning = swFALSE;

    const TimeInt startDoy = 100;
    const TimeInt doyFeb28 = 59;
    const TimeInt n_years = SW_Run.ModelIn->endyr - SW_Run.ModelIn->startyr + 1;
    SW_WEATHER_HIST *w1980 = &SW_Run.RunIn.weathRunAllHist[0];
    SW_WEATHER_HIST *w1981 = &SW_Run.RunIn.weathRunAllHist[1];
    const double scaleTmax = 1.;
    double expTmax[MAX_DAYS];

    SW_VPD_init_run_mem(
        SW_Run.VegProdIn->veg_method,
        SW_Run.SiteIn->methodMaxDepthSoilTemperature,
        n_years,
        SW_Run.ModelIn->SW_SpinUp.duration,
        &SW_Run.VegProdSim,
        &LogInfo
    );

    // Missing Tmax on days 2-99 of 1980 (1980 and 1981 not yet finalized);
    // scaling must not undo missingness of days that LOCF does not impute
    SW_Run.WeatherIn->generateWeatherMethod = wgLOCF;
    for (month = 0; month < MAX_MONTHS; month++) {
        SW_Run.WeatherIn->scale_temp_max[month] = scaleTmax;
    }
    SW_Run.WeatherSim.trivialScaling = swFALSE;
    for (doy = 2; doy < startDoy; doy++) {
        w1980->temp_max[doy - 1] = SW_MISSING;
    }
    w1980->finalized = swFALSE;
    w1981->finalized = swFALSE;

    // Expected fill values: finalized (scaled) values of 1981
    for (doy = 1; doy <= doyFeb28; doy++) {
        expTmax[doy - 1] = w1981->temp_max[doy - 1] + scaleTmax;
    }

    // nc mode copies the weather of each year from the template
    SW_Run_Template.RunIn.weathRunAllHist[0] = *w1980;
    SW_Run_Template.RunIn.weathRunAllHist[1] = *w1981;

    SW_Run.ModelIn->SW_SpinUp.spinup = swTRUE;
    SW_Run.ModelIn->SW_SpinUp.mode = 2;
    SW_Run.ModelIn->SW_SpinUp.scope = 1;
    SW_Run.ModelIn->SW_SpinUp.duration = 1;
    SW_Domain.startstart = startDoy;
    SW_Run.ModelIn->startstart = startDoy;
    SW_Domain.firstSimDoy = 1;
    SW_Run.ModelIn->firstSimDoy = 1;

    SW_CTL_prepare_simulation(
        &SW_Domain, NULL, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    SW_CTL_run_spinup(
        &SW_Domain, tempVals, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    SW_Domain.SW_ConstInfo.ModelSim.doOutput = swFALSE;
    SW_CTL_run_single_site(
        1980, 1980, &SW_Domain, &SW_Run_Template, &SW_Run, &LogInfo
    );
    ASSERT_FALSE(LogInfo.stopRun) << LogInfo.errorMsg;

    EXPECT_EQ(SW_Domain.SW_SpinUp.lastYear, 1981);
    for (k = 0; k < LogInfo.numWarnings && k < MAX_MSGS; k++) {
        if (strstr(LogInfo.warningMsgs[k], "dates of year 1981") != NULL) {
            hasWarning = swTRUE;
        }
    }
    EXPECT_TRUE(hasWarning);

    // Same calendar dates (1980 is a leap year; 1981 is not)
    for (doy = 1; doy <= doyFeb28; doy++) {
        EXPECT_DOUBLE_EQ(w1980->temp_max[doy - 1], expTmax[doy - 1])
            << "doy " << doy;
    }

    SW_VPD_deconstruct(&SW_Run.VegProdSim);
}

// Evaluate spinup

// Spin-up years are drawn by SW_CTL_prepare_simulation() and stored; mode 1
// draws the same years as a fresh draw from the same random number generator
TEST_F(SpinUpFixtureTest, SpinupYearsDrawnAndStored) {
    TimeInt i;
    const TimeInt duration = 5;
    const TimeInt startyr = SW_Run.ModelIn->startyr;
    const TimeInt mode2Expected[5] = {
        startyr, startyr + 1, startyr + 2, startyr, startyr + 1
    };
    sw_random_t rng;

    SW_Run.ModelIn->SW_SpinUp.spinup = swTRUE;
    SW_Run.ModelIn->SW_SpinUp.duration = duration;

    // Mode 1: random resample
    SW_Run.ModelIn->SW_SpinUp.mode = 1;
    SW_Run.ModelIn->SW_SpinUp.scope = 10;
    rng = SW_Run.ModelIn->SW_SpinUp.spinup_rng;

    SW_CTL_prepare_simulation(
        &SW_Domain, NULL, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    ASSERT_EQ(SW_Domain.SW_SpinUp.nYears, duration);
    ASSERT_NE(SW_Domain.SW_SpinUp.years, nullptr);
    for (i = 0; i < duration; i++) {
        EXPECT_EQ(
            SW_Domain.SW_SpinUp.years[i],
            (TimeInt) RandUniIntRange(startyr, startyr + 9, &rng)
        ) << "spin-up year "
          << i;
    }
    EXPECT_EQ(
        SW_Domain.SW_SpinUp.lastYear, SW_Domain.SW_SpinUp.years[duration - 1]
    );

    // Mode 2: sequence of the first `scope` years (drawn years are replaced)
    SW_Run.ModelIn->SW_SpinUp.mode = 2;
    SW_Run.ModelIn->SW_SpinUp.scope = 3;

    SW_CTL_prepare_simulation(
        &SW_Domain, NULL, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    ASSERT_EQ(SW_Domain.SW_SpinUp.nYears, duration);
    for (i = 0; i < duration; i++) {
        EXPECT_EQ(SW_Domain.SW_SpinUp.years[i], mode2Expected[i])
            << "spin-up year " << i;
    }
}

// The spin-up needs the years drawn by SW_CTL_prepare_simulation()
TEST_F(SpinUpFixtureTest, SpinupRequiresDrawnYears) {
    double *tempVals = NULL;

    SW_Run.ModelIn->SW_SpinUp.spinup = swTRUE;
    SW_Run.ModelIn->SW_SpinUp.mode = 1;
    SW_Run.ModelIn->SW_SpinUp.scope = 1;
    SW_Run.ModelIn->SW_SpinUp.duration = 2;

    SW_CTL_run_spinup(
        &SW_Domain, tempVals, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    EXPECT_TRUE(LogInfo.stopRun);
    EXPECT_THAT(LogInfo.errorMsg, HasSubstr("Spin-up years were not drawn"));
}

#ifdef SW2_SpinupEvaluation
// Run SOILWAT2 unit tests with flag
// ```
//   CPPFLAGS=-DSW2_SpinupEvaluation make test
//   bin/sw_test --gtest_filter=*SpinupEvaluation*
// ```
//
// Produce plots based on output generated above
// ```
//   Rscript tools/rscripts/Rscript__SW2_SpinupEvaluation.R
// ```

TEST_F(SpinUpFixtureTest, SpinupEvaluation) {
    const TimeInt n_years = SW_Domain.endyr - SW_Domain.startyr + 1;

    SW_RUN local_sw;
    LOG_INFO local_LogInfo;

    FILE *fp;
    char fname[FILENAME_MAX];
    int i;
    const int n = 8; // n = number of soil layers to test
    int k1;
    int k2;
    int k3;
    const int test_duration[6] = {0, 1, 3, 5, 10, 20};
    const double test_swcInit[4] = {0.5, 1, 15, 45};
    const double test_tsInit[5][8] = {
        {-2, -2, -2, -2, -2, -2, -2, -2},
        {0, 0, 0, 0, 0, 0, 0, 0},
        {-1, -1, -1, -1, 0, 0, 1, 1},
        {-2, -1.5, -1.25, -0.75, -0.5, 0.5, 1.5, 2},
        {2, 2, 2, 2, 2, 2, 2, 2}
    };
    double *tempVals = NULL;

    const TimeInt endyr = SW_Run.ModelIn->endyr;
    const SW_MODEL_SIM savedModelSim = SW_Domain.SW_ConstInfo.ModelSim;
    bool dirExists;

    // Output file
    (void) snprintf(
        fname,
        sizeof fname,
        "%s%s",
        SW_Domain.SW_PathInputs.outputPrefix,
        "Table__SW2_SpinupEvaluation.csv"
    );
    dirExists = (bool) DirExists(SW_Domain.SW_PathInputs.outputPrefix);

    if (!dirExists) {
        MkDir(SW_Domain.SW_PathInputs.outputPrefix, &LogInfo);
        sw_fail_on_error(ROOT_PROC, &LogInfo);
    }
    fp = OpenFile(fname, "w", &LogInfo);
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    // Column names
    (void) fprintf(
        fp,
        "stage,spinup_duration,swc_init,ts_init,variable,soil_layer,value"
        "\n"
    );


    for (k1 = 0; k1 < 6; k1++) {
        for (k2 = 0; k2 < 4; k2++) {
            for (k3 = 0; k3 < 5; k3++) {

                // Initialize logs and silence warn/error reporting
                sw_init_logs(NULL, &local_LogInfo);

                // Reset time keeping (shared among runs)
                SW_Domain.SW_ConstInfo.ModelSim = savedModelSim;

#if defined(SWNETCDF)
                SW_WTH_allocateAllWeather(
                    &local_sw.RunIn.weathRunAllHist, n_years, &local_LogInfo
                );
                sw_fail_on_error(ROOT_PROC, &local_LogInfo);
#endif

                // deep copy of template
                SW_RUN_deepCopy(
                    &SW_Run, &local_sw, swTRUE, n_years, &local_LogInfo
                );
                // exit test program if unexpected error
                sw_fail_on_error(ROOT_PROC, &local_LogInfo);

                SW_VPD_init_run_mem(
                    local_sw.VegProdIn->veg_method,
                    local_sw.SiteIn->methodMaxDepthSoilTemperature,
                    n_years,
                    test_duration[k1],
                    &local_sw.VegProdSim,
                    &local_LogInfo
                );
                // exit test program if unexpected error
                sw_fail_on_error(ROOT_PROC, &local_LogInfo);


                //--- k1: set spinup
                local_sw.ModelIn->SW_SpinUp.spinup = swTRUE;
                local_sw.ModelIn->SW_SpinUp.duration = test_duration[k1];
                local_sw.ModelIn->SW_SpinUp.mode = 1;
                local_sw.ModelIn->SW_SpinUp.scope = 1;


                //--- k2: set initial swc values
                local_sw.SiteIn->SWCInitVal = test_swcInit[k2];
                SW_SIT_init_run(
                    local_sw.VegProdIn,
                    &local_sw.VegProdSim,
                    local_sw.SiteIn,
                    &local_sw.RunIn.SiteRunIn,
                    &local_sw.SiteSim,
                    &local_sw.RunIn.SoilRunIn,
                    SW_Run.RunIn.SiteRunIn.n_layers,
                    &local_LogInfo
                );
                // exit test program if unexpected error
                sw_fail_on_error(ROOT_PROC, &local_LogInfo);
                SW_SWC_init_run(
                    &local_sw.SoilWatSim,
                    &local_sw.SiteSim,
                    &local_sw.WeatherSim.temp_snow,
                    &local_sw.WeatherSim.snow_age,
                    SW_Run.RunIn.SiteRunIn.n_layers
                );


                //---k3: set initial soil temperature
                local_sw.SiteIn->use_soil_temp = swTRUE;
                for (i = 0; i < n; i++) {
                    local_sw.RunIn.SoilRunIn.avgLyrTempInit[i] =
                        test_tsInit[k3][i];
                }

                // Draw spin-up years (duration of k1), initialize vegetation
                SW_CTL_prepare_simulation(
                    &SW_Domain,
                    NULL,
                    &SW_Run_Template,
                    &local_sw,
                    &local_LogInfo,
                    &local_LogInfo
                );
                sw_fail_on_error(ROOT_PROC, &local_LogInfo);

                // Print initial values
                for (i = 0; i < n; i++) {
                    (void) fprintf(
                        fp,
                        "init,%d,%f,%d,swc,%d,%f\n"
                        "init,%d,%f,%d,ts,%d,%f\n",
                        test_duration[k1],
                        test_swcInit[k2],
                        k3,
                        i,
                        local_sw.SoilWatSim.swcBulk[Today][i],
                        test_duration[k1],
                        test_swcInit[k2],
                        k3,
                        i,
                        local_sw.RunIn.SoilRunIn.avgLyrTempInit[i]
                    );
                }
                (void) fflush(fp);


                // Run the spinup
                if (test_duration[k1] > 0) {
                    SW_CTL_run_spinup(
                        &SW_Domain,
                        tempVals,
                        &SW_Run_Template,
                        &local_sw,
                        &local_LogInfo,
                        &local_LogInfo
                    );
                    sw_fail_on_error(ROOT_PROC, &local_LogInfo);

                    // Print values after spinup
                    for (i = 0; i < n; i++) {
                        (void) fprintf(
                            fp,
                            "spinup,%d,%f,%d,swc,%d,%f\n"
                            "spinup,%d,%f,%d,ts,%d,%f\n",
                            test_duration[k1],
                            test_swcInit[k2],
                            k3,
                            i,
                            local_sw.SoilWatSim.swcBulk[Today][i],
                            test_duration[k1],
                            test_swcInit[k2],
                            k3,
                            i,
                            local_sw.SoilWatSim.avgLyrTemp[i]
                        );
                    }
                    (void) fflush(fp);
                }


                // Run (a short) simulation
                local_sw.ModelIn->endyr = local_sw.ModelIn->startyr;
                local_sw.ModelSim->doOutput = swFALSE;
                local_sw.ModelSim->lastdoy =
                    Time_get_lastdoy_y(local_sw.ModelIn->endyr);
                local_sw.ModelSim->year = local_sw.ModelIn->startyr;
                SW_CTL_run_single_site(
                    local_sw.ModelIn->startyr,
                    local_sw.ModelIn->endyr,
                    &SW_Domain,
                    &SW_Run_Template,
                    &local_sw,
                    &local_LogInfo
                );
                local_sw.ModelIn->endyr = endyr;

                // exit test program if unexpected error
                sw_fail_on_error(ROOT_PROC, &local_LogInfo);

                // Print values after simulation
                for (i = 0; i < n; i++) {
                    (void) fprintf(
                        fp,
                        "srun,%d,%f,%d,swc,%d,%f\n"
                        "srun,%d,%f,%d,ts,%d,%f\n",
                        test_duration[k1],
                        test_swcInit[k2],
                        k3,
                        i,
                        local_sw.SoilWatSim.swcBulk[Today][i],
                        test_duration[k1],
                        test_swcInit[k2],
                        k3,
                        i,
                        local_sw.SoilWatSim.avgLyrTemp[i]
                    );
                }
                (void) fflush(fp);

                SW_CTL_clear_model(
                    swTRUE, SW_Domain.OutDom.nvar_OUT, &local_sw
                );
            } // end of loop over test_tsInit
        } // end of loop over test_swcInit
    } // end of loop over test_duration

    CloseFile(&fp, &LogInfo);
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error
}
#endif // end of SW2_SpinupEvaluation_Test

} // namespace
