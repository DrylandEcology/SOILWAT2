#include "include/generic.h"        // for Bool, swFALSE, swTRUE
#include "include/SW_Control.h"     // for SW_CTL_run_daily_timesteps, runSims
#include "include/SW_datastructs.h" // for SW_RUN, SW_WALLTIME
#include "include/SW_Defines.h"     // for TimeInt, ROOT_PROC, MAX_MONTHS
#include "include/SW_Main_lib.h"    // for sw_fail_on_error
#include "include/SW_VegProd.h"     // for SW_VPD_init_run_mem, SW_VPD_deco...
#include "include/SW_Weather.h"     // for wgHist, wgLOCF
#include "include/Times.h"          // for Time_get_lastdoy_y
#include "tests/gtests/sw_testhelpers.h" // for AllTestFixture
#include "gmock/gmock.h"                 // for HasSubstr
#include "gtest/gtest.h"                 // for Message, AssertionResult
#include <stddef.h>                      // for NULL

using ::testing::HasSubstr;

namespace {
// Run days with SW_CTL_run_daily_timesteps() as SW_CTL_run_single_site() does
void run_days(
    TimeInt startDay,
    TimeInt endDay,
    SW_DOMAIN *SW_Domain,
    SW_RUN *sw_template,
    SW_RUN *SW_Run,
    Bool *stoppedEarly,
    LOG_INFO *LogInfo
) {
    double *tempVals = NULL;
    short *tempShortVals = NULL;
    int *tempIntVals = NULL;
    SW_WALLTIME *wt = NULL;

    SW_CTL_run_daily_timesteps(
        sw_template,
        startDay,
        endDay,
        NO_IO_TIMING,
        tempVals,
        tempShortVals,
        tempIntVals,
        SW_Domain,
        SW_Run,
        LogInfo,
        wt,
        stoppedEarly,
        LogInfo
    );
}

// A stop request ends the daily loop before the requested days are complete
TEST_F(AllTestFixture, ControlRunDailyTimestepsReportsStop) {
    const TimeInt nDays = 3;
    const TimeInt *doy = &SW_Domain.SW_ConstInfo.ModelSim.doy;

    Bool stoppedEarly = swTRUE;
    TimeInt prevDoy;

    const TimeInt n_years =
        swtest_shorten_simulation(&SW_Domain, swtest_nYearsShort);

    SW_VPD_init_run_mem(
        SW_Run.VegProdIn->veg_method,
        SW_Run.SiteIn->methodMaxDepthSoilTemperature,
        n_years,
        SW_Run.ModelIn->SW_SpinUp.duration,
        &SW_Run.VegProdSim,
        &LogInfo
    );

    // Without a stop request: all requested days are simulated
    prevDoy = *doy;
    SW_CTL_prepare_simulation(
        &SW_Domain, NULL, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    run_days(
        1, nDays, &SW_Domain, &SW_Run_Template, &SW_Run, &stoppedEarly, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);
    EXPECT_FALSE(stoppedEarly);
    EXPECT_EQ(*doy, prevDoy + nDays);

    // With a pending stop request: no day is simulated
    prevDoy = *doy;
    runSims = 0;
    run_days(
        nDays + 1,
        2 * nDays,
        &SW_Domain,
        &SW_Run_Template,
        &SW_Run,
        &stoppedEarly,
        &LogInfo
    );
    runSims = 1; // withdraw the request for other tests
    sw_fail_on_error(ROOT_PROC, &LogInfo);
    EXPECT_TRUE(stoppedEarly);
    EXPECT_EQ(*doy, prevDoy);

    SW_VPD_deconstruct(&SW_Run.VegProdSim);
}

// Days cannot be simulated before SW_CTL_prepare_simulation()
TEST_F(AllTestFixture, ControlPrepareRequiredBeforeFirstDay) {
    Bool stoppedEarly = swFALSE;

    const TimeInt n_years =
        swtest_shorten_simulation(&SW_Domain, swtest_nYearsShort);

    SW_VPD_init_run_mem(
        SW_Run.VegProdIn->veg_method,
        SW_Run.SiteIn->methodMaxDepthSoilTemperature,
        n_years,
        SW_Run.ModelIn->SW_SpinUp.duration,
        &SW_Run.VegProdSim,
        &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    SW_Domain.SW_ConstInfo.ModelSim.simPrepared = swFALSE;

    run_days(
        1, 1, &SW_Domain, &SW_Run_Template, &SW_Run, &stoppedEarly, &LogInfo
    );
    EXPECT_TRUE(LogInfo.stopRun);
    EXPECT_THAT(
        LogInfo.errorMsg, HasSubstr("SW_CTL_prepare_simulation() must be")
    );

    SW_VPD_deconstruct(&SW_Run.VegProdSim);
}

#if !defined(SWNETCDF)
// Sum of daily precipitation of the first year
double sum_ppt_first_year(const SW_RUN *SW_Run) {
    TimeInt doy;
    double sum = 0.;
    const TimeInt lastDoy = Time_get_lastdoy_y(SW_Run->ModelIn->startyr);

    for (doy = 0; doy < lastDoy; doy++) {
        sum += SW_Run->RunIn.weathRunAllHist[0].ppt[doy];
    }
    return sum;
}

// `veg_method` 1: vegetation is initialized once, before the spin-up:
// vegetation set after SW_CTL_prepare_simulation() is not estimated again
// during the spin-up or at the start of the simulation; weather is scaled
// once, before the estimate
TEST_F(AllTestFixture, ControlPrepareInitializesVegetationOnce) {
    int k;
    TimeInt yearIdx;
    Bool stoppedEarly = swFALSE;
    double cover[NVEGTYPES];
    double *tempVals = NULL;
    double sumPPT;
    const double scalePPT = 2.;
    // The spin-up turns output on; the fixture has no output memory
    const Bool doOutput = SW_Domain.SW_ConstInfo.ModelSim.doOutput;

    const TimeInt n_years = SW_Run.ModelIn->endyr - SW_Run.ModelIn->startyr + 1;

    SW_Run.VegProdIn->veg_method = VEG_METHOD_LONG_EST;

    // Spin-up of the first year (mode 2 is deterministic)
    SW_Run.ModelIn->SW_SpinUp.spinup = swTRUE;
    SW_Run.ModelIn->SW_SpinUp.mode = 2;
    SW_Run.ModelIn->SW_SpinUp.scope = 1;
    SW_Run.ModelIn->SW_SpinUp.duration = 1;

    // Scale precipitation of weather that is not yet finalized
    for (k = 0; k < MAX_MONTHS; k++) {
        SW_Run.WeatherIn->scale_precip[k] = scalePPT;
    }
    SW_Run.WeatherSim.trivialScaling = swFALSE;
    for (yearIdx = 0; yearIdx < n_years; yearIdx++) {
        SW_Run.RunIn.weathRunAllHist[yearIdx].finalized = swFALSE;
    }
    sumPPT = sum_ppt_first_year(&SW_Run);

    SW_VPD_init_run_mem(
        SW_Run.VegProdIn->veg_method,
        SW_Run.SiteIn->methodMaxDepthSoilTemperature,
        n_years,
        SW_Run.ModelIn->SW_SpinUp.duration,
        &SW_Run.VegProdSim,
        &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    SW_CTL_prepare_simulation(
        &SW_Domain, NULL, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);
    EXPECT_TRUE(SW_Domain.SW_ConstInfo.ModelSim.simPrepared);
    EXPECT_NEAR(sum_ppt_first_year(&SW_Run), scalePPT * sumPPT, 1e-9);

    // Replace the estimated cover with equal shares of all types
    ForEachVegType(k) {
        SW_Run.RunIn.VegProdRunIn.veg.cov[k].fCover = 1. / NVEGTYPES;
        cover[k] = SW_Run.RunIn.VegProdRunIn.veg.cov[k].fCover;
    }
    SW_Run.RunIn.VegProdRunIn.bare_cov.fCover = 0.;

    SW_CTL_run_spinup(
        &SW_Domain, tempVals, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);
    SW_Domain.SW_ConstInfo.ModelSim.doOutput = doOutput;

    run_days(
        1, 3, &SW_Domain, &SW_Run_Template, &SW_Run, &stoppedEarly, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    ForEachVegType(k) {
        EXPECT_DOUBLE_EQ(SW_Run.RunIn.VegProdRunIn.veg.cov[k].fCover, cover[k]);
    }
    EXPECT_NEAR(sum_ppt_first_year(&SW_Run), scalePPT * sumPPT, 1e-9);

    SW_VPD_deconstruct(&SW_Run.VegProdSim);
}

// All years are finalized (here, a missing day is imputed) before the
// spin-up and before vegetation is estimated, for any `veg_method`
TEST_F(AllTestFixture, ControlPrepareFinalizesAllYears) {
    int k;
    TimeInt yearIdx;
    double sumCover;
    const TimeInt gapYearIdx = 1;
    const TimeInt gapDoy0 = 99;

    const TimeInt n_years = SW_Run.ModelIn->endyr - SW_Run.ModelIn->startyr + 1;

    SW_Run.VegProdIn->veg_method = VEG_METHOD_FILE;
    SW_Run.WeatherIn->generateWeatherMethod = wgLOCF;

    // Raw (not finalized) weather of the second year with a missing day
    SW_Run.RunIn.weathRunAllHist[gapYearIdx].temp_max[gapDoy0] = SW_MISSING;
    SW_Run.RunIn.weathRunAllHist[gapYearIdx].temp_min[gapDoy0] = SW_MISSING;
    SW_Run.RunIn.weathRunAllHist[gapYearIdx].temp_avg[gapDoy0] = SW_MISSING;
    SW_Run.RunIn.weathRunAllHist[gapYearIdx].ppt[gapDoy0] = SW_MISSING;
    SW_Run.RunIn.weathRunAllHist[gapYearIdx].finalized = swFALSE;

    SW_VPD_init_run_mem(
        SW_Run.VegProdIn->veg_method,
        SW_Run.SiteIn->methodMaxDepthSoilTemperature,
        n_years,
        SW_Run.ModelIn->SW_SpinUp.duration,
        &SW_Run.VegProdSim,
        &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    SW_CTL_prepare_simulation(
        &SW_Domain, NULL, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    for (yearIdx = 0; yearIdx < n_years; yearIdx++) {
        EXPECT_TRUE(SW_Run.RunIn.weathRunAllHist[yearIdx].finalized)
            << "year index " << yearIdx;
    }

    EXPECT_FALSE(
        missing(SW_Run.RunIn.weathRunAllHist[gapYearIdx].temp_max[gapDoy0])
    );
    EXPECT_FALSE(missing(SW_Run.RunIn.weathRunAllHist[gapYearIdx].ppt[gapDoy0])
    );

    sumCover = SW_Run.RunIn.VegProdRunIn.bare_cov.fCover;
    ForEachVegType(k) {
        sumCover += SW_Run.RunIn.VegProdRunIn.veg.cov[k].fCover;
    }
    EXPECT_NEAR(sumCover, 1., 1e-9);

    SW_VPD_deconstruct(&SW_Run.VegProdSim);
}

// Each year starts from the last day of the previous year, e.g., LOCF fills
// a gap on the first day of a year with the last day of the previous year
// (as in a simulation without spin-up)
TEST_F(AllTestFixture, ControlPrepareCarriesStateAcrossYears) {
    const TimeInt gapYearIdx = 1;
    const TimeInt n_years = SW_Run.ModelIn->endyr - SW_Run.ModelIn->startyr + 1;
    const TimeInt lastDoy0 = Time_get_lastdoy_y(SW_Run.ModelIn->startyr) - 1;
    SW_WEATHER_HIST *prevYear = &SW_Run.RunIn.weathRunAllHist[gapYearIdx - 1];
    SW_WEATHER_HIST *gapYear = &SW_Run.RunIn.weathRunAllHist[gapYearIdx];

    SW_Run.VegProdIn->veg_method = VEG_METHOD_FILE;
    SW_Run.WeatherIn->generateWeatherMethod = wgLOCF;

    // Raw (not finalized) weather of the second year with a missing first day
    gapYear->temp_max[0] = SW_MISSING;
    gapYear->temp_min[0] = SW_MISSING;
    gapYear->temp_avg[0] = SW_MISSING;
    gapYear->ppt[0] = SW_MISSING;
    gapYear->finalized = swFALSE;

    SW_VPD_init_run_mem(
        SW_Run.VegProdIn->veg_method,
        SW_Run.SiteIn->methodMaxDepthSoilTemperature,
        n_years,
        SW_Run.ModelIn->SW_SpinUp.duration,
        &SW_Run.VegProdSim,
        &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    SW_CTL_prepare_simulation(
        &SW_Domain, NULL, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    EXPECT_TRUE(gapYear->finalized);
    EXPECT_DOUBLE_EQ(gapYear->temp_max[0], prevYear->temp_max[lastDoy0]);
    EXPECT_DOUBLE_EQ(gapYear->temp_min[0], prevYear->temp_min[lastDoy0]);
    EXPECT_DOUBLE_EQ(gapYear->ppt[0], prevYear->ppt[lastDoy0]);

    SW_VPD_deconstruct(&SW_Run.VegProdSim);
}

// `veg_method` 1: missing weather that is not imputed stops the estimate
TEST_F(AllTestFixture, ControlPrepareVegLongEstMissingWeather) {
    const TimeInt n_years = SW_Run.ModelIn->endyr - SW_Run.ModelIn->startyr + 1;

    SW_Run.VegProdIn->veg_method = VEG_METHOD_LONG_EST;
    SW_Run.WeatherIn->generateWeatherMethod = wgHist;

    // A missing value in a finalized year (e.g., not imputed)
    SW_Run.RunIn.weathRunAllHist[1].ppt[99] = SW_MISSING;

    SW_VPD_init_run_mem(
        SW_Run.VegProdIn->veg_method,
        SW_Run.SiteIn->methodMaxDepthSoilTemperature,
        n_years,
        SW_Run.ModelIn->SW_SpinUp.duration,
        &SW_Run.VegProdSim,
        &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    SW_CTL_prepare_simulation(
        &SW_Domain, NULL, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    EXPECT_TRUE(LogInfo.stopRun);
    EXPECT_THAT(LogInfo.errorMsg, HasSubstr("weather of day 100 of year"));
    EXPECT_FALSE(SW_Domain.SW_ConstInfo.ModelSim.simPrepared);

    SW_VPD_deconstruct(&SW_Run.VegProdSim);
}

// `veg_method` 1: missing days after EndDoy stop the run before the spin-up
TEST_F(AllTestFixture, ControlPrepareVegLongEstMissingBlockB) {
    TimeInt doy;
    const TimeInt endDoy = 300;
    const TimeInt n_years = SW_Run.ModelIn->endyr - SW_Run.ModelIn->startyr + 1;
    const TimeInt lastYearIdx = n_years - 1;
    const TimeInt lastDoy = Time_get_lastdoy_y(SW_Run.ModelIn->endyr);

    SW_Run.VegProdIn->veg_method = VEG_METHOD_LONG_EST;
    SW_Domain.endend = endDoy;
    SW_Run.ModelIn->endend = endDoy;

    for (doy = endDoy; doy < lastDoy; doy++) {
        SW_Run.RunIn.weathRunAllHist[lastYearIdx].temp_max[doy] = SW_MISSING;
        SW_Run.RunIn.weathRunAllHist[lastYearIdx].temp_min[doy] = SW_MISSING;
        SW_Run.RunIn.weathRunAllHist[lastYearIdx].temp_avg[doy] = SW_MISSING;
        SW_Run.RunIn.weathRunAllHist[lastYearIdx].ppt[doy] = SW_MISSING;
    }

    SW_VPD_init_run_mem(
        SW_Run.VegProdIn->veg_method,
        SW_Run.SiteIn->methodMaxDepthSoilTemperature,
        n_years,
        SW_Run.ModelIn->SW_SpinUp.duration,
        &SW_Run.VegProdSim,
        &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    SW_CTL_prepare_simulation(
        &SW_Domain, NULL, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    EXPECT_TRUE(LogInfo.stopRun);
    EXPECT_THAT(LogInfo.errorMsg, HasSubstr("(after EndDoy) is missing"));
    EXPECT_THAT(LogInfo.errorMsg, HasSubstr("veg_method 1"));

    SW_VPD_deconstruct(&SW_Run.VegProdSim);
}

// `veg_method` 1: missing days before StartDoy are filled before the estimate
TEST_F(AllTestFixture, ControlPrepareVegLongEstFillsBlockA) {
    TimeInt doy;
    const TimeInt startDoy = 100;
    const TimeInt n_years = SW_Run.ModelIn->endyr - SW_Run.ModelIn->startyr + 1;
    SW_WEATHER_HIST *firstYear = &SW_Run.RunIn.weathRunAllHist[0];
    // First complete year (no spin-up year is the source)
    const SW_WEATHER_HIST *sourceYear = &SW_Run.RunIn.weathRunAllHist[1];

    SW_Run.VegProdIn->veg_method = VEG_METHOD_LONG_EST;
    SW_Domain.startstart = startDoy;
    SW_Run.ModelIn->startstart = startDoy;
    SW_Domain.SW_SpinUp.lastYear = 0;

    for (doy = 0; doy < startDoy - 1; doy++) {
        firstYear->temp_max[doy] = SW_MISSING;
        firstYear->temp_min[doy] = SW_MISSING;
        firstYear->temp_avg[doy] = SW_MISSING;
        firstYear->ppt[doy] = SW_MISSING;
    }

    SW_VPD_init_run_mem(
        SW_Run.VegProdIn->veg_method,
        SW_Run.SiteIn->methodMaxDepthSoilTemperature,
        n_years,
        SW_Run.ModelIn->SW_SpinUp.duration,
        &SW_Run.VegProdSim,
        &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    SW_CTL_prepare_simulation(
        &SW_Domain, NULL, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    // Same calendar dates have the same day of year in January and February
    for (doy = 0; doy < 59; doy++) {
        EXPECT_DOUBLE_EQ(firstYear->temp_max[doy], sourceYear->temp_max[doy])
            << "doy " << doy + 1;
        EXPECT_DOUBLE_EQ(firstYear->ppt[doy], sourceYear->ppt[doy])
            << "doy " << doy + 1;
    }

    SW_VPD_deconstruct(&SW_Run.VegProdSim);
}

#else
// `veg_method` 1 is not available with netCDF-based modes
TEST_F(AllTestFixture, ControlPrepareVegLongEstNotWithNC) {
    SW_Run.VegProdIn->veg_method = VEG_METHOD_LONG_EST;

    SW_CTL_prepare_simulation(
        &SW_Domain, NULL, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    EXPECT_TRUE(LogInfo.stopRun);
    EXPECT_THAT(LogInfo.errorMsg, HasSubstr("not available with netCDF"));
}
#endif
} // namespace
