#include "include/generic.h"             // for swTRUE, swFALSE, missing
#include "include/myMemory.h"            // for Str_Dup
#include "include/SW_Control.h"          // for SW_CTL_main, SW_CTL_run_spinup
#include "include/SW_datastructs.h"      // for N_WBCHECKS
#include "include/SW_Defines.h"          // for SHORT_WR, REL_HUMID_MAX
#include "include/SW_Files.h"            // for eSWRCp
#include "include/SW_Flow_lib_PET.h"     // for solar_radiation
#include "include/SW_Main_lib.h"         // for sw_fail_on_error
#include "include/SW_Markov.h"           // for SW_MKV_setup
#include "include/SW_Site.h"             // for SW_SIT_init_run, SW_SWRC_read
#include "include/SW_Sky.h"              // for SW_SKY_init_run
#include "include/SW_SoilWater.h"        // for SW_SWC_init_run
#include "include/SW_VegProd.h"          // for SW_VPD_init_run
#include "include/SW_Weather.h"          // for SW_WTH_finalize_yearly_weather
#include "include/Times.h"               // for Time_get_lastdoy_y
#include "tests/gtests/sw_testhelpers.h" // for WaterBalanceFixtureTest
#include "gtest/gtest.h"                 // for Message, EXPECT_EQ, TEST_F
#include <math.h>                        // for fabs
#include <stdio.h>                       // for snprintf
#include <stdlib.h>                      // for free

namespace {
/* Test daily water balance and water cycling:

     i) Call function 'SW_CTL_main' which calls 'SW_CTL_run_current_year' for
   each year which calls 'SW_SWC_water_flow' for each day

    ii) Summarize checks added to debugging code of 'SW_SWC_water_flow' (which
   is compiled if flag 'SWDEBUG' is defined)

   Only 'WaterBalanceExample1' simulates all example years (1980-2010) to check
   water balance across many years and conditions; the other tests simulate
   only as many years as they need (see `swtest_nYearsShort`) because
   all example years are slow with sanitizers.
*/

/* In nc mode, the daily simulation takes the weather of each year from the
   template run (`SW_Run_Template`) and not from `SW_Run`: copy the weather
   that a test prepared in `SW_Run`; otherwise, nothing to do */
void copyWeatherToTemplate(
    SW_RUN *templateRun, const SW_RUN *testRun, TimeInt n_years
) {
#if defined(SWNETCDF)
    TimeInt i;

    for (i = 0; i < n_years; i++) {
        templateRun->RunIn.weathRunAllHist[i] =
            testRun->RunIn.weathRunAllHist[i];
    }
#else
    (void) templateRun;
    (void) testRun;
    (void) n_years;
#endif
}

// default run == 'testing' example1 (all example years)
TEST_F(WaterBalanceFixtureTest, WaterBalanceExample1) {
    int i;
    const TimeInt n_years = SW_Run.ModelIn->endyr - SW_Run.ModelIn->startyr + 1;

    SW_VPD_init_run_mem(
        SW_Run.VegProdIn->veg_method,
        SW_Run.SiteIn->methodMaxDepthSoilTemperature,
        n_years,
        SW_Run.ModelIn->SW_SpinUp.duration,
        &SW_Run.VegProdSim,
        &LogInfo
    );

    SW_CTL_prepare_simulation(
        &SW_Domain, NULL, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    // Run the simulation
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

    // Collect and output from daily checks
    for (i = 0; i < N_WBCHECKS; i++) {
        EXPECT_EQ(0, SW_Run.SoilWatSim.wbError[i])
            << "Water balance error in test " << i << ": "
            << SW_Run.SoilWatSim.wbErrorNames[i];
    }

    SW_VPD_deconstruct(&SW_Run.VegProdSim);
}

TEST_F(WaterBalanceFixtureTest, WaterBalanceWithSoilTemperature) {
    int i;
    // Shorten simulation period
    const TimeInt n_years =
        swtest_shorten_simulation(&SW_Domain, swtest_nYearsShort);

    // Turn on soil temperature simulations
    SW_Run.SiteIn->use_soil_temp = swTRUE;

    SW_VPD_init_run_mem(
        SW_Run.VegProdIn->veg_method,
        SW_Run.SiteIn->methodMaxDepthSoilTemperature,
        n_years,
        SW_Run.ModelIn->SW_SpinUp.duration,
        &SW_Run.VegProdSim,
        &LogInfo
    );

    SW_CTL_prepare_simulation(
        &SW_Domain, NULL, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    // Run the simulation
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

    // Collect and output from daily checks
    for (i = 0; i < N_WBCHECKS; i++) {
        EXPECT_EQ(0, SW_Run.SoilWatSim.wbError[i])
            << "Water balance error in test " << i << ": "
            << SW_Run.SoilWatSim.wbErrorNames[i];
    }

    SW_VPD_deconstruct(&SW_Run.VegProdSim);
}

TEST_F(
    WaterBalanceFixtureTest, WaterBalanceWithDynamicSoilTemperatureBoundary
) {
    int i;
    // Short windows of running means; the full-window update of a running
    // mean requires at least two years more than the window length
    const TimeInt nYearsDynamicShort = 2;
    const TimeInt nYearsDynamicLong = 3;
    const TimeInt n_years =
        swtest_shorten_simulation(&SW_Domain, nYearsDynamicLong + 2);

    // Turn on soil temperature simulations
    SW_Run.SiteIn->use_soil_temp = swTRUE;

    // Turn on dynamic soil temperature boundary condition
    SW_Run.SiteIn->methodMaxDepthSoilTemperature = 1;
    SW_Run.VegProdIn->nYearsDynamicShort = nYearsDynamicShort;
    SW_Run.VegProdIn->nYearsDynamicLong = nYearsDynamicLong;

    // Initialize variables for dynamic boundary
    SW_VPD_init_run_mem(
        SW_Run.VegProdIn->veg_method,
        SW_Run.SiteIn->methodMaxDepthSoilTemperature,
        n_years,
        SW_Run.ModelIn->SW_SpinUp.duration,
        &SW_Run.VegProdSim,
        &LogInfo
    );

    SW_CTL_prepare_simulation(
        &SW_Domain, NULL, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    // Run the simulation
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

    // Collect and output from daily checks
    for (i = 0; i < N_WBCHECKS; i++) {
        EXPECT_EQ(0, SW_Run.SoilWatSim.wbError[i])
            << "Water balance error in test " << i << ": "
            << SW_Run.SoilWatSim.wbErrorNames[i];
    }

    SW_VPD_deconstruct(&SW_Run.VegProdSim);
}

TEST_F(WaterBalanceFixtureTest, WaterBalanceWithPondedWaterRunonRunoff) {
    int i;
    // Shorten simulation period
    const TimeInt n_years =
        swtest_shorten_simulation(&SW_Domain, swtest_nYearsShort);

    // Turn on impermeability of first soil layer, runon, and runoff
    SW_Run.RunIn.SoilRunIn.impermeability[0] = 0.95;
    SW_Run.SiteIn->percentRunoff = 0.5;
    SW_Run.SiteIn->percentRunon = 1.25;

    SW_VPD_init_run_mem(
        SW_Run.VegProdIn->veg_method,
        SW_Run.SiteIn->methodMaxDepthSoilTemperature,
        n_years,
        SW_Run.ModelIn->SW_SpinUp.duration,
        &SW_Run.VegProdSim,
        &LogInfo
    );

    SW_CTL_prepare_simulation(
        &SW_Domain, NULL, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    // Run the simulation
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

    // Collect and output from daily checks
    for (i = 0; i < N_WBCHECKS; i++) {
        EXPECT_EQ(0, SW_Run.SoilWatSim.wbError[i])
            << "Water balance error in test " << i << ": "
            << SW_Run.SoilWatSim.wbErrorNames[i];
    }

    SW_VPD_deconstruct(&SW_Run.VegProdSim);
}

TEST_F(WaterBalanceFixtureTest, WaterBalanceWithWeatherGeneratorOnly) {
#if defined(SW_WEEKDAYS) && SW_WEEKDAYS == PENTAD
    GTEST_SKIP() << "No example weather generator inputs with pentad weeks";
#endif

    int i;
    // Shorten simulation period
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

    // Turn on Markov weather generator (and turn off use of historical weather)
    SW_Run.WeatherIn->generateWeatherMethod = wgMKV;
    SW_Run.WeatherIn->use_weathergenerator_only = swTRUE;

    // Read Markov weather generator input files (they are not normally read)
    SW_MKV_setup(
        &SW_Run.MarkovIn,
        SW_Run.WeatherIn->rng_seed,
        SW_Run.WeatherIn->generateWeatherMethod,
        SW_Domain.SW_PathInputs.txtInFiles,
        &LogInfo
    );
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    // Point to nonexisting weather data
    (void) snprintf(
        SW_Run.WeatherIn->name_prefix,
        sizeof SW_Run.WeatherIn->name_prefix,
        "%s",
        "Input/data_weather_nonexisting/weath"
    );

    // Prepare weather data
    SW_WTH_read(
        SW_Run.WeatherIn,
        &SW_Run.RunIn.weathRunAllHist,
        &SW_Run.RunIn.SkyRunIn,
        SW_Run.ModelIn,
        SW_Run.RunIn.ModelRunIn.elevation,
        swTRUE,
        SW_Domain.SW_ConstInfo.ModelSim.cum_monthdays,
        SW_Domain.SW_ConstInfo.ModelSim.days_in_month,
        &LogInfo
    );
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    SW_WTH_finalize_yearly_weather(
        &SW_Run.MarkovIn,
        SW_Run.WeatherIn,
        SW_Run.RunIn.weathRunAllHist,
        &SW_Run.WeatherSim,
        SW_Domain.SW_ConstInfo.ModelSim.cum_monthdays,
        SW_Domain.SW_ConstInfo.ModelSim.days_in_month,
        SW_Run.ModelIn->startyr,
        n_years,
        template_SW_Domain.startstart,
        SW_Domain.endend,
        SW_Domain.startyr,
        SW_Domain.endyr,
        SW_Run.WeatherSim.trivialScaling,
        &LogInfo
    );
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    SW_CTL_prepare_simulation(
        &SW_Domain, NULL, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    // Run the simulation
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

    // Collect and output from daily checks
    for (i = 0; i < N_WBCHECKS; i++) {
        EXPECT_EQ(0, SW_Run.SoilWatSim.wbError[i])
            << "Water balance error in test " << i << ": "
            << SW_Run.SoilWatSim.wbErrorNames[i];
    }

    SW_VPD_deconstruct(&SW_Run.VegProdSim);
}

TEST_F(
    WaterBalanceFixtureTest,
    WaterBalanceWithWeatherGeneratorForSomeMissingValues
) {
#if defined(SW_WEEKDAYS) && SW_WEEKDAYS == PENTAD
    GTEST_SKIP() << "No example weather generator inputs with pentad weeks";
#endif

    int i;
    // Shorten simulation period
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

    // Turn on Markov weather generator
    SW_Run.WeatherIn->generateWeatherMethod = wgMKV;

    // Point to partial weather data
    (void) snprintf(
        SW_Run.WeatherIn->name_prefix,
        sizeof SW_Run.WeatherIn->name_prefix,
        "%s",
        "Input/data_weather_missing/weath"
    );

    // Read Markov weather generator input files (they are not normally read)
    SW_MKV_setup(
        &SW_Run.MarkovIn,
        SW_Run.WeatherIn->rng_seed,
        SW_Run.WeatherIn->generateWeatherMethod,
        SW_Domain.SW_PathInputs.txtInFiles,
        &LogInfo
    );
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    // Prepare weather data
    SW_WTH_read(
        SW_Run.WeatherIn,
        &SW_Run.RunIn.weathRunAllHist,
        &SW_Run.RunIn.SkyRunIn,
        SW_Run.ModelIn,
        SW_Run.RunIn.ModelRunIn.elevation,
        swTRUE,
        SW_Domain.SW_ConstInfo.ModelSim.cum_monthdays,
        SW_Domain.SW_ConstInfo.ModelSim.days_in_month,
        &LogInfo
    );
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    SW_WTH_finalize_yearly_weather(
        &SW_Run.MarkovIn,
        SW_Run.WeatherIn,
        SW_Run.RunIn.weathRunAllHist,
        &SW_Run.WeatherSim,
        SW_Domain.SW_ConstInfo.ModelSim.cum_monthdays,
        SW_Domain.SW_ConstInfo.ModelSim.days_in_month,
        SW_Run.ModelIn->startyr,
        n_years,
        template_SW_Domain.startstart,
        SW_Domain.endend,
        SW_Domain.startyr,
        SW_Domain.endyr,
        SW_Run.WeatherSim.trivialScaling,
        &LogInfo
    );
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    SW_CTL_prepare_simulation(
        &SW_Domain, NULL, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    // Run the simulation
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

    // Collect and output from daily checks
    for (i = 0; i < N_WBCHECKS; i++) {
        EXPECT_EQ(0, SW_Run.SoilWatSim.wbError[i])
            << "Water balance error in test " << i << ": "
            << SW_Run.SoilWatSim.wbErrorNames[i];
    }

    SW_VPD_deconstruct(&SW_Run.VegProdSim);
}

TEST_F(WaterBalanceFixtureTest, WaterBalanceWithHighGravelVolume) {
    int i;
    LyrIndex s;
    // Shorten simulation period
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

    // Set high gravel volume in all soil layers
    ForEachSoilLayer(s, SW_Run.RunIn.SiteRunIn.n_layers) {
        SW_Run.RunIn.SoilRunIn.fractionVolBulk_gravel[s] = 0.99;
    }

    // Re-calculate soils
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
    SW_SWC_init_run(
        &SW_Run.SoilWatSim,
        &SW_Run.SiteSim,
        &SW_Run.WeatherSim.temp_snow,
        &SW_Run.WeatherSim.snow_age,
        SW_Run.RunIn.SiteRunIn.n_layers
    );
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    SW_CTL_prepare_simulation(
        &SW_Domain, NULL, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    // Run the simulation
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

    // Collect and output from daily checks
    for (i = 0; i < N_WBCHECKS; i++) {
        EXPECT_EQ(0, SW_Run.SoilWatSim.wbError[i])
            << "Water balance error in test " << i << ": "
            << SW_Run.SoilWatSim.wbErrorNames[i];
    }

    SW_VPD_deconstruct(&SW_Run.VegProdSim);
}

TEST_F(WaterBalanceFixtureTest, WaterBalanceWithOneSoilLayer) {
    int i;
    // Shorten simulation period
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

    SW_Run.RunIn.SiteRunIn.n_layers = 1;

    // Setup one soil layer
    create_test_soillayers(
        1,
        SW_Run.VegProdIn,
        &SW_Run.VegProdSim,
        SW_Run.SiteIn,
        &SW_Run.RunIn.SiteRunIn,
        &SW_Run.SiteSim,
        &SW_Run.RunIn.SoilRunIn,
        &LogInfo
    );
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    // Initialize `swcBulk` based on new soil layers
    SW_SWC_init_run(
        &SW_Run.SoilWatSim,
        &SW_Run.SiteSim,
        &SW_Run.WeatherSim.temp_snow,
        &SW_Run.WeatherSim.snow_age,
        1
    );

    SW_CTL_prepare_simulation(
        &SW_Domain, NULL, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    // Run the simulation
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

    // Collect and output from daily checks
    for (i = 0; i < N_WBCHECKS; i++) {
        EXPECT_EQ(0, SW_Run.SoilWatSim.wbError[i])
            << "Water balance error in test " << i << ": "
            << SW_Run.SoilWatSim.wbErrorNames[i];
    }

    SW_VPD_deconstruct(&SW_Run.VegProdSim);
}

TEST_F(WaterBalanceFixtureTest, WaterBalanceWithMaxSoilLayers) {
    int i;
    // Shorten simulation period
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

    SW_Run.RunIn.SiteRunIn.n_layers = MAX_LAYERS;

    // Setup maximum number of soil layers
    create_test_soillayers(
        MAX_LAYERS,
        SW_Run.VegProdIn,
        &SW_Run.VegProdSim,
        SW_Run.SiteIn,
        &SW_Run.RunIn.SiteRunIn,
        &SW_Run.SiteSim,
        &SW_Run.RunIn.SoilRunIn,
        &LogInfo
    );
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    // Initialize `swcBulk` based on new soil layers
    SW_SWC_init_run(
        &SW_Run.SoilWatSim,
        &SW_Run.SiteSim,
        &SW_Run.WeatherSim.temp_snow,
        &SW_Run.WeatherSim.snow_age,
        SW_Run.RunIn.SiteRunIn.n_layers
    );

    SW_CTL_prepare_simulation(
        &SW_Domain, NULL, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    // Run the simulation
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

    // Collect and output from daily checks
    for (i = 0; i < N_WBCHECKS; i++) {
        EXPECT_EQ(0, SW_Run.SoilWatSim.wbError[i])
            << "Water balance error in test " << i << ": "
            << SW_Run.SoilWatSim.wbErrorNames[i];
    }

    SW_VPD_deconstruct(&SW_Run.VegProdSim);
}

TEST_F(WaterBalanceFixtureTest, WaterBalanceWithVegetationFromClimate1) {
#if defined(SWNETCDF)
    GTEST_SKIP() << "veg_method 1 is not available with netCDF-based modes";
#endif

    int i;
    // Shorten simulation period
    const TimeInt n_years =
        swtest_shorten_simulation(&SW_Domain, swtest_nYearsShort);

    // Select method to estimate vegetation from long-term climate
    SW_Run.VegProdIn->veg_method = VEG_METHOD_LONG_EST;

    // Re-calculate vegetation
    SW_VPD_init_run_mem(
        SW_Run.VegProdIn->veg_method,
        SW_Run.SiteIn->methodMaxDepthSoilTemperature,
        n_years,
        SW_Run.ModelIn->SW_SpinUp.duration,
        &SW_Run.VegProdSim,
        &LogInfo
    );

    SW_CTL_prepare_simulation(
        &SW_Domain, NULL, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    // Run the simulation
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

    // Collect and output from daily checks
    for (i = 0; i < N_WBCHECKS; i++) {
        EXPECT_EQ(0, SW_Run.SoilWatSim.wbError[i])
            << "Water balance error in test " << i << ": "
            << SW_Run.SoilWatSim.wbErrorNames[i];
    }

    SW_VPD_deconstruct(&SW_Run.VegProdSim);
}

TEST_F(WaterBalanceFixtureTest, WaterBalanceWithVegetationFromClimate2) {
    int i;
    double *tempVals = NULL;
    // Short windows of running means; the full-window update of a running
    // mean requires at least two years more than the window length
    const TimeInt nYearsDynamicShort = 2;
    const TimeInt nYearsDynamicLong = 3;
    const TimeInt n_years =
        swtest_shorten_simulation(&SW_Domain, nYearsDynamicLong + 2);

    // Select method to estimate vegetation dynamically
    // from short-term and long-term climate
    SW_Run.VegProdIn->veg_method = VEG_METHOD_DYN_EST;
    SW_Run.VegProdIn->nYearsDynamicShort = nYearsDynamicShort;
    SW_Run.VegProdIn->nYearsDynamicLong = nYearsDynamicLong;

    // Turn on spinup simulation (including spinup of dynamic vegetation)
    // (see WaterBalanceFixtureTest.WaterBalanceWithSpinup)
    SW_Run.ModelIn->SW_SpinUp.spinup = swTRUE;
    // Set spinup variables (scope must not exceed number of simulation years)
    SW_Run.ModelIn->SW_SpinUp.mode = 1;
    SW_Run.ModelIn->SW_SpinUp.duration = 5;
    SW_Run.ModelIn->SW_SpinUp.scope = 3;

    SW_VPD_init_run_mem(
        SW_Run.VegProdIn->veg_method,
        SW_Run.SiteIn->methodMaxDepthSoilTemperature,
        n_years,
        SW_Run.ModelIn->SW_SpinUp.duration,
        &SW_Run.VegProdSim,
        &LogInfo
    );
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    // Re-calculate vegetation (accounting for spinup)

    SW_CTL_prepare_simulation(
        &SW_Domain, NULL, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    // Run the spinup & deactivate
    SW_CTL_run_spinup(
        &SW_Domain, tempVals, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    SW_Domain.SW_ConstInfo.ModelSim.yearIdxSpinSim = -1;
    SW_Domain.SW_ConstInfo.ModelSim.yearIdx = 0;
    SW_Domain.SW_ConstInfo.ModelSim.doOutput = swFALSE;

    // Run the simulation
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

    // Collect and output from daily checks
    for (i = 0; i < N_WBCHECKS; i++) {
        EXPECT_EQ(0, SW_Run.SoilWatSim.wbError[i])
            << "Water balance error in test " << i << ": "
            << SW_Run.SoilWatSim.wbErrorNames[i];
    }

    SW_VPD_deconstruct(&SW_Run.VegProdSim);
}

TEST_F(WaterBalanceFixtureTest, WaterBalanceWithOrganicMatter) {
    unsigned int i;
    // Shorten simulation period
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

    // Set PTF (Cosby1984AndOthers handles OM only up to 8%)
    (void) snprintf(
        SW_Run.SiteIn->site_ptf_name,
        sizeof SW_Run.SiteIn->site_ptf_name,
        "%s",
        "Cosby1984"
    );
    SW_Run.SiteIn->site_ptf_type = encode_str2ptf(SW_Run.SiteIn->site_ptf_name);
    SW_Run.SiteSim.site_has_swrcpMineralSoil = swFALSE;
    SW_Run.SiteIn->inputsProvideSWRCp = swFALSE;

    // Set organic matter > 0
    SW_Run.RunIn.SoilRunIn.fractionWeight_om[0] = 1.;
    for (i = 1; i < SW_Run.RunIn.SiteRunIn.n_layers; i++) {
        SW_Run.RunIn.SoilRunIn.fractionWeight_om[i] = 0.5;
    }

    // Update soils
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
    SW_SWC_init_run(
        &SW_Run.SoilWatSim,
        &SW_Run.SiteSim,
        &SW_Run.WeatherSim.temp_snow,
        &SW_Run.WeatherSim.snow_age,
        SW_Run.RunIn.SiteRunIn.n_layers
    );
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    SW_CTL_prepare_simulation(
        &SW_Domain, NULL, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    // Run the simulation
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

    // Collect and output from daily checks
    for (i = 0; i < N_WBCHECKS; i++) {
        EXPECT_EQ(0, SW_Run.SoilWatSim.wbError[i])
            << "Water balance error in test " << i << ": "
            << SW_Run.SoilWatSim.wbErrorNames[i];
    }

    SW_VPD_deconstruct(&SW_Run.VegProdSim);
}

TEST_F(WaterBalanceFixtureTest, WaterBalanceWithSWRCvanGenuchten1980) {
    int i;
    // Shorten simulation period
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

    // Set SWRC and PTF (and SWRC parameter input filename)
    (void) snprintf(
        SW_Run.SiteIn->site_swrc_name,
        sizeof SW_Run.SiteIn->site_swrc_name,
        "%s",
        "vanGenuchten1980"
    );
    SW_Run.SiteIn->site_swrc_type =
        encode_str2swrc(SW_Run.SiteIn->site_swrc_name, &LogInfo);
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error
    (void) snprintf(
        SW_Run.SiteIn->site_ptf_name,
        sizeof SW_Run.SiteIn->site_ptf_name,
        "%s",
        "Rosetta3"
    );
    SW_Run.SiteIn->site_ptf_type = encode_str2ptf(SW_Run.SiteIn->site_ptf_name);
    SW_Run.SiteSim.site_has_swrcpMineralSoil = swFALSE;
    SW_Run.SiteIn->inputsProvideSWRCp = swTRUE;

    free(SW_Domain.SW_PathInputs.txtInFiles[eSWRCp]);
    SW_Domain.SW_PathInputs.txtInFiles[eSWRCp] =
        Str_Dup("Input/swrc_params_vanGenuchten1980.in", &LogInfo);
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    // Read SWRC parameter input file (which is not read by default)
    SW_SWRC_read(
        &SW_Run.SiteSim,
        SW_Run.RunIn.SiteRunIn.n_layers,
        SW_Domain.SW_PathInputs.txtInFiles,
        SW_Run.SiteIn->inputsProvideSWRCp,
        SW_Run.RunIn.SoilRunIn.swrcpMineralSoil,
        SW_Run.SiteIn->swrcpOM,
        &LogInfo
    );
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    // Update soils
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
    SW_SWC_init_run(
        &SW_Run.SoilWatSim,
        &SW_Run.SiteSim,
        &SW_Run.WeatherSim.temp_snow,
        &SW_Run.WeatherSim.snow_age,
        SW_Run.RunIn.SiteRunIn.n_layers
    );
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    SW_CTL_prepare_simulation(
        &SW_Domain, NULL, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    // Run the simulation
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

    // Collect and output from daily checks
    for (i = 0; i < N_WBCHECKS; i++) {
        EXPECT_EQ(0, SW_Run.SoilWatSim.wbError[i])
            << "Water balance error in test " << i << ": "
            << SW_Run.SoilWatSim.wbErrorNames[i];
    }

    SW_VPD_deconstruct(&SW_Run.VegProdSim);
}

TEST_F(WaterBalanceFixtureTest, WaterBalanceWithSWRCFXW) {
    unsigned int i;
    // Shorten simulation period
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

    // Set SWRC and PTF (and SWRC parameter input filename)
    (void) snprintf(
        SW_Run.SiteIn->site_swrc_name,
        sizeof SW_Run.SiteIn->site_swrc_name,
        "%s",
        "FXW"
    );
    SW_Run.SiteIn->site_swrc_type =
        encode_str2swrc(SW_Run.SiteIn->site_swrc_name, &LogInfo);
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error
    (void) snprintf(
        SW_Run.SiteIn->site_ptf_name,
        sizeof SW_Run.SiteIn->site_ptf_name,
        "%s",
        "neuroFX2021"
    );
    SW_Run.SiteIn->site_ptf_type = encode_str2ptf(SW_Run.SiteIn->site_ptf_name);
    SW_Run.SiteSim.site_has_swrcpMineralSoil = swFALSE;
    SW_Run.SiteIn->inputsProvideSWRCp = swTRUE;

    free(SW_Domain.SW_PathInputs.txtInFiles[eSWRCp]);
    SW_Domain.SW_PathInputs.txtInFiles[eSWRCp] =
        Str_Dup("Input/swrc_params_FXW.in", &LogInfo);
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    // Read SWRC parameter input file (which is not read by default)
    SW_SWRC_read(
        &SW_Run.SiteSim,
        SW_Run.RunIn.SiteRunIn.n_layers,
        SW_Domain.SW_PathInputs.txtInFiles,
        SW_Run.SiteIn->inputsProvideSWRCp,
        SW_Run.RunIn.SoilRunIn.swrcpMineralSoil,
        SW_Run.SiteIn->swrcpOM,
        &LogInfo
    );
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    // FXW doesn't yet handle organic matter:
    // not all values for organic SWRC parameters have been determined
    // (see "tests/example/Input/swrc_params_FXW.in")
    for (i = 0; i < SW_Run.RunIn.SiteRunIn.n_layers; i++) {
        SW_Run.RunIn.SoilRunIn.fractionWeight_om[i] = 0.;
    }

    // Update soils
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
    SW_SWC_init_run(
        &SW_Run.SoilWatSim,
        &SW_Run.SiteSim,
        &SW_Run.WeatherSim.temp_snow,
        &SW_Run.WeatherSim.snow_age,
        SW_Run.RunIn.SiteRunIn.n_layers
    );
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    SW_CTL_prepare_simulation(
        &SW_Domain, NULL, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    // Run the simulation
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

    // Collect and output from daily checks
    for (i = 0; i < N_WBCHECKS; i++) {
        EXPECT_EQ(0, SW_Run.SoilWatSim.wbError[i])
            << "Water balance error in test " << i << ": "
            << SW_Run.SoilWatSim.wbErrorNames[i];
    }

    SW_VPD_deconstruct(&SW_Run.VegProdSim);
}

TEST_F(WaterBalanceFixtureTest, WaterBalanceWithDaymet) {
    int i;

    TimeInt n_years;


    // Point to Daymet weather data
    (void) snprintf(
        SW_Run.WeatherIn->name_prefix,
        sizeof SW_Run.WeatherIn->name_prefix,
        "%s",
        "Input/data_weather_daymet/weath"
    );

    // Adjust simulation years: we have 2 years of Daymet inputs
    swtest_set_simulation_years(&SW_Domain, 1980, 1981);
    n_years = SW_Run.ModelIn->endyr - SW_Run.ModelIn->startyr + 1;

    SW_VPD_init_run_mem(
        SW_Run.VegProdIn->veg_method,
        SW_Run.SiteIn->methodMaxDepthSoilTemperature,
        n_years,
        SW_Run.ModelIn->SW_SpinUp.duration,
        &SW_Run.VegProdSim,
        &LogInfo
    );

    // Describe daily Daymet inputs
    SW_Run.WeatherIn->use_cloudCoverMonthly = swFALSE;
    SW_Run.WeatherIn->use_windSpeedMonthly = swTRUE;
    SW_Run.WeatherIn->use_humidityMonthly = swFALSE;

    SW_Run.WeatherIn->dailyInputIndices[TEMP_MAX] = 0;
    SW_Run.WeatherIn->dailyInputIndices[TEMP_MIN] = 1;
    SW_Run.WeatherIn->dailyInputIndices[PPT] = 2;
    SW_Run.WeatherIn->dailyInputIndices[CLOUD_COV] = 0;
    SW_Run.WeatherIn->dailyInputIndices[WIND_SPEED] = 0;
    SW_Run.WeatherIn->dailyInputIndices[WIND_EAST] = 0;
    SW_Run.WeatherIn->dailyInputIndices[WIND_NORTH] = 0;
    SW_Run.WeatherIn->dailyInputIndices[REL_HUMID] = 0;
    SW_Run.WeatherIn->dailyInputIndices[REL_HUMID_MAX] = 0;
    SW_Run.WeatherIn->dailyInputIndices[REL_HUMID_MIN] = 0;
    SW_Run.WeatherIn->dailyInputIndices[SPEC_HUMID] = 0;
    SW_Run.WeatherIn->dailyInputIndices[TEMP_DEWPOINT] = 0;
    SW_Run.WeatherIn->dailyInputIndices[ACTUAL_VP] = 3;
    SW_Run.WeatherIn->dailyInputIndices[SHORT_WR] = 4;

    SW_Run.WeatherIn->dailyInputFlags[TEMP_MAX] = swTRUE;
    SW_Run.WeatherIn->dailyInputFlags[TEMP_MIN] = swTRUE;
    SW_Run.WeatherIn->dailyInputFlags[PPT] = swTRUE;
    SW_Run.WeatherIn->dailyInputFlags[CLOUD_COV] = swFALSE;
    SW_Run.WeatherIn->dailyInputFlags[WIND_SPEED] = swFALSE;
    SW_Run.WeatherIn->dailyInputFlags[WIND_EAST] = swFALSE;
    SW_Run.WeatherIn->dailyInputFlags[WIND_NORTH] = swFALSE;
    SW_Run.WeatherIn->dailyInputFlags[REL_HUMID] = swFALSE;
    SW_Run.WeatherIn->dailyInputFlags[REL_HUMID_MAX] = swFALSE;
    SW_Run.WeatherIn->dailyInputFlags[REL_HUMID_MIN] = swFALSE;
    SW_Run.WeatherIn->dailyInputFlags[SPEC_HUMID] = swFALSE;
    SW_Run.WeatherIn->dailyInputFlags[TEMP_DEWPOINT] = swFALSE;
    SW_Run.WeatherIn->dailyInputFlags[ACTUAL_VP] = swTRUE;
    SW_Run.WeatherIn->dailyInputFlags[SHORT_WR] = swTRUE;

    SW_Run.WeatherIn->n_input_forcings = 5;
    // Daymet rsds is flux density over daylight period
    SW_Run.WeatherIn->desc_rsds = 2;

    // Request weather input fixes
    SW_Run.WeatherIn->fixWeatherData[idFixMAXRSDS] = swTRUE;

    // Prepare weather data
    SW_WTH_read(
        SW_Run.WeatherIn,
        &SW_Run.RunIn.weathRunAllHist,
        &SW_Run.RunIn.SkyRunIn,
        SW_Run.ModelIn,
        SW_Run.RunIn.ModelRunIn.elevation,
        swTRUE,
        SW_Domain.SW_ConstInfo.ModelSim.cum_monthdays,
        SW_Domain.SW_ConstInfo.ModelSim.days_in_month,
        &LogInfo
    );
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    SW_WTH_finalize_yearly_weather(
        &SW_Run.MarkovIn,
        SW_Run.WeatherIn,
        SW_Run.RunIn.weathRunAllHist,
        &SW_Run.WeatherSim,
        SW_Domain.SW_ConstInfo.ModelSim.cum_monthdays,
        SW_Domain.SW_ConstInfo.ModelSim.days_in_month,
        SW_Run.ModelIn->startyr,
        n_years,
        template_SW_Domain.startstart,
        SW_Domain.endend,
        SW_Domain.startyr,
        SW_Domain.endyr,
        SW_Run.WeatherSim.trivialScaling,
        &LogInfo
    );
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    copyWeatherToTemplate(&SW_Run_Template, &SW_Run, n_years);

    SW_Domain.SW_ConstInfo.ModelSim.doOutput = swFALSE;
    SW_CTL_prepare_simulation(
        &SW_Domain, NULL, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    // Run the simulation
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

    // Collect and output from daily checks
    for (i = 0; i < N_WBCHECKS; i++) {
        EXPECT_EQ(0, SW_Run.SoilWatSim.wbError[i])
            << "Water balance error in test " << i << ": "
            << SW_Run.SoilWatSim.wbErrorNames[i];
    }

    SW_VPD_deconstruct(&SW_Run.VegProdSim);
}

TEST_F(WaterBalanceFixtureTest, WaterBalanceWithDaymetMonthlyCloudCover) {
    // Daily shortwave radiation (Daymet: available on every day) overrides
    // mean monthly cloud cover: cloud cover is derived from radiation
    int i;

    TimeInt n_years;
    TimeInt lastDoy;
    double cloudCoverInterpolated;
    double cloudCoverDerived = SW_MISSING;
    double H_oh;
    double H_ot;
    double H_gh;
    double H_gt;


    // Point to Daymet weather data
    (void) snprintf(
        SW_Run.WeatherIn->name_prefix,
        sizeof SW_Run.WeatherIn->name_prefix,
        "%s",
        "Input/data_weather_daymet/weath"
    );

    // Adjust simulation years: we have 2 years of Daymet inputs
    swtest_set_simulation_years(&SW_Domain, 1980, 1981);
    n_years = SW_Run.ModelIn->endyr - SW_Run.ModelIn->startyr + 1;

    SW_VPD_init_run_mem(
        SW_Run.VegProdIn->veg_method,
        SW_Run.SiteIn->methodMaxDepthSoilTemperature,
        n_years,
        SW_Run.ModelIn->SW_SpinUp.duration,
        &SW_Run.VegProdSim,
        &LogInfo
    );

    // Describe daily Daymet inputs with mean monthly cloud cover
    SW_Run.WeatherIn->use_cloudCoverMonthly = swTRUE;
    SW_Run.WeatherIn->use_windSpeedMonthly = swTRUE;
    SW_Run.WeatherIn->use_humidityMonthly = swFALSE;
    SW_Run.WeatherIn->use_shortWaveRadMonthly = swFALSE;

    for (i = 0; i < MAX_INPUT_COLUMNS; i++) {
        SW_Run.WeatherIn->dailyInputIndices[i] = 0;
        SW_Run.WeatherIn->dailyInputFlags[i] = swFALSE;
    }

    SW_Run.WeatherIn->dailyInputIndices[TEMP_MAX] = 0;
    SW_Run.WeatherIn->dailyInputIndices[TEMP_MIN] = 1;
    SW_Run.WeatherIn->dailyInputIndices[PPT] = 2;
    SW_Run.WeatherIn->dailyInputIndices[ACTUAL_VP] = 3;
    SW_Run.WeatherIn->dailyInputIndices[SHORT_WR] = 4;

    SW_Run.WeatherIn->dailyInputFlags[TEMP_MAX] = swTRUE;
    SW_Run.WeatherIn->dailyInputFlags[TEMP_MIN] = swTRUE;
    SW_Run.WeatherIn->dailyInputFlags[PPT] = swTRUE;
    SW_Run.WeatherIn->dailyInputFlags[ACTUAL_VP] = swTRUE;
    SW_Run.WeatherIn->dailyInputFlags[SHORT_WR] = swTRUE;

    SW_Run.WeatherIn->n_input_forcings = 5;
    // Daymet rsds is flux density over daylight period
    SW_Run.WeatherIn->desc_rsds = 2;

    // Request weather input fixes
    SW_Run.WeatherIn->fixWeatherData[idFixMAXRSDS] = swTRUE;

    // Combination of inputs produces a warning
    SW_WTH_check_cloudCover_shortWaveRad(SW_Run.WeatherIn, &LogInfo);
    EXPECT_EQ(LogInfo.numWarnings, 1);
    sw_init_logs(NULL, &LogInfo);

    // Prepare weather data
    SW_WTH_read(
        SW_Run.WeatherIn,
        &SW_Run.RunIn.weathRunAllHist,
        &SW_Run.RunIn.SkyRunIn,
        SW_Run.ModelIn,
        SW_Run.RunIn.ModelRunIn.elevation,
        swTRUE,
        SW_Domain.SW_ConstInfo.ModelSim.cum_monthdays,
        SW_Domain.SW_ConstInfo.ModelSim.days_in_month,
        &LogInfo
    );
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    SW_WTH_finalize_yearly_weather(
        &SW_Run.MarkovIn,
        SW_Run.WeatherIn,
        SW_Run.RunIn.weathRunAllHist,
        &SW_Run.WeatherSim,
        SW_Domain.SW_ConstInfo.ModelSim.cum_monthdays,
        SW_Domain.SW_ConstInfo.ModelSim.days_in_month,
        SW_Run.ModelIn->startyr,
        n_years,
        template_SW_Domain.startstart,
        SW_Domain.endend,
        SW_Domain.startyr,
        SW_Domain.endyr,
        SW_Run.WeatherSim.trivialScaling,
        &LogInfo
    );
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    copyWeatherToTemplate(&SW_Run_Template, &SW_Run, n_years);

    // Daily weather holds interpolated mean monthly cloud cover
    lastDoy = Time_get_lastdoy_y(SW_Run.ModelIn->endyr);
    cloudCoverInterpolated =
        SW_Run.RunIn.weathRunAllHist[n_years - 1].cloudcov_daily[lastDoy - 1];
    ASSERT_FALSE(missing(cloudCoverInterpolated));
    ASSERT_FALSE(missing(
        SW_Run.RunIn.weathRunAllHist[n_years - 1].shortWaveRad[lastDoy - 1]
    ));

    SW_Domain.SW_ConstInfo.ModelSim.doOutput = swFALSE;
    SW_CTL_prepare_simulation(
        &SW_Domain, NULL, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    // Run the simulation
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

    // Collect and output from daily checks
    for (i = 0; i < N_WBCHECKS; i++) {
        EXPECT_EQ(0, SW_Run.SoilWatSim.wbError[i])
            << "Water balance error in test " << i << ": "
            << SW_Run.SoilWatSim.wbErrorNames[i];
    }

    // Cloud cover of the last simulated day (used by petfunc()) is derived
    // from shortwave radiation, not interpolated from mean monthly values
    H_gt = solar_radiation(
        &SW_Run.AtmDemSim,
        lastDoy,
        SW_Run.RunIn.ModelRunIn.latitude,
        SW_Run.RunIn.ModelRunIn.elevation,
        SW_Run.RunIn.ModelRunIn.slope,
        SW_Run.RunIn.ModelRunIn.aspect,
        SW_Run.SoilWatSim.surfaceAlbedo,
        &cloudCoverDerived,
        SW_Run.WeatherSim.actualVaporPressure,
        SW_Run.WeatherSim.shortWaveRad,
        SW_Run.WeatherIn->desc_rsds,
        SW_Run.WeatherIn->fixWeatherData[idFixMAXRSDS],
        &H_oh,
        &H_ot,
        &H_gh,
        &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    EXPECT_NEAR(H_gt, SW_Run.SoilWatSim.H_gt, tol9);
    ASSERT_FALSE(missing(cloudCoverDerived));
    EXPECT_NEAR(SW_Run.WeatherSim.cloudCover, cloudCoverDerived, tol9);
    EXPECT_GT(fabs(cloudCoverDerived - cloudCoverInterpolated), tol3);

    SW_VPD_deconstruct(&SW_Run.VegProdSim);
}

TEST_F(WaterBalanceFixtureTest, WaterBalanceWithGridMET) {
    int i;

    TimeInt n_years;


    // Point to gridMET weather data
    (void) snprintf(
        SW_Run.WeatherIn->name_prefix,
        sizeof SW_Run.WeatherIn->name_prefix,
        "%s",
        "Input/data_weather_gridmet/weath"
    );

    // Adjust simulation years: we have 2 years of gridMET inputs
    swtest_set_simulation_years(&SW_Domain, 1980, 1981);
    n_years = SW_Run.ModelIn->endyr - SW_Run.ModelIn->startyr + 1;

    // Describe daily gridMET inputs
    SW_Run.WeatherIn->use_cloudCoverMonthly = swFALSE;
    SW_Run.WeatherIn->use_windSpeedMonthly = swFALSE;
    SW_Run.WeatherIn->use_humidityMonthly = swFALSE;

    SW_Run.WeatherIn->dailyInputIndices[TEMP_MAX] = 0;
    SW_Run.WeatherIn->dailyInputIndices[TEMP_MIN] = 1;
    SW_Run.WeatherIn->dailyInputIndices[PPT] = 2;
    SW_Run.WeatherIn->dailyInputIndices[CLOUD_COV] = 0;
    SW_Run.WeatherIn->dailyInputIndices[WIND_SPEED] = 3;
    SW_Run.WeatherIn->dailyInputIndices[WIND_EAST] = 0;
    SW_Run.WeatherIn->dailyInputIndices[WIND_NORTH] = 0;
    SW_Run.WeatherIn->dailyInputIndices[REL_HUMID] = 0;
    SW_Run.WeatherIn->dailyInputIndices[REL_HUMID_MAX] = 4;
    SW_Run.WeatherIn->dailyInputIndices[REL_HUMID_MIN] = 5;
    SW_Run.WeatherIn->dailyInputIndices[SPEC_HUMID] = 0;
    SW_Run.WeatherIn->dailyInputIndices[TEMP_DEWPOINT] = 0;
    SW_Run.WeatherIn->dailyInputIndices[ACTUAL_VP] = 0;
    SW_Run.WeatherIn->dailyInputIndices[SHORT_WR] = 6;

    SW_Run.WeatherIn->dailyInputFlags[TEMP_MAX] = swTRUE;
    SW_Run.WeatherIn->dailyInputFlags[TEMP_MIN] = swTRUE;
    SW_Run.WeatherIn->dailyInputFlags[PPT] = swTRUE;
    SW_Run.WeatherIn->dailyInputFlags[CLOUD_COV] = swFALSE;
    SW_Run.WeatherIn->dailyInputFlags[WIND_SPEED] = swTRUE;
    SW_Run.WeatherIn->dailyInputFlags[WIND_EAST] = swFALSE;
    SW_Run.WeatherIn->dailyInputFlags[WIND_NORTH] = swFALSE;
    SW_Run.WeatherIn->dailyInputFlags[REL_HUMID] = swFALSE;
    SW_Run.WeatherIn->dailyInputFlags[REL_HUMID_MAX] = swTRUE;
    SW_Run.WeatherIn->dailyInputFlags[REL_HUMID_MIN] = swTRUE;
    SW_Run.WeatherIn->dailyInputFlags[SPEC_HUMID] = swFALSE;
    SW_Run.WeatherIn->dailyInputFlags[TEMP_DEWPOINT] = swFALSE;
    SW_Run.WeatherIn->dailyInputFlags[ACTUAL_VP] = swFALSE;
    SW_Run.WeatherIn->dailyInputFlags[SHORT_WR] = swTRUE;

    SW_Run.WeatherIn->n_input_forcings = 7;
    SW_Run.WeatherIn->desc_rsds =
        1; // gridMET rsds is flux density over 24 hours

    SW_VPD_init_run_mem(
        SW_Run.VegProdIn->veg_method,
        SW_Run.SiteIn->methodMaxDepthSoilTemperature,
        n_years,
        SW_Run.ModelIn->SW_SpinUp.duration,
        &SW_Run.VegProdSim,
        &LogInfo
    );

    // Prepare weather data
    SW_WTH_read(
        SW_Run.WeatherIn,
        &SW_Run.RunIn.weathRunAllHist,
        &SW_Run.RunIn.SkyRunIn,
        SW_Run.ModelIn,
        SW_Run.RunIn.ModelRunIn.elevation,
        swTRUE,
        SW_Domain.SW_ConstInfo.ModelSim.cum_monthdays,
        SW_Domain.SW_ConstInfo.ModelSim.days_in_month,
        &LogInfo
    );
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    SW_WTH_finalize_yearly_weather(
        &SW_Run.MarkovIn,
        SW_Run.WeatherIn,
        SW_Run.RunIn.weathRunAllHist,
        &SW_Run.WeatherSim,
        SW_Domain.SW_ConstInfo.ModelSim.cum_monthdays,
        SW_Domain.SW_ConstInfo.ModelSim.days_in_month,
        SW_Run.ModelIn->startyr,
        n_years,
        template_SW_Domain.startstart,
        SW_Domain.endend,
        SW_Domain.startyr,
        SW_Domain.endyr,
        SW_Run.WeatherSim.trivialScaling,
        &LogInfo
    );
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    copyWeatherToTemplate(&SW_Run_Template, &SW_Run, n_years);

    SW_CTL_prepare_simulation(
        &SW_Domain, NULL, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    // Run the simulation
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

    // Collect and output from daily checks
    for (i = 0; i < N_WBCHECKS; i++) {
        EXPECT_EQ(0, SW_Run.SoilWatSim.wbError[i])
            << "Water balance error in test " << i << ": "
            << SW_Run.SoilWatSim.wbErrorNames[i];
    }

    SW_VPD_deconstruct(&SW_Run.VegProdSim);
}

TEST_F(WaterBalanceFixtureTest, WaterBalanceWithMACAtype1) {
    int i;

    TimeInt n_years;


    // Switch directory to the input folder of the
    // first type of MACA (hursmin, hursmax)
    (void) snprintf(
        SW_Run.WeatherIn->name_prefix,
        sizeof SW_Run.WeatherIn->name_prefix,
        "%s",
        "Input/data_weather_maca-type1/weath"
    );

    // Adjust simulation years: we have 2 years of MACA inputs
    swtest_set_simulation_years(&SW_Domain, 1980, 1981);
    n_years = SW_Run.ModelIn->endyr - SW_Run.ModelIn->startyr + 1;

    // Describe daily MACA inputs
    SW_Run.WeatherIn->use_cloudCoverMonthly = swFALSE;
    SW_Run.WeatherIn->use_windSpeedMonthly = swFALSE;
    SW_Run.WeatherIn->use_humidityMonthly = swFALSE;

    SW_Run.WeatherIn->dailyInputIndices[TEMP_MAX] = 0;
    SW_Run.WeatherIn->dailyInputIndices[TEMP_MIN] = 1;
    SW_Run.WeatherIn->dailyInputIndices[PPT] = 2;
    SW_Run.WeatherIn->dailyInputIndices[CLOUD_COV] = 0;
    SW_Run.WeatherIn->dailyInputIndices[WIND_SPEED] = 0;
    SW_Run.WeatherIn->dailyInputIndices[WIND_EAST] = 3;
    SW_Run.WeatherIn->dailyInputIndices[WIND_NORTH] = 4;
    SW_Run.WeatherIn->dailyInputIndices[REL_HUMID] = 0;
    SW_Run.WeatherIn->dailyInputIndices[REL_HUMID_MAX] = 5;
    SW_Run.WeatherIn->dailyInputIndices[REL_HUMID_MIN] = 6;
    SW_Run.WeatherIn->dailyInputIndices[SPEC_HUMID] = 0;
    SW_Run.WeatherIn->dailyInputIndices[TEMP_DEWPOINT] = 0;
    SW_Run.WeatherIn->dailyInputIndices[ACTUAL_VP] = 0;
    SW_Run.WeatherIn->dailyInputIndices[SHORT_WR] = 7;

    SW_Run.WeatherIn->dailyInputFlags[TEMP_MAX] = swTRUE;
    SW_Run.WeatherIn->dailyInputFlags[TEMP_MIN] = swTRUE;
    SW_Run.WeatherIn->dailyInputFlags[PPT] = swTRUE;
    SW_Run.WeatherIn->dailyInputFlags[CLOUD_COV] = swFALSE;
    SW_Run.WeatherIn->dailyInputFlags[WIND_SPEED] = swFALSE;
    SW_Run.WeatherIn->dailyInputFlags[WIND_EAST] = swTRUE;
    SW_Run.WeatherIn->dailyInputFlags[WIND_NORTH] = swTRUE;
    SW_Run.WeatherIn->dailyInputFlags[REL_HUMID] = swFALSE;
    SW_Run.WeatherIn->dailyInputFlags[REL_HUMID_MAX] = swTRUE;
    SW_Run.WeatherIn->dailyInputFlags[REL_HUMID_MIN] = swTRUE;
    SW_Run.WeatherIn->dailyInputFlags[SPEC_HUMID] = swFALSE;
    SW_Run.WeatherIn->dailyInputFlags[TEMP_DEWPOINT] = swFALSE;
    SW_Run.WeatherIn->dailyInputFlags[ACTUAL_VP] = swFALSE;
    SW_Run.WeatherIn->dailyInputFlags[SHORT_WR] = swTRUE;

    SW_Run.WeatherIn->n_input_forcings = 8;
    SW_Run.WeatherIn->desc_rsds = 1; // MACA rsds is flux density over 24 hours

    SW_VPD_init_run_mem(
        SW_Run.VegProdIn->veg_method,
        SW_Run.SiteIn->methodMaxDepthSoilTemperature,
        n_years,
        SW_Run.ModelIn->SW_SpinUp.duration,
        &SW_Run.VegProdSim,
        &LogInfo
    );

    // Prepare weather data
    SW_WTH_read(
        SW_Run.WeatherIn,
        &SW_Run.RunIn.weathRunAllHist,
        &SW_Run.RunIn.SkyRunIn,
        SW_Run.ModelIn,
        SW_Run.RunIn.ModelRunIn.elevation,
        swTRUE,
        SW_Domain.SW_ConstInfo.ModelSim.cum_monthdays,
        SW_Domain.SW_ConstInfo.ModelSim.days_in_month,
        &LogInfo
    );
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    SW_WTH_finalize_yearly_weather(
        &SW_Run.MarkovIn,
        SW_Run.WeatherIn,
        SW_Run.RunIn.weathRunAllHist,
        &SW_Run.WeatherSim,
        SW_Domain.SW_ConstInfo.ModelSim.cum_monthdays,
        SW_Domain.SW_ConstInfo.ModelSim.days_in_month,
        SW_Run.ModelIn->startyr,
        n_years,
        template_SW_Domain.startstart,
        SW_Domain.endend,
        SW_Domain.startyr,
        SW_Domain.endyr,
        SW_Run.WeatherSim.trivialScaling,
        &LogInfo
    );
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    copyWeatherToTemplate(&SW_Run_Template, &SW_Run, n_years);

    SW_CTL_prepare_simulation(
        &SW_Domain, NULL, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    // Run the simulation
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

    // Collect and output from daily checks
    for (i = 0; i < N_WBCHECKS; i++) {
        EXPECT_EQ(0, SW_Run.SoilWatSim.wbError[i])
            << "Water balance error in test " << i << ": "
            << SW_Run.SoilWatSim.wbErrorNames[i];
    }

    SW_VPD_deconstruct(&SW_Run.VegProdSim);
}

TEST_F(WaterBalanceFixtureTest, WaterBalanceWithMACAtype2) {
    int i;

    TimeInt n_years;


    // Switch directory to the input folder of the
    // second type of MACA (huss)
    (void) snprintf(
        SW_Run.WeatherIn->name_prefix,
        sizeof SW_Run.WeatherIn->name_prefix,
        "%s",
        "Input/data_weather_maca-type2/weath"
    );

    // Adjust simulation years: we have 2 years of MACA inputs
    swtest_set_simulation_years(&SW_Domain, 1980, 1981);
    n_years = SW_Run.ModelIn->endyr - SW_Run.ModelIn->startyr + 1;

    // Describe daily MACA inputs
    SW_Run.WeatherIn->use_cloudCoverMonthly = swFALSE;
    SW_Run.WeatherIn->use_windSpeedMonthly = swFALSE;
    SW_Run.WeatherIn->use_humidityMonthly = swFALSE;

    SW_Run.WeatherIn->dailyInputIndices[TEMP_MAX] = 0;
    SW_Run.WeatherIn->dailyInputIndices[TEMP_MIN] = 1;
    SW_Run.WeatherIn->dailyInputIndices[PPT] = 2;
    SW_Run.WeatherIn->dailyInputIndices[CLOUD_COV] = 0;
    SW_Run.WeatherIn->dailyInputIndices[WIND_SPEED] = 0;
    SW_Run.WeatherIn->dailyInputIndices[WIND_EAST] = 3;
    SW_Run.WeatherIn->dailyInputIndices[WIND_NORTH] = 4;
    SW_Run.WeatherIn->dailyInputIndices[REL_HUMID] = 0;
    SW_Run.WeatherIn->dailyInputIndices[REL_HUMID_MAX] = 0;
    SW_Run.WeatherIn->dailyInputIndices[REL_HUMID_MIN] = 0;
    SW_Run.WeatherIn->dailyInputIndices[SPEC_HUMID] = 5;
    SW_Run.WeatherIn->dailyInputIndices[TEMP_DEWPOINT] = 0;
    SW_Run.WeatherIn->dailyInputIndices[ACTUAL_VP] = 0;
    SW_Run.WeatherIn->dailyInputIndices[SHORT_WR] = 6;

    SW_Run.WeatherIn->dailyInputFlags[TEMP_MAX] = swTRUE;
    SW_Run.WeatherIn->dailyInputFlags[TEMP_MIN] = swTRUE;
    SW_Run.WeatherIn->dailyInputFlags[PPT] = swTRUE;
    SW_Run.WeatherIn->dailyInputFlags[CLOUD_COV] = swFALSE;
    SW_Run.WeatherIn->dailyInputFlags[WIND_SPEED] = swFALSE;
    SW_Run.WeatherIn->dailyInputFlags[WIND_EAST] = swTRUE;
    SW_Run.WeatherIn->dailyInputFlags[WIND_NORTH] = swTRUE;
    SW_Run.WeatherIn->dailyInputFlags[REL_HUMID] = swFALSE;
    SW_Run.WeatherIn->dailyInputFlags[REL_HUMID_MAX] = swFALSE;
    SW_Run.WeatherIn->dailyInputFlags[REL_HUMID_MIN] = swFALSE;
    SW_Run.WeatherIn->dailyInputFlags[SPEC_HUMID] = swTRUE;
    SW_Run.WeatherIn->dailyInputFlags[TEMP_DEWPOINT] = swFALSE;
    SW_Run.WeatherIn->dailyInputFlags[ACTUAL_VP] = swFALSE;
    SW_Run.WeatherIn->dailyInputFlags[SHORT_WR] = swTRUE;

    SW_Run.WeatherIn->n_input_forcings = 7;
    SW_Run.WeatherIn->desc_rsds = 1; // MACA rsds is flux density over 24 hours

    // Request weather input fixes
    SW_Run.WeatherIn->fixWeatherData[idFixPERCENT] = swTRUE;

    SW_VPD_init_run_mem(
        SW_Run.VegProdIn->veg_method,
        SW_Run.SiteIn->methodMaxDepthSoilTemperature,
        n_years,
        SW_Run.ModelIn->SW_SpinUp.duration,
        &SW_Run.VegProdSim,
        &LogInfo
    );

    // Prepare weather data
    SW_WTH_read(
        SW_Run.WeatherIn,
        &SW_Run.RunIn.weathRunAllHist,
        &SW_Run.RunIn.SkyRunIn,
        SW_Run.ModelIn,
        SW_Run.RunIn.ModelRunIn.elevation,
        swTRUE,
        SW_Domain.SW_ConstInfo.ModelSim.cum_monthdays,
        SW_Domain.SW_ConstInfo.ModelSim.days_in_month,
        &LogInfo
    );
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    SW_WTH_finalize_yearly_weather(
        &SW_Run.MarkovIn,
        SW_Run.WeatherIn,
        SW_Run.RunIn.weathRunAllHist,
        &SW_Run.WeatherSim,
        SW_Domain.SW_ConstInfo.ModelSim.cum_monthdays,
        SW_Domain.SW_ConstInfo.ModelSim.days_in_month,
        SW_Run.ModelIn->startyr,
        n_years,
        template_SW_Domain.startstart,
        SW_Domain.endend,
        SW_Domain.startyr,
        SW_Domain.endyr,
        SW_Run.WeatherSim.trivialScaling,
        &LogInfo
    );
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    copyWeatherToTemplate(&SW_Run_Template, &SW_Run, n_years);

    SW_CTL_prepare_simulation(
        &SW_Domain, NULL, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    // Run the simulation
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

    // Collect and output from daily checks
    for (i = 0; i < N_WBCHECKS; i++) {
        EXPECT_EQ(0, SW_Run.SoilWatSim.wbError[i])
            << "Water balance error in test " << i << ": "
            << SW_Run.SoilWatSim.wbErrorNames[i];
    }

    SW_VPD_deconstruct(&SW_Run.VegProdSim);
}

TEST_F(WaterBalanceFixtureTest, WaterBalanceWithSpinup) {
    int i;
    double *tempVals = NULL;
    // Shorten simulation period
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

    // Turn on spinup simulation
    SW_Run.ModelIn->SW_SpinUp.spinup = swTRUE;
    // Set spinup variables (scope must not exceed number of simulation years)
    SW_Run.ModelIn->SW_SpinUp.mode = 1;
    SW_Run.ModelIn->SW_SpinUp.duration = 5;
    SW_Run.ModelIn->SW_SpinUp.scope = 3;

    SW_CTL_prepare_simulation(
        &SW_Domain, NULL, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    // Run the spinup & deactivate
    SW_CTL_run_spinup(
        &SW_Domain, tempVals, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );

    SW_Domain.SW_ConstInfo.ModelSim.yearIdxSpinSim = -1;

    SW_Domain.SW_ConstInfo.ModelSim.doOutput = swFALSE;
    // Run the simulation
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

    // Collect and output from daily checks
    for (i = 0; i < N_WBCHECKS; i++) {
        EXPECT_EQ(0, SW_Run.SoilWatSim.wbError[i])
            << "Water balance error in test " << i << ": "
            << SW_Run.SoilWatSim.wbErrorNames[i];
    }

    SW_VPD_deconstruct(&SW_Run.VegProdSim);
}

TEST_F(WaterBalanceFixtureTest, WaterBalanceWithDynamicAlbedo) {
    int i;
    // Shorten simulation period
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

    // Turn on dynamic albedo
    SW_Run.SiteIn->methodAlbedo = albedoDynamic1;

    SW_CTL_prepare_simulation(
        &SW_Domain, NULL, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    // Run the simulation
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

    // Collect and output from daily checks
    for (i = 0; i < N_WBCHECKS; i++) {
        EXPECT_EQ(0, SW_Run.SoilWatSim.wbError[i])
            << "Water balance error in test " << i << ": "
            << SW_Run.SoilWatSim.wbErrorNames[i];
    }

    SW_VPD_deconstruct(&SW_Run.VegProdSim);
}

TEST_F(WaterBalanceFixtureTest, WaterBalanceWithMonthlyShortwaveRadiation) {
    int i;
    const TimeInt n_years = SW_Domain.endyr - SW_Domain.startyr + 1;

    SW_VPD_init_run_mem(
        SW_Run.VegProdIn->veg_method,
        SW_Run.SiteIn->methodMaxDepthSoilTemperature,
        n_years,
        SW_Run.ModelIn->SW_SpinUp.duration,
        &SW_Run.VegProdSim,
        &LogInfo
    );

    // Use mean monthly shortwave radiation (example climate.in);
    // turn off cloud cover, which is then derived from radiation
    SW_Run.WeatherIn->use_shortWaveRadMonthly = swTRUE;
    SW_Run.WeatherIn->use_cloudCoverMonthly = swFALSE;
    SW_Run.WeatherIn->dailyInputFlags[CLOUD_COV] = swFALSE;
    SW_Run.WeatherIn->dailyInputFlags[SHORT_WR] = swFALSE;

    // Mean monthly clearness index is calculated when a run is initialized
    SW_SKY_init_run(
        &SW_Run.RunIn.SkyRunIn,
        SW_Run.WeatherIn,
        &SW_Run.RunIn.ModelRunIn,
        SW_Run.ModelIn->startyr,
        &SW_Run.AtmDemSim,
        &LogInfo
    );
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    // Prepare weather data (without cloud cover)
    SW_WTH_read(
        SW_Run.WeatherIn,
        &SW_Run.RunIn.weathRunAllHist,
        &SW_Run.RunIn.SkyRunIn,
        SW_Run.ModelIn,
        SW_Run.RunIn.ModelRunIn.elevation,
        swTRUE,
        SW_Domain.SW_ConstInfo.ModelSim.cum_monthdays,
        SW_Domain.SW_ConstInfo.ModelSim.days_in_month,
        &LogInfo
    );
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    SW_WTH_finalize_yearly_weather(
        &SW_Run.MarkovIn,
        SW_Run.WeatherIn,
        SW_Run.RunIn.weathRunAllHist,
        &SW_Run.WeatherSim,
        SW_Domain.SW_ConstInfo.ModelSim.cum_monthdays,
        SW_Domain.SW_ConstInfo.ModelSim.days_in_month,
        SW_Run.ModelIn->startyr,
        n_years,
        template_SW_Domain.startstart,
        SW_Domain.endend,
        SW_Domain.startyr,
        SW_Domain.endyr,
        SW_Run.WeatherSim.trivialScaling,
        &LogInfo
    );
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    SW_CTL_prepare_simulation(
        &SW_Domain, NULL, &SW_Run_Template, &SW_Run, &LogInfo, &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    // Run the simulation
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

    // Global horizontal irradiation of the last simulated day is the product
    // of daily clearness index and extraterrestrial irradiation
    EXPECT_GT(SW_Run.SoilWatSim.H_oh, 0.);
    EXPECT_NEAR(
        SW_Run.SoilWatSim.H_gh,
        SW_Run.RunIn.SkyRunIn
                .clearnessIndex_daily[Time_get_lastdoy_y(SW_Run.ModelIn->endyr
                )] *
            SW_Run.SoilWatSim.H_oh,
        tol9
    );

    // Collect and output from daily checks
    for (i = 0; i < N_WBCHECKS; i++) {
        EXPECT_EQ(0, SW_Run.SoilWatSim.wbError[i])
            << "Water balance error in test " << i << ": "
            << SW_Run.SoilWatSim.wbErrorNames[i];
    }

    SW_VPD_deconstruct(&SW_Run.VegProdSim);
}

} // namespace
