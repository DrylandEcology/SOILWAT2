#if defined(SWNETCDF)
#include "include/generic.h"             // for Bool, swFALSE, swTRUE
#include "include/myMemory.h"            // for Str_Dup
#include "include/SW_datastructs.h"      // for LOG_INFO, SW_NETCDF_OUT
#include "include/SW_Defines.h"          // for OutPeriod, TimeInt, eSW_Day
#include "include/SW_Main_lib.h"         // for sw_init_logs
#include "include/SW_netCDF_General.h"   // for SW_NC_alloc_req
#include "include/SW_netCDF_Output.h"    // for SW_NCOUT_calc_numTimeDays, ...
#include "include/Times.h"               // for isleapyear, Time_get_lastdoy_y
#include "tests/gtests/sw_testhelpers.h" // for sw_length
#include "gmock/gmock.h"                 // for HasSubstr
#include "gtest/gtest.h"                 // for Message, TestPartResult, Test
#include <stdio.h>                       // for NULL, size_t
#include <stdlib.h>                      // for free

using ::testing::HasSubstr;

namespace {
/** Relative position of coordinate values at midpoint of cells
    (see `COORDS_AT_MIDPOINT` in "SW_netCDF_Output.c") */
const int posTimeAtMidpoint = 0;

// Years with a non-leap century year, leap years, and non-leap years
const TimeInt testYears[] = {1900, 1980, 1981, 2000};

/**
@brief Number of days from January 1 to March 1 of `yr`,
    i.e., days before the first seasonal time step of a year
*/
double daysFromJan1ToMar1(TimeInt yr) {
    return 31. + ((isleapyear(yr) != 0u) ? 29. : 28.);
}

/**
@brief Number of days from January 1 of `fromYr` to January 1 of `toYr`
*/
unsigned int daysFromJan1ToJan1(TimeInt fromYr, TimeInt toYr) {
    unsigned int res = 0;
    TimeInt yr;

    for (yr = fromYr; yr < toYr; yr++) {
        res += Time_get_lastdoy_y(yr);
    }

    return res;
}

/**
@brief Number of time steps of output period `pd` for complete years
    `fromYr` to `toYr - 1` (as calculated by `SW_NCOUT_calc_timeSize()`)
*/
size_t timeSizeOfCompleteYears(OutPeriod pd, TimeInt fromYr, TimeInt toYr) {
    size_t res = 0;

    if (pd == eSW_Day) {
        res = (size_t) daysFromJan1ToJan1(fromYr, toYr);
    } else if (pd == eSW_Week) {
        // Each year has complete weeks and a partial last week, e.g.,
        // 53 heptad weeks; 73 (non-leap) or 74 (leap year) pentad weeks
        res = (size_t) SW_NCOUT_calc_weeks(fromYr, toYr);
    } else {
        res = (size_t) outTimes[pd] * (size_t) (toYr - fromYr);
    }

    return res;
}

// Test that time bounds are contiguous and cover complete years
TEST(NCOutTest, NCOutTimeBoundsOfCompleteYears) {
    OutPeriod pd;
    TimeInt startYr;
    size_t timeSize;
    size_t index;
    unsigned int k;
    const TimeInt numYears = 3;

    double startTime;
    double bndsVals[3 * MAX_DAYS * 2] = {0.};
    double dimVarVals[3 * MAX_DAYS] = {0.};

    for (k = 0; k < sw_length(testYears); k++) {
        startYr = testYears[k];

        ForEachOutPeriod(pd) {
            timeSize = timeSizeOfCompleteYears(pd, startYr, startYr + numYears);
            startTime = 0.;

            SW_NCOUT_calc_numTimeDays(
                timeSize,
                pd,
                startYr,
                posTimeAtMidpoint,
                swFALSE, // do not add days before the simulation start year
                bndsVals,
                dimVarVals,
                &startTime
            );

            // Bounds of consecutive time steps are contiguous
            // and time values are located at the midpoint of their bounds
            for (index = 0; index < timeSize; index++) {
                EXPECT_GT(bndsVals[index * 2 + 1], bndsVals[index * 2])
                    << "period = " << pd << ", year = " << startYr;

                if (index > 0) {
                    EXPECT_DOUBLE_EQ(
                        bndsVals[index * 2], bndsVals[(index - 1) * 2 + 1]
                    ) << "period = "
                      << pd << ", year = " << startYr;
                }

                EXPECT_DOUBLE_EQ(
                    dimVarVals[index],
                    (bndsVals[index * 2] + bndsVals[index * 2 + 1]) / 2.
                ) << "period = "
                  << pd << ", year = " << startYr;
            }

            // Time steps of daily, weekly, monthly, and yearly periods
            // cover complete calendar years;
            // seasonal time steps start with spring (March 1) and, thus,
            // are shifted by January and February of the first year
            if (pd == eSW_Season) {
                EXPECT_DOUBLE_EQ(
                    startTime,
                    (double) daysFromJan1ToJan1(startYr, startYr + numYears) -
                        daysFromJan1ToMar1(startYr) +
                        daysFromJan1ToMar1(startYr + numYears)
                ) << "year = "
                  << startYr;
            } else {
                EXPECT_DOUBLE_EQ(
                    bndsVals[(timeSize - 1) * 2 + 1],
                    (double) daysFromJan1ToJan1(startYr, startYr + numYears)
                ) << "period = "
                  << pd << ", year = " << startYr;
            }
        }
    }
}

// Test lengths of seasonal time steps
TEST(NCOutTest, NCOutTimeSeasonalSteps) {
    TimeInt startYr;
    TimeInt winterYr;
    size_t index;
    unsigned int k;
    const TimeInt numYears = 2;
    const size_t timeSize = (size_t) SW_OUTNSEASONS * numYears;

    double startTime;
    double bndsVals[SW_OUTNSEASONS * 2 * 2] = {0.};
    // Spring (Mar-May), summer (Jun-Aug), fall (Sep-Nov), winter (Dec-Feb)
    const double expDays[] = {
        SW_NDAYSINSPRING, SW_NDAYSINSUMMER, SW_NDAYSINFALL, SW_NDAYSINWINTER
    };
    double expNumDays;

    for (k = 0; k < sw_length(testYears); k++) {
        startYr = testYears[k];
        startTime = 0.;

        SW_NCOUT_calc_numTimeDays(
            timeSize,
            eSW_Season,
            startYr,
            posTimeAtMidpoint,
            swFALSE, // do not add days before the simulation start year
            bndsVals,
            NULL,
            &startTime
        );

        for (index = 0; index < timeSize; index++) {
            expNumDays = expDays[index % SW_OUTNSEASONS];

            if (index % SW_OUTNSEASONS == (size_t) eSW_Winter) {
                // February of a winter season belongs to the next year
                winterYr = (TimeInt) (startYr + index / SW_OUTNSEASONS + 1);
                expNumDays += (isleapyear(winterYr) != 0u) ? 1. : 0.;
            }

            EXPECT_DOUBLE_EQ(
                bndsVals[index * 2 + 1] - bndsVals[index * 2], expNumDays
            ) << "season index = "
              << index << ", year = " << startYr;
        }
    }
}

// Test number of days between the base calendar year and
// the first reported time step of the simulation start year
TEST(NCOutTest, NCOutTimeDaysBeforeSimulationStart) {
    OutPeriod pd;
    TimeInt startYr;
    TimeInt baseYr;
    size_t timeSize;
    unsigned int k;
    unsigned int k2;
    const TimeInt numYearStartOffset[] = {0, 10};

    double startTime;
    double expStartTime;

    for (k = 0; k < sw_length(testYears); k++) {
        startYr = testYears[k];

        for (k2 = 0; k2 < sw_length(numYearStartOffset); k2++) {
            baseYr = startYr - numYearStartOffset[k2];

            ForEachOutPeriod(pd) {
                timeSize = timeSizeOfCompleteYears(pd, baseYr, startYr);
                startTime = 0.;

                SW_NCOUT_calc_numTimeDays(
                    timeSize,
                    pd,
                    baseYr,
                    0,      // unused
                    swTRUE, // add days before the simulation start year
                    NULL,
                    NULL,
                    &startTime
                );

                // The first time step of daily, weekly, monthly, and yearly
                // periods starts on January 1 of the simulation start year
                // whereas the first seasonal time step starts on March 1
                // (January and February belong to an incomplete winter
                // that is not reported)
                expStartTime = (double) daysFromJan1ToJan1(baseYr, startYr);

                if (pd == eSW_Season) {
                    expStartTime += daysFromJan1ToMar1(startYr);
                }

                EXPECT_DOUBLE_EQ(startTime, expStartTime)
                    << "period = " << pd << ", base year = " << baseYr
                    << ", start year = " << startYr;
            }
        }
    }
}

// Test that trimmed monthly and seasonal time sizes count only complete
// time steps (also January) and that time sizes of files add up
TEST(NCOutTest, NCOutTimeSizeTrimmedLastYear) {
    SW_DOMAIN SW_Domain;
    TimeInt numDaysInMonth[MAX_MONTHS] = {0};
    TimeInt cumDaysInMonth[MAX_MONTHS] = {0};
    // Last day: end of January, February 1, mid-February, end of February
    const TimeInt testEndDoys[] = {31, 32, 50, 59};
    // Stride 1 and 2: the last year starts a new file; stride 3: one file
    const unsigned int testStrides[] = {1, 2, 3};
    const OutPeriod testPds[] = {eSW_Month, eSW_Season};
    unsigned int k;
    unsigned int s;
    unsigned int p;
    unsigned int rangeStart;
    unsigned int rangeEnd;
    size_t expTimeSize;
    size_t sumTimeSize;
    OutPeriod pd;

    SW_Domain.startyr = 1984;
    SW_Domain.endyr = 1986; // not a leap year: February ends on day 59

    for (k = 0; k < sw_length(testEndDoys); k++) {
        SW_Domain.endend = testEndDoys[k];

        for (p = 0; p < sw_length(testPds); p++) {
            pd = testPds[p];

            if (pd == eSW_Month) {
                // 1984-1985 and January (February) of 1986 if complete
                expTimeSize = 24U + ((SW_Domain.endend >= 31) ? 1U : 0U) +
                              ((SW_Domain.endend >= 59) ? 1U : 0U);
            } else {
                // Spring 1984 to autumn 1985 and winter 1985/86 if complete
                expTimeSize = 7U + ((SW_Domain.endend >= 59) ? 1U : 0U);
            }

            for (s = 0; s < sw_length(testStrides); s++) {
                // Year ranges of files as in `SW_NCOUT_create_output_files()`
                sumTimeSize = 0;
                rangeStart = SW_Domain.startyr;
                while (rangeStart <= SW_Domain.endyr) {
                    rangeEnd = rangeStart + testStrides[s];
                    if (rangeEnd > SW_Domain.endyr) {
                        rangeEnd = SW_Domain.endyr + 1;
                    }

                    sumTimeSize += SW_NCOUT_calc_timeSize(
                        &SW_Domain,
                        rangeStart,
                        rangeEnd,
                        outTimes[pd],
                        swTRUE,
                        pd,
                        numDaysInMonth,
                        cumDaysInMonth
                    );

                    rangeStart = rangeEnd;
                }

                EXPECT_EQ(sumTimeSize, expTimeSize)
                    << "period = " << pd << ", endend = " << SW_Domain.endend
                    << ", stride = " << testStrides[s];
            }
        }
    }
}

// Test that the copy of netCDF output information copies values and strings
TEST(NCOutTest, NCOutDeepCopyValuesAndStrings) {
    LOG_INFO LogInfo;
    SW_NETCDF_OUT src{};
    SW_NETCDF_OUT dest{};
    char *srcTitle = NULL;

    sw_init_logs(NULL, &LogInfo);
    SW_NCOUT_init_ptrs(&src);

    // Values that differ from the defaults set by `SW_NCOUT_init_ptrs()`
    src.strideOutYears = 10;
    src.deflateLevel = 5;
    src.trimOutToSimTime = swFALSE;
    src.enableExpSimTime = swTRUE;
    src.expandFromPrevRun = swTRUE;
    src.posTimeInBnds = 1;
    src.posVerticalInBnds = 0;
    src.crs_projsc.standard_parallel[0] = 29.5;
    src.crs_projsc.standard_parallel[1] = 45.5;
    src.fileTimeChunk[eSW_Temp][eSW_Day] = 7;
    src.outPdHasActVar[eSW_Temp][eSW_Day] = swTRUE;

    // Strings (`comment` remains NULL)
    src.title = Str_Dup("title", &LogInfo);
    src.crs_projsc.crs_wkt = Str_Dup("wkt", &LogInfo);
    src.geo_XAxisName = Str_Dup("lon", &LogInfo);
    src.siteName = Str_Dup("site", &LogInfo);
    ASSERT_EQ(LogInfo.stopRun, swFALSE);
    srcTitle = src.title;

    SW_NCOUT_deepCopy(&src, &dest, &LogInfo);
    EXPECT_EQ(LogInfo.stopRun, swFALSE);

    EXPECT_EQ(dest.strideOutYears, 10);
    EXPECT_EQ(dest.deflateLevel, 5);
    EXPECT_EQ(dest.trimOutToSimTime, swFALSE);
    EXPECT_EQ(dest.enableExpSimTime, swTRUE);
    EXPECT_EQ(dest.expandFromPrevRun, swTRUE);
    EXPECT_EQ(dest.posTimeInBnds, 1);
    EXPECT_EQ(dest.posVerticalInBnds, 0);
    EXPECT_DOUBLE_EQ(dest.crs_projsc.standard_parallel[0], 29.5);
    EXPECT_DOUBLE_EQ(dest.crs_projsc.standard_parallel[1], 45.5);
    EXPECT_EQ(dest.fileTimeChunk[eSW_Temp][eSW_Day], 7U);
    EXPECT_EQ(dest.outPdHasActVar[eSW_Temp][eSW_Day], swTRUE);

    // Strings are equal but owned by the destination
    EXPECT_STREQ(dest.title, "title");
    EXPECT_NE(dest.title, src.title);
    EXPECT_STREQ(dest.crs_projsc.crs_wkt, "wkt");
    EXPECT_NE(dest.crs_projsc.crs_wkt, src.crs_projsc.crs_wkt);
    EXPECT_STREQ(dest.geo_XAxisName, "lon");
    EXPECT_NE(dest.geo_XAxisName, src.geo_XAxisName);
    EXPECT_STREQ(dest.siteName, "site");
    EXPECT_NE(dest.siteName, src.siteName);
    EXPECT_EQ(dest.comment, nullptr);

    // Source is unchanged
    EXPECT_EQ(src.title, srcTitle);
    EXPECT_STREQ(src.title, "title");

    SW_NCOUT_deconstruct(&dest);
    SW_NCOUT_deconstruct(&src);
}

// Test that the copy of netCDF output information refuses per-key information
TEST(NCOutTest, NCOutDeepCopyRefusesPerKeyInfo) {
    LOG_INFO LogInfo;
    SW_NETCDF_OUT src{};
    SW_NETCDF_OUT dest{};

    sw_init_logs(NULL, &LogInfo);
    SW_NCOUT_init_ptrs(&src);

    src.title = Str_Dup("title", &LogInfo);
    SW_NC_alloc_req(&src.reqOutputVars[eSW_Temp], 2, &LogInfo);
    ASSERT_EQ(LogInfo.stopRun, swFALSE);

    SW_NCOUT_deepCopy(&src, &dest, &LogInfo);
    EXPECT_EQ(LogInfo.stopRun, swTRUE);
    EXPECT_THAT(LogInfo.errorMsg, HasSubstr("is not supported"));

    // Destination holds no pointer to memory of the source
    EXPECT_EQ(dest.reqOutputVars[eSW_Temp], nullptr);
    EXPECT_EQ(dest.title, nullptr);

    SW_NCOUT_deconstruct(&dest);

    free(src.reqOutputVars[eSW_Temp]);
    src.reqOutputVars[eSW_Temp] = NULL;
    SW_NCOUT_deconstruct(&src);
}
} // namespace

#endif // SWNETCDF
