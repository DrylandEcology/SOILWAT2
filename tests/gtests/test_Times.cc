#include "include/generic.h"             // for Bool, swFALSE, swTRUE
#include "include/SW_datastructs.h"      // for LOG_INFO, SW_WALLTIME
#include "include/SW_Defines.h"          // for MAX_MONTHS, TimeInt, MAX_DAYS
#include "include/SW_Main_lib.h"         // for sw_init_logs
#include "include/SW_Model.h"            // for SW_MDL_is_output_period, ...
#include "include/SW_Output_outarray.h"  // for SW_OUT_set_nrow
#include "include/Times.h"               // for doy2mday, doy2month, doy2week
#include "tests/gtests/sw_testhelpers.h" // for tol9, length
#include "gtest/gtest.h"                 // for Message, TestPartResult, Test
#include <stdio.h>                       // for NULL
#include <vector>                        // for vector

namespace {
TEST(TimesTest, TimesLeapYear) {
    TimeInt days_in_month[MAX_MONTHS];
    TimeInt cum_monthdays[MAX_MONTHS];

    unsigned int k;
    unsigned int lpadd;
#if defined(SW_WEEKDAYS) && SW_WEEKDAYS == PENTAD
    unsigned int nWeeks; // number of weeks depends on leap year
#else
    const unsigned int nWeeks = MAX_WEEKS;
#endif
    // years[]: noleap, leap, noleap, leap years
    const unsigned int years[] = {1900, 1980, 1981, 2000};

    Bool kleap;
    const Bool isleap[] = {swFALSE, swTRUE, swFALSE, swTRUE};

    Time_init_model(days_in_month);

    // Loop through years and tests
    for (k = 0; k < sw_length(years); k++) {
        Time_new_year(years[k], days_in_month, cum_monthdays);

        kleap = isleapyear(years[k]);
        lpadd = (kleap != 0u) ? 1 : 0;
#if defined(SW_WEEKDAYS) && SW_WEEKDAYS == PENTAD
        nWeeks = (kleap != 0u) ? MAX_WEEKS : MAX_WEEKS - 1;
#endif

        EXPECT_EQ(kleap, isleap[k]);
        EXPECT_EQ(Time_days_in_month(Feb, days_in_month), 28 + lpadd);
        EXPECT_EQ(Time_get_lastdoy_y(years[k]), 365 + lpadd);

        // first day of January
        EXPECT_EQ(doy2month(1, cum_monthdays), Jan);

        // last day of February
        EXPECT_EQ(doy2month(59 + lpadd, cum_monthdays), Feb);

        // first day of March
        EXPECT_EQ(doy2month(60 + lpadd, cum_monthdays), Mar);

        // last day of December
        EXPECT_EQ(doy2month(365 + lpadd, cum_monthdays), Dec);

        // first day of January
        EXPECT_EQ(doy2mday(1, cum_monthdays, days_in_month), 1);

        // last day of February
        EXPECT_EQ(
            doy2mday(59 + lpadd, cum_monthdays, days_in_month), 28 + lpadd
        );

        // first day of March
        EXPECT_EQ(doy2mday(60 + lpadd, cum_monthdays, days_in_month), 1);

        // last day of December
        EXPECT_EQ(doy2mday(365 + lpadd, cum_monthdays, days_in_month), 31);

        EXPECT_EQ(doy2week(1), 0);          // first day of first (base0) week
        EXPECT_EQ(doy2week(WKDAYS), 0);     // last day of first week
        EXPECT_EQ(doy2week(WKDAYS + 1), 1); // first day of second week
        EXPECT_EQ(doy2week(365 + lpadd), nWeeks - 1); // last day of year
    }
}

// Test the 'Times.c' function 'xintpl_monthlyValues'
double valXd(double v1, double v2, int sign, int mday, int delta_days) {
    return v1 + (v2 - v1) * sign * (mday - 15.) / delta_days;
}

TEST(TimesTest, TimesInterpolateMonthlyValues) {
    // point to the structure that contains cloud coverage monthly values
    double cloudcov_monthly[MAX_MONTHS];

    // `interpolate_monthlyValues()` needs an array of length `MAX_DAYS + 1`
    // if `interpAsBase1` is TRUE
    double cloudcov_daily[MAX_DAYS + 1];


    TimeInt days_in_month[MAX_MONTHS];
    TimeInt cum_monthdays[MAX_MONTHS];

    Bool const interpAsBase1 = swFALSE;

    unsigned int i;
    unsigned int k;
    unsigned int doy;
    unsigned int lpadd;
    unsigned int const years[] = {1980, 1981}; // leap year, non-leap year

    Bool isMon1;

    Time_init_model(days_in_month);

    // Loop through years and tests
    for (k = 0; k < sw_length(years); k++) {
        Time_new_year(years[k], days_in_month, cum_monthdays);
        lpadd = (isleapyear(years[k]) != 0u) ? 1 : 0;

        // Test: all monthlyValues equal to 10
        //   (not affected by leap/nonleap yrs)
        for (i = 0; i < MAX_MONTHS; i++) {
            cloudcov_monthly[i] = 10;
        }

        cloudcov_daily[0] = SW_MISSING;

        interpolate_monthlyValues(
            cloudcov_monthly,
            interpAsBase1,
            cum_monthdays,
            days_in_month,
            cloudcov_daily
        );

        // value for daily index 0 is 10 to make sure base0 is working correctly
        EXPECT_NEAR(cloudcov_daily[0], 10.0, tol9);

        // Expect all xintpld values to be the same (constant input)
        for (doy = 0; doy < Time_get_lastdoy_y(years[k]); doy++) {
            EXPECT_NEAR(cloudcov_daily[doy], 10.0, tol9);
        }

        // Zero the first value in "cloudcov_daily" for testing on base1
        // interpolation
        cloudcov_daily[0] = 0.;

        interpolate_monthlyValues(
            cloudcov_monthly,
            swTRUE,
            cum_monthdays,
            days_in_month,
            cloudcov_daily
        );

        // Value for daily index 0 is unchanged because we use here a base1
        // index
        EXPECT_NEAR(cloudcov_daily[0], 0, tol9);
        EXPECT_NEAR(cloudcov_daily[1], 10., tol9);

        // Test: all monthlyValues equal to 10 except December and March are 20
        //   (affected by leap/nonleap yrs)
        cloudcov_monthly[Mar] = 20;
        cloudcov_monthly[Dec] = 20;

        interpolate_monthlyValues(
            cloudcov_monthly,
            interpAsBase1,
            cum_monthdays,
            days_in_month,
            cloudcov_daily
        );


        // value for daily index 0 is ~14.5161 to make sure base0 is working
        // correctly
        EXPECT_NEAR(cloudcov_daily[0], 14.516129032, tol9);

        // Expect mid-Nov to mid-Jan and mid-Feb to mid-Apr values to vary,
        // all other are the same

        // Expect Jan 1 to Jan 15 to vary
        for (doy = 0; doy < 15; doy++) {
            EXPECT_NEAR(
                cloudcov_daily[doy],
                valXd(
                    10,
                    20,
                    -1,
                    doy2mday(doy + 1, cum_monthdays, days_in_month),
                    31
                ),
                tol9
            );
        }

        // Expect Jan 15 to Feb 15 to have same values as the constant input
        for (doy = 14; doy < 45; doy++) {
            EXPECT_NEAR(cloudcov_daily[doy], 10.0, tol9);
        }

        // Expect Feb 16 to March 15 to vary (account for leap years)
        for (doy = 45; doy < 74 + lpadd; doy++) {
            isMon1 = (Bool) (doy <= 58 + lpadd);

            EXPECT_NEAR(
                cloudcov_daily[doy],
                valXd(
                    isMon1 ? 10 : 20,
                    isMon1 ? 20 : 10,
                    isMon1 ? 1 : -1,
                    doy2mday(doy + 1, cum_monthdays, days_in_month),
                    28 + lpadd
                ),
                tol9
            ) << "year = "
              << years[k] << " doy = " << doy
              << " mday = " << doy2mday(doy + 1, cum_monthdays, days_in_month);
        }

        // Expect Apr 15 to Nov 15 to have same values as the constant input
        for (doy = 104 + lpadd; doy < 319 + lpadd; doy++) {
            EXPECT_NEAR(cloudcov_daily[doy], 10.0, tol9);
        }

        // Expect Dec 1 to Dec 31 to vary
        for (doy = 335 + lpadd; doy < 365 + lpadd; doy++) {
            isMon1 = (Bool) (doy < 349 + lpadd);
            EXPECT_NEAR(
                cloudcov_daily[doy],
                valXd(
                    20, // Dec value
                    10, // Nov or Jan value
                    isMon1 ? -1 : 1,
                    doy2mday(doy + 1, cum_monthdays, days_in_month),
                    isMon1 ? 30 : 31
                ),
                tol9
            ) << "year = "
              << years[k] << " doy = " << doy
              << " mday = " << doy2mday(doy + 1, cum_monthdays, days_in_month);
        }
    }
}

// Test number of simulated days
TEST(TimesTest, TimesYearsToDays) {
    // Multiple years: partial first and last year
    EXPECT_EQ(Time_years_to_days(1980, 1982, 1, 365), 366U + 365U + 365U);
    EXPECT_EQ(Time_years_to_days(1980, 1981, 100, 200), 267U + 200U);

    // Single year: both first and last day apply
    EXPECT_EQ(Time_years_to_days(1981, 1981, 1, 365), 365U);
    EXPECT_EQ(Time_years_to_days(1981, 1981, 1, 200), 200U);
    EXPECT_EQ(Time_years_to_days(1980, 1980, 1, 365), 365U);
    EXPECT_EQ(Time_years_to_days(1980, 1980, 100, 200), 101U);
}

// Test first and last simulated day of a year
TEST(TimesTest, TimesSimDoys) {
    TimeInt firstdoy;
    TimeInt lastdoy;

    // First, intermediate, and last year
    Time_get_sim_doys(1980, 1980, 1982, 100, 200, &firstdoy, &lastdoy);
    EXPECT_EQ(firstdoy, 100U);
    EXPECT_EQ(lastdoy, 366U);

    Time_get_sim_doys(1981, 1980, 1982, 100, 200, &firstdoy, &lastdoy);
    EXPECT_EQ(firstdoy, 1U);
    EXPECT_EQ(lastdoy, 365U);

    Time_get_sim_doys(1982, 1980, 1982, 100, 200, &firstdoy, &lastdoy);
    EXPECT_EQ(firstdoy, 1U);
    EXPECT_EQ(lastdoy, 200U);

    // Single year
    Time_get_sim_doys(1980, 1980, 1980, 100, 200, &firstdoy, &lastdoy);
    EXPECT_EQ(firstdoy, 100U);
    EXPECT_EQ(lastdoy, 200U);
}

// Test time tracking
// Complete calendar years and conversion of the simulation day counter
TEST(TimesTest, TimesCompleteYearsSimDayToDate) {
    TimeInt firstYr;
    TimeInt lastYr;
    TimeInt year;
    TimeInt doy;

    EXPECT_EQ(
        Time_get_complete_years(1980, 1982, 1, 365, &firstYr, &lastYr), 3
    );
    EXPECT_EQ(firstYr, 1980);
    EXPECT_EQ(lastYr, 1982);

    // Partial first year
    EXPECT_EQ(
        Time_get_complete_years(1980, 1982, 100, 365, &firstYr, &lastYr), 2
    );
    EXPECT_EQ(firstYr, 1981);

    // Partial first and last year
    EXPECT_EQ(
        Time_get_complete_years(1980, 1982, 100, 300, &firstYr, &lastYr), 1
    );
    EXPECT_EQ(lastYr, 1981);

    // Single partial year
    EXPECT_EQ(
        Time_get_complete_years(1980, 1980, 100, 366, &firstYr, &lastYr), 0
    );

    // Day 1 of the counter is the first simulated day (here doy 100 of 1980)
    Time_sim_day_to_date(1980, 100, 1, &year, &doy);
    EXPECT_EQ(year, 1980);
    EXPECT_EQ(doy, 100);

    Time_sim_day_to_date(1980, 100, 267, &year, &doy);
    EXPECT_EQ(year, 1980);
    EXPECT_EQ(doy, 366);

    Time_sim_day_to_date(1980, 100, 268, &year, &doy);
    EXPECT_EQ(year, 1981);
    EXPECT_EQ(doy, 1);
}

// Only periods that start on or after the first output day are output
TEST(TimesTest, TimesOutputPeriodComplete) {
    SW_MODEL_SIM ModelSim;
    TimeInt k;

    // First output day: 1980-04-09 (doy 100, leap year)
    const TimeInt firstYr = 1980;
    const TimeInt firstDoy = 100;

    // Last day of the week that contains the first output day
    // (heptads: doy 105, week starts on doy 99;
    // pentads: doy 100, week starts on doy 96);
    // the next week starts after the first output day
    const TimeInt endFirstWeek = (doy2week(firstDoy) + 1) * WKDAYS;

    // {year, doy (period ends today), period, expected}
    const TimeInt cases[][4] = {
        {1980, 99, eSW_Day, swFALSE},
        {1980, 100, eSW_Day, swTRUE},
        {1980, endFirstWeek, eSW_Week, swFALSE},
        {1980, endFirstWeek + WKDAYS, eSW_Week, swTRUE},
        {1980, 121, eSW_Month, swFALSE},  // April
        {1980, 152, eSW_Month, swTRUE},   // May
        {1980, 152, eSW_Season, swFALSE}, // March-May
        {1980, 244, eSW_Season, swTRUE},  // June-August
        {1981, 59, eSW_Season, swTRUE},   // December 1980-February 1981
        {1980, 366, eSW_Year, swFALSE},
        {1981, 365, eSW_Year, swTRUE}
    };

    Time_init_model(ModelSim.days_in_month);

    for (k = 0; k < sw_length(cases); k++) {
        ModelSim.year = cases[k][0];
        ModelSim.doy = cases[k][1];
        Time_new_year(
            ModelSim.year, ModelSim.days_in_month, ModelSim.cum_monthdays
        );

        EXPECT_EQ(
            SW_MDL_is_output_period(
                &ModelSim, (OutPeriod) cases[k][2], firstYr, firstDoy
            ),
            (Bool) cases[k][3]
        ) << "case "
          << k;
    }

    // First output day on January 1: January-February season of the first
    // year is incomplete, the first year is complete
    ModelSim.year = 1980;
    ModelSim.doy = 60;
    Time_new_year(
        ModelSim.year, ModelSim.days_in_month, ModelSim.cum_monthdays
    );
    EXPECT_FALSE(SW_MDL_is_output_period(&ModelSim, eSW_Season, 1980, 1));

    ModelSim.doy = 366;
    EXPECT_TRUE(SW_MDL_is_output_period(&ModelSim, eSW_Year, 1980, 1));
}

#if !defined(SWNETCDF)
// Calendar-aligned rows are used by array-based output without netCDFs
TEST(TimesTest, TimesOutputRowsCalendarAligned) {
    SW_MODEL_INPUTS ModelIn{};
    SW_MODEL_SIM ModelSim{};
    size_t nrow_OUT[SW_OUTNKEYS][SW_OUTNPERIODS];
    size_t nrow;
    size_t nWritten[SW_OUTNPERIODS];
    size_t prevRow[SW_OUTNPERIODS];
    size_t row;
    size_t expRows[SW_OUTNPERIODS];
    const Bool use_OutPeriod[SW_OUTNPERIODS] = {
        swTRUE, swTRUE, swTRUE, swTRUE, swTRUE
    };
    const size_t ncol = 3; // up to two time columns and one value column
    const double fillValue = -1.;
    std::vector<double> outArray[SW_OUTNPERIODS];
    double expYear;
    double expPeriod;
    TimeInt year;
    TimeInt doy;
    TimeInt k;
    TimeInt nYears;
    OutPeriod pd;

    // {StartYear, StartDoy, EndYear, EndDoy}
    const TimeInt cases[][4] = {
        {1980, 1, 1982, 365},   // complete years (every row is written)
        {1980, 100, 1982, 365}, // delayed start in a leap year
        {1981, 340, 1983, 300}, // delayed start and early end
        {1980, 300, 1981, 50},  // no complete year
        {1980, 366, 1980, 366}, // single day
        {1983, 1, 1983, 365}    // single complete year
    };

    for (k = 0; k < sw_length(cases); k++) {
        ModelIn.startyr = cases[k][0];
        ModelIn.startstart = cases[k][1];
        ModelIn.firstSimDoy = cases[k][1];
        ModelIn.endyr = cases[k][2];
        ModelIn.endend = cases[k][3];

        // Rows: all periods of the calendar years
        nYears = ModelIn.endyr - ModelIn.startyr + 1;
        // (weeks per year: heptads 53; pentads 73, or 74 in leap years)
        expRows[eSW_Day] = 0;
        expRows[eSW_Week] = 0;
        for (year = ModelIn.startyr; year <= ModelIn.endyr; year++) {
            expRows[eSW_Day] += Time_get_lastdoy_y(year);
            expRows[eSW_Week] += doy2week(Time_get_lastdoy_y(year)) + 1;
        }
        expRows[eSW_Month] = (size_t) nYears * MAX_MONTHS;
        expRows[eSW_Season] = ((size_t) nYears * MAX_SEASONS) - 1;
        expRows[eSW_Year] = nYears;

        SW_OUT_set_nrow(&ModelIn, use_OutPeriod, nrow_OUT);

        ForEachOutPeriod(pd) {
            nrow = nrow_OUT[eSW_Temp][pd];
            EXPECT_EQ(nrow, expRows[pd]) << "case " << k << ", period " << pd;

            outArray[pd].assign(nrow * ncol, 0.);
            SW_OUT_init_outarray(
                outArray[pd].data(), nrow, ncol, pd, ModelIn.startyr, fillValue
            );
            nWritten[pd] = 0;
            prevRow[pd] = 0;
        }

        // Written periods (as SW_OUT_new_day()) are in their calendar rows
        ModelSim = SW_MODEL_SIM{};
        ModelSim.inSpinup = swFALSE;
        Time_init_model(ModelSim.days_in_month);

        for (year = ModelIn.startyr; year <= ModelIn.endyr; year++) {
            ModelSim.year = year;
            SW_MDL_new_year(&ModelIn, &ModelSim);

            for (doy = ModelSim.firstdoy; doy <= ModelSim.lastdoy; doy++) {
                ModelSim.doy = doy;
                SW_MDL_new_day(&ModelSim);

                ForEachOutPeriod(pd) {
                    const bool isEndOfPeriod =
                        pd == eSW_Day || ModelSim.endperiod[pd] != swFALSE;
                    const bool isOutputPeriod =
                        SW_MDL_is_output_period(
                            &ModelSim, pd, ModelIn.startyr, ModelIn.startstart
                        ) != swFALSE;

                    if (!isEndOfPeriod || !isOutputPeriod) {
                        continue;
                    }

                    nrow = nrow_OUT[eSW_Temp][pd];
                    row = SW_OUT_calendar_row(pd, ModelIn.startyr, year, doy);

                    ASSERT_LT(row, nrow) << "case " << k << ", period " << pd;
                    if (nWritten[pd] > 0) {
                        EXPECT_GT(row, prevRow[pd])
                            << "case " << k << ", period " << pd;
                    }
                    prevRow[pd] = row;
                    nWritten[pd]++;

                    // Time columns of the row (as get_outvalleader())
                    expYear =
                        (pd == eSW_Season && ModelSim.season == eSW_Winter) ?
                            year - 1 :
                            year;
                    switch (pd) {
                    case eSW_Day:
                        expPeriod = doy;
                        break;
                    case eSW_Week:
                        expPeriod = ModelSim.week + 1;
                        break;
                    case eSW_Month:
                        expPeriod = ModelSim.month + 1;
                        break;
                    default:
                        expPeriod = ModelSim.season + 1;
                        break;
                    }

                    EXPECT_DOUBLE_EQ(outArray[pd][row], expYear)
                        << "case " << k << ", period " << pd << ", row " << row;
                    if (ncol_TimeOUT[pd] > 1) {
                        EXPECT_DOUBLE_EQ(outArray[pd][row + nrow], expPeriod)
                            << "case " << k << ", period " << pd << ", row "
                            << row;
                    }
                    EXPECT_DOUBLE_EQ(
                        outArray[pd][row + nrow * (ncol - 1)], fillValue
                    );
                }
            }
        }

        // Complete calendar years: every row is written
        if (k == 0) {
            ForEachOutPeriod(pd) {
                EXPECT_EQ(nWritten[pd], nrow_OUT[eSW_Temp][pd])
                    << "period " << pd;
            }
        }
    }
}
#endif // !SWNETCDF

TEST(TimesTest, TimeTracking) {
    SW_WALLTIME wt;
    WallTimeSpec start;
    Bool ok;
    int k;
    int const n_runs = 10;
    LOG_INFO LogInfo;


    // Time difference between start and stop
    set_walltime(&start, &ok);
    // ... do some work
    if (ok != 0u) {
        EXPECT_GE(diff_walltime(start, ok), 0.);
    }

    EXPECT_DOUBLE_EQ(diff_walltime(start, swFALSE), -1.);


    // Time tracking
    SW_WT_StartTime(&wt);

    for (k = 0; k < n_runs; k++) {
        set_walltime(&start, &ok);
        // ... do some work
        SW_WT_TimeRun(start, ok, TIME_COMPUTE, &wt);
    }

    // Time reporting
    sw_init_logs(NULL, &LogInfo);
    LogInfo.QuietMode = swTRUE;
    SW_WT_ReportTime(wt, &LogInfo);

    if (wt.has_walltime != 0u) {
        EXPECT_EQ(wt.nTimedRuns, n_runs);
    } else {
        EXPECT_EQ(wt.nTimedRuns, 0);
    }
}
} // namespace
