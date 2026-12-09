#include "include/generic.h"        // for swFALSE, swTRUE, IntU
#include "include/SW_Control.h"     // for SW_CTL_main
#include "include/SW_datastructs.h" // for SW_RUN
#include "include/SW_Defines.h"     // for TimeInt, TWO_DAYS, MAX_LAYERS
#include "include/SW_Main_lib.h"    // for sw_fail_on_error
#include "include/SW_Times.h"       // for Today
#include "include/SW_VegEstab.h"    // for SW_VES_read2, SW_VES_checkestab
#include "include/SW_VegProd.h"     // for SW_VPD_init_run, SW_VPD_deconstruct
#include "tests/gtests/sw_testhelpers.h" // for VegEstabFixtureTest
#include "gtest/gtest.h"                 // for Message, AssertionResult

namespace {
// Run a simulation with vegetation establishment turn on
TEST_F(VegEstabFixtureTest, SimulateWithVegEstab) {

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


    // Turn on vegetation establishment and process inputs (but ignore use flag)
    SW_VES_read2(
        &SW_Run.VegEstabIn,
        &SW_Run.VegEstabSim,
        SW_Run.ves_p_accu,
        SW_Run.ves_p_oagg,
        swTRUE,
        swFALSE,
        SW_Domain.SW_PathInputs.txtInFiles,
        SW_Domain.SW_PathInputs.SW_ProjDir,
        &LogInfo
    );

    // Expect that vegetation establishment is turn on and contains species
    EXPECT_TRUE(SW_Run.VegEstabIn.use);
    EXPECT_GT(SW_Run.VegEstabIn.count, 0);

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


    // Expect valid 'day of year' 1-366 output for each species from the
    // vegetation establishment calculations
    // note: estab_doy == 0 means no establishment
    for (unsigned int i = 0; i < SW_Run.VegEstabIn.count; i++) {
        EXPECT_GE(SW_Run.VegEstabSim.parms.estab_doy[i], 0);
        EXPECT_LE(SW_Run.VegEstabSim.parms.estab_doy[i], 366);
    }

    SW_VPD_deconstruct(&SW_Run.VegProdSim);
}

// Germinated seedlings fail to establish (and can germinate again)
// after too many dry days, at a temperature outside the suitable range, or
// if they do not establish within the maximum number of days
TEST(VegEstabTest, VegEstabFailsAfterGermination) {
    SW_VEGESTAB_INFO_INPUTS parmsIn = {};
    SW_VEGESTAB_INFO_SIM parmsSim = {};
    double swcBulk[TWO_DAYS][MAX_LAYERS] = {{0.}};
    const double tempOk = 15.;  // [C]
    const double tempHot = 50.; // [C]
    const TimeInt firstdoy = 1;
    const IntU count = 1;

    // One species: germination on the first wet day
    parmsIn.min_pregerm_days[0] = 1;
    parmsIn.max_pregerm_days[0] = 365;
    parmsIn.min_wetdays_for_germ[0] = 1;
    parmsIn.max_drydays_postgerm[0] = 2;
    parmsIn.min_wetdays_for_estab[0] = 1;
    parmsIn.min_days_germ2estab[0] = 1;
    parmsIn.max_days_germ2estab[0] = 100;
    parmsIn.estab_lyrs[0] = 1;
    parmsIn.min_swc_germ[0] = 0.5;   // [cm]
    parmsIn.min_swc_estab[0] = 2.0;  // [cm]
    parmsIn.min_temp_germ[0] = 0.;   // [C]
    parmsIn.max_temp_germ[0] = 30.;  // [C]
    parmsIn.min_temp_estab[0] = 0.;  // [C]
    parmsIn.max_temp_estab[0] = 30.; // [C]

    //--- Too many dry days after germination
    // Soil is wet enough for germination but too dry for establishment
    swcBulk[Today][0] = 1.; // [cm]

    // Day 1: germination
    SW_VES_checkestab(&parmsIn, &parmsSim, tempOk, swcBulk, 1, firstdoy, count);
    EXPECT_EQ(parmsSim.germd[0], swTRUE);

    // Days 2-3: dry days do not yet exceed `max_drydays_postgerm`
    SW_VES_checkestab(&parmsIn, &parmsSim, tempOk, swcBulk, 2, firstdoy, count);
    SW_VES_checkestab(&parmsIn, &parmsSim, tempOk, swcBulk, 3, firstdoy, count);
    EXPECT_EQ(parmsSim.germd[0], swTRUE);
    EXPECT_EQ(parmsSim.germ_days[0], 2u);
    EXPECT_EQ(parmsSim.drydays_postgerm[0], 2u);

    // Day 4: dry days exceed `max_drydays_postgerm` -> seedling dies
    SW_VES_checkestab(&parmsIn, &parmsSim, tempOk, swcBulk, 4, firstdoy, count);
    EXPECT_EQ(parmsSim.germd[0], swFALSE);
    EXPECT_EQ(parmsSim.germ_days[0], 0u);
    EXPECT_EQ(parmsSim.estab_doy[0], 0u);

    // Day 5: germination again
    SW_VES_checkestab(&parmsIn, &parmsSim, tempOk, swcBulk, 5, firstdoy, count);
    EXPECT_EQ(parmsSim.germd[0], swTRUE);
    EXPECT_EQ(parmsSim.estab_doy[0], 0u);


    //--- Temperature too high after germination
    // Soil is wet enough for germination and establishment
    swcBulk[Today][0] = 3.; // [cm]

    // Day 1 (first day resets state): germination
    SW_VES_checkestab(&parmsIn, &parmsSim, tempOk, swcBulk, 1, firstdoy, count);
    EXPECT_EQ(parmsSim.germd[0], swTRUE);

    // Day 2: too hot for establishment -> seedling dies
    SW_VES_checkestab(
        &parmsIn, &parmsSim, tempHot, swcBulk, 2, firstdoy, count
    );
    EXPECT_EQ(parmsSim.germd[0], swFALSE);
    EXPECT_EQ(parmsSim.estab_doy[0], 0u);

    // Day 3: germination again
    SW_VES_checkestab(&parmsIn, &parmsSim, tempOk, swcBulk, 3, firstdoy, count);
    EXPECT_EQ(parmsSim.germd[0], swTRUE);

    // Day 4: establishment
    SW_VES_checkestab(&parmsIn, &parmsSim, tempOk, swcBulk, 4, firstdoy, count);
    EXPECT_EQ(parmsSim.estab_doy[0], 4u);


    //--- Not established within `max_days_germ2estab` days after germination
    // Establishment requires more consecutive wet days than days allowed
    parmsIn.min_wetdays_for_estab[0] = 3;
    parmsIn.max_days_germ2estab[0] = 2;

    // Day 1 (first day resets state): germination
    SW_VES_checkestab(&parmsIn, &parmsSim, tempOk, swcBulk, 1, firstdoy, count);
    EXPECT_EQ(parmsSim.germd[0], swTRUE);

    // Days 2-3: not yet enough wet days for establishment
    SW_VES_checkestab(&parmsIn, &parmsSim, tempOk, swcBulk, 2, firstdoy, count);
    SW_VES_checkestab(&parmsIn, &parmsSim, tempOk, swcBulk, 3, firstdoy, count);
    EXPECT_EQ(parmsSim.germd[0], swTRUE);
    EXPECT_EQ(parmsSim.wetdays_for_estab[0], 2u);

    // Day 4: enough wet days but too many days since germination -> dies
    SW_VES_checkestab(&parmsIn, &parmsSim, tempOk, swcBulk, 4, firstdoy, count);
    EXPECT_EQ(parmsSim.germd[0], swFALSE);
    EXPECT_EQ(parmsSim.germ_days[0], 0u);
    EXPECT_EQ(parmsSim.estab_doy[0], 0u);
}
} // namespace
