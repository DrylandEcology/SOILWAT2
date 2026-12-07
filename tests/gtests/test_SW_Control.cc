#include "include/generic.h"        // for Bool, swFALSE, swTRUE
#include "include/SW_Control.h"     // for SW_CTL_run_daily_timesteps, runSims
#include "include/SW_datastructs.h" // for SW_RUN, SW_WALLTIME
#include "include/SW_Defines.h"     // for TimeInt, ROOT_PROC
#include "include/SW_Main_lib.h"    // for sw_fail_on_error
#include "include/SW_VegProd.h"     // for SW_VPD_init_run_mem, SW_VPD_deco...
#include "tests/gtests/sw_testhelpers.h" // for AllTestFixture
#include "gtest/gtest.h"                 // for Message, AssertionResult
#include <stddef.h>                      // for NULL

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
        swtest_shorten_simulation(SW_Run.ModelIn, swtest_nYearsShort);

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

    // Without a stop request: all requested days are simulated
    prevDoy = *doy;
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
} // namespace
