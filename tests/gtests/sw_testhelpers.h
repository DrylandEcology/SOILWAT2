#include "include/generic.h"        // for EQ, swTRUE
#include "include/SW_Control.h"     // for SW_RUN_deepCopy, SW_CTL_clear_model
#include "include/SW_datastructs.h" // for LOG_INFO, SW_RUN, SW_DOMAIN, SW_...
#include "include/SW_Defines.h"     // for SW_OUTNKEYS, SW_MISSING
#include "include/SW_Domain.h"      // for SW_DOM_deconstruct, SW_DOM_deepCopy
#include "include/SW_Main_lib.h"    // for sw_fail_on_error, sw_init_logs
#include "include/SW_Weather.h"     // for SW_WTH_allocateAllWeather
#include "gtest/gtest.h"            // for Test
#include <cmath>                    // for std::isfinite
#include <string.h>                 // for memcpy, NULL


extern SW_RUN template_SW_Run;
extern SW_DOMAIN template_SW_Domain;


// get length of an array
#define sw_length(array) (sizeof(array) / sizeof(*(array)))

static const double tol0 = 1e-0, tol1 = 1e-1, tol2 = 1e-2, tol3 = 1e-3,
                    tol6 = 1e-6, tol9 = 1e-9, tol12 = 1e-12;

/* Number of years simulated by tests that do not need the full example
   period (see swtest_shorten_simulation()):
   first year 1980 is a leap year, followed by a change from leap to non-leap
   year (1981) and a pair of non-leap years (1981-1982); three years are
   sufficient for the same line and branch coverage as all example years
   (1980-2010) except where a test requires more years (e.g., spinup scope or
   window length of running means) */
static const TimeInt swtest_nYearsShort = 3;

/* SOILWAT2's macro `missing` uses `isfinite` which is C99; however,
   unit tests are compiled with C++ and the corresponding
   `std::isfinite` is C++11
   -> avoiding "error: use of undeclared identifier 'isfinite';
      did you mean 'std::isfinite'?"
*/
#undef missing
#define missing(x) (EQ(fabs((x)), SW_MISSING) || !std::isfinite((x)))


/* Functions for tests */

void create_test_soillayers(
    unsigned int nlayers,
    SW_VEGPROD_INPUTS *SW_VegProdIn,
    SW_VEGPROD_SIM *SW_VegProdSim,
    SW_SITE_INPUTS *SW_SiteIn,
    SW_SITE_RUN_INPUTS *SW_SiteRunIn,
    SW_SITE_SIM *SW_SiteSim,
    SW_SOIL_RUN_INPUTS *SW_SoilRunIn,
    LOG_INFO *LogInfo
);

void setup_SW_Site_for_tests(
    SW_SITE_INPUTS *SW_SiteIn,
    SW_SITE_RUN_INPUTS *SW_SiteRunIn,
    SW_SITE_SIM *SW_SiteSim
);

void swtest_init_args(int argc, char **argv, int *printVersionOnly);
void swtest_set_simulation_years(
    SW_DOMAIN *SW_Domain, TimeInt startyr, TimeInt endyr
);

TimeInt swtest_shorten_simulation(SW_DOMAIN *SW_Domain, TimeInt nYears);
void swtest_deepCopy(
    SW_DOMAIN *SW_Domain,
    SW_RUN *src,
    SW_RUN *dest,
    SW_RUN *local_template,
    LOG_INFO *LogInfo
);

void swtest_setup_output(
    unsigned int tLayers,
    unsigned int count,
    size_t totNSites,
    SW_VEGESTAB_INFO_INPUTS *parmsIn,
    SW_PATH_INPUTS *SW_PathInputs,
    SW_DOMAIN *SW_Domain,
    LOG_INFO *LogInfo
);

int setup_testGlobalSoilwatTemplate();
void teardown_testGlobalSoilwatTemplate();

/* AllTestFixture is our base test fixture class inheriting from
 * `::testing::Test` */
/* Note: don't use text fixtures with death tests in thread-safe mode,
   use class `AllTestStruct` (inside the death assertion) instead (see below).
   This is because each thread-safe death assertion is run from scratch and
   any code inside the death test and before the `EXPECT_DEATH` assertion is
   run twice (including setting up of a test fixture).
   See https://google.github.io/googletest/reference/assertions.html#death
*/
class AllTestFixture : public ::testing::Test {
  protected:
    SW_RUN SW_Run_Template;
    SW_RUN SW_Run;
    SW_DOMAIN SW_Domain;
    LOG_INFO LogInfo;

    // Deep copy global test variables
    // (that were set up by `setup_testGlobalSoilwatTemplate()`) to
    // test fixture local variables
    void SetUp() override {
        TimeInt n_years = 0;

        sw_init_logs(NULL, &LogInfo);

        SW_DOM_deepCopy(&template_SW_Domain, &SW_Domain, &LogInfo);
        sw_fail_on_error(ROOT_PROC, &LogInfo);
        n_years = template_SW_Domain.endyr - template_SW_Domain.startyr + 1;

#if defined(SWNETCDF)
        SW_WTH_allocateAllWeather(
            &SW_Run_Template.RunIn.weathRunAllHist, n_years, &LogInfo
        );

        SW_WTH_allocateAllWeather(
            &SW_Run.RunIn.weathRunAllHist, n_years, &LogInfo
        );
#endif

        SW_RUN_deepCopy(
            &template_SW_Run, &SW_Run_Template, swTRUE, n_years, &LogInfo
        );
        sw_fail_on_error(ROOT_PROC, &LogInfo);

        SW_RUN_deepCopy(&template_SW_Run, &SW_Run, swTRUE, n_years, &LogInfo);
        sw_fail_on_error(ROOT_PROC, &LogInfo);

        swtest_deepCopy(
            &SW_Domain, &template_SW_Run, &SW_Run, &SW_Run_Template, &LogInfo
        );
        sw_fail_on_error(ROOT_PROC, &LogInfo);
    }

    // Free allocated memory in test fixture local variables
    void TearDown() override {
        SW_DOM_deconstruct(&SW_Domain);

        SW_CTL_clear_model(
            swTRUE, template_SW_Domain.OutDom.nvar_OUT, &SW_Run_Template
        );
        SW_CTL_clear_model(swTRUE, template_SW_Domain.OutDom.nvar_OUT, &SW_Run);
    }
};

using CarbonFixtureTest = AllTestFixture;

using SiteFixtureTest = AllTestFixture;

using VegEstabFixtureTest = AllTestFixture;

using VegProdFixtureTest = AllTestFixture;

using WeatherFixtureTest = AllTestFixture;

using WaterBalanceFixtureTest = AllTestFixture;

using SpinUpFixtureTest = AllTestFixture;

using AtmDemFixtureTest = AllTestFixture;
