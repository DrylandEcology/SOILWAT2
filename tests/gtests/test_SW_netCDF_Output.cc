#if defined(SWNETCDF)
#include "include/generic.h"             // for Bool, swFALSE, swTRUE
#include "include/myMemory.h"            // for Str_Dup
#include "include/SW_datastructs.h"      // for LOG_INFO, SW_NETCDF_OUT
#include "include/SW_Defines.h"          // for OutPeriod, TimeInt, eSW_Day
#include "include/SW_Main_lib.h"         // for sw_init_logs
#include "include/SW_netCDF_General.h"   // for SW_NC_alloc_req
#include "include/SW_netCDF_Output.h"    // for SW_NCOUT_calc_numTimeDays, ...
#include "include/SW_Output.h"           // for ForEachOutKey
#include "include/Times.h"               // for isleapyear, Time_get_lastdoy_y
#include "tests/gtests/sw_testhelpers.h" // for sw_length
#include "gmock/gmock.h"                 // for HasSubstr
#include "gtest/gtest.h"                 // for Message, TestPartResult, Test
#include <netcdf.h>                      // for nc_create, NC_FILL_DOUBLE
#include <stdio.h>                       // for NULL, size_t, remove
#include <stdlib.h>                      // for free
#include <string>                        // for string, to_string
#include <vector>                        // for vector

using ::testing::ElementsAre;
using ::testing::HasSubstr;

namespace {
/** Relative position of coordinate values at midpoint of cells
    (see `COORDS_AT_MIDPOINT` in "SW_netCDF_Output.c") */
const int posTimeAtMidpoint = 0;

#if !defined(SWMPI)
/** Index of the data type among the information of an output variable
    (see `OUTPUT_TYPE` in "SW_netCDF_Output.c") */
const int outputTypeIndex = 5;
#endif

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

// Test that the time axis of an output file starts where the time axis of
// the previous file ends (but is calculated without the previous file)
TEST(NCOutTest, NCOutTimeStartOfFiles) {
    OutPeriod pd;
    TimeInt baseYr;
    TimeInt fileYr;
    unsigned int k;
    unsigned int k2;
    unsigned int file;
    const TimeInt numYearStartOffset[] = {0, 10};
    const TimeInt stride = 3;
    const unsigned int nFiles = 4;

    double endTime;

    for (k = 0; k < sw_length(testYears); k++) {
        for (k2 = 0; k2 < sw_length(numYearStartOffset); k2++) {
            baseYr = testYears[k] - numYearStartOffset[k2];

            ForEachOutPeriod(pd) {
                fileYr = testYears[k];

                // First file: January 1 (seasons: March 1) of the start year
                endTime =
                    (double) daysFromJan1ToJan1(baseYr, fileYr) +
                    ((pd == eSW_Season) ? daysFromJan1ToMar1(fileYr) : 0.);

                for (file = 0; file < nFiles; file++) {
                    EXPECT_DOUBLE_EQ(
                        SW_NCOUT_calc_file_startTime(pd, baseYr, fileYr),
                        endTime
                    ) << "period = "
                      << pd << ", base year = " << baseYr
                      << ", first year of file = " << fileYr;

                    // Advance to the end of the time axis of this file
                    SW_NCOUT_calc_numTimeDays(
                        timeSizeOfCompleteYears(pd, fileYr, fileYr + stride),
                        pd,
                        fileYr,
                        0,       // unused
                        swFALSE, // no days before the simulation start year
                        NULL,
                        NULL,
                        &endTime
                    );
                    fileYr += stride;
                }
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

#if !defined(SWMPI)
/**
@brief Write daily values of one variable and one site in time chunks of
    `nRows` rows to new netCDF files, mimicking the daily loop of a
    simulation, and read all time steps of the files back

The value of time step `i` is `100 + i`.

@param[in] nFiles Number of output files
@param[in] nFileSteps Number of time steps per file
@param[in] nRows Number of rows (time steps) of the output buffer
@param[in] timeChunk Length of the time chunks of the files
@param[in] firstStep First simulated time step (> 0: restart); it must belong
    to the first file
@param[in] nSimSteps Last simulated time step + 1
@param[in] endsWithPeriod Does the simulation end with the last time step?
    Otherwise, it ends later, within a period that is not output.
@param[in] initValue Value of all time steps of the files before the simulation
@param[out] values Values of all time steps of all files
@param[out] blockEnds Time step (across all files) after each written block
*/
void writeOutputInTimeChunks(
    unsigned int nFiles,
    size_t nFileSteps,
    size_t nRows,
    size_t timeChunk,
    size_t firstStep,
    size_t nSimSteps,
    Bool endsWithPeriod,
    double initValue,
    std::vector<double> &values,
    std::vector<size_t> &blockEnds
) {
    const int key = eSW_Temp;
    const OutPeriod pd = eSW_Day;
    const size_t nCalls = nSimSteps + ((endsWithPeriod != swFALSE) ? 0 : 1);

    LOG_INFO LogInfo;
    std::vector<SW_OUT_DOM> outDoms(1); // zero-initialized (large struct)
    SW_OUT_DOM *OutDom = outDoms.data();
    SW_NETCDF_OUT *netCDFOut = &OutDom->netCDFOutput;

    // Information about the one output variable
    Bool reqOutputVars[1] = {swTRUE};
    Bool activePeriods[SW_OUTNPERIODS] = {swFALSE};
    Bool *activeOutPeriod[1] = {activePeriods};
    char typeDouble[] = "double";
    char *varInfo[NUM_OUTPUT_INFO] = {NULL};
    char **outputVarInfo[1] = {varInfo};
    sw_converter_t *uconv[1] = {NULL}; // no unit conversion
    int varIDs[SW_OUTNPERIODS] = {0};
    int *keyVarIDs[1] = {varIDs};
    int **outVarIDs[SW_OUTNKEYS] = {NULL};

    // Output files
    std::vector<std::string> names(nFiles);
    std::vector<char *> namePtrs(nFiles);
    std::vector<size_t> fileSizes(nFiles, nFileSteps);
    std::vector<size_t> fileChunks(nFiles, timeChunk);
    const std::vector<double> initValues(nFileSteps, initValue);
    char **fileNames[SW_OUTNKEYS][SW_OUTNPERIODS] = {{NULL}};
    size_t *timeSizes[SW_OUTNPERIODS] = {NULL};
    size_t *timeChunks[SW_OUTNKEYS][SW_OUTNPERIODS] = {{NULL}};
    int openOutFileIDs[SW_OUTNKEYS][SW_OUTNPERIODS];
    int ncFileID = -1;
    int dimIDs[2] = {0};

    // Output buffer (with one additional element, see `SW_OUT_construct()`)
    std::vector<double> buffer(nRows + 1, NC_FILL_DOUBLE);
    double *p_OUT[SW_OUTNKEYS][SW_OUTNPERIODS] = {{NULL}};
    size_t irow_OUT[SW_OUTNKEYS][SW_OUTNPERIODS] = {{0}};
    Bool writeit[SW_OUTNPERIODS] = {swFALSE};

    size_t spatialStarts[NC_DIMS] = {0, 0};
    size_t spatialCounts[NC_DIMS] = {1, 0}; // one site
    size_t step;
    size_t nFilled;
    unsigned int file;
    int k;
    OutPeriod p;

    sw_init_logs(NULL, &LogInfo);

    ForEachOutKey(k) {
        ForEachOutPeriod(p) { openOutFileIDs[k][p] = -1; }
    }

    for (file = 0; file < nFiles; file++) {
        names[file] = "ncout_time_chunks_";
        names[file].append(std::to_string(file)).append(".nc");
        namePtrs[file] = names[file].data();

        ASSERT_EQ(
            nc_create(names[file].c_str(), NC_NETCDF4 | NC_CLOBBER, &ncFileID),
            NC_NOERR
        );
        ASSERT_EQ(nc_def_dim(ncFileID, "time", nFileSteps, &dimIDs[0]), 0);
        ASSERT_EQ(nc_def_dim(ncFileID, "site", 1, &dimIDs[1]), 0);
        ASSERT_EQ(
            nc_def_var(ncFileID, "x", NC_DOUBLE, 2, dimIDs, &varIDs[pd]), 0
        );
        ASSERT_EQ(
            nc_put_var_double(ncFileID, varIDs[pd], initValues.data()), 0
        );
        ASSERT_EQ(nc_close(ncFileID), NC_NOERR);
    }

    varInfo[outputTypeIndex] = typeDouble;
    activePeriods[pd] = swTRUE;

    OutDom->use[key] = swTRUE;
    OutDom->nvar_OUT[key] = 1;
    OutDom->nrow_OUT[key][pd] = nRows;
    netCDFOut->outPdHasActVar[key][pd] = swTRUE;
    netCDFOut->reqOutputVars[key] = reqOutputVars;
    netCDFOut->activeOutPeriod[key] = activeOutPeriod;
    netCDFOut->outputVarInfo[key] = outputVarInfo;
    netCDFOut->uconv[key] = uconv;

    outVarIDs[key] = keyVarIDs;
    fileNames[key][pd] = namePtrs.data();
    timeSizes[pd] = fileSizes.data();
    timeChunks[key][pd] = fileChunks.data();
    p_OUT[key][pd] = buffer.data();

    // First write position as in `SW_NCOUT_init_write_positions()`
    netCDFOut->outTempStart[key][pd] = firstStep;
    SW_NCOUT_set_block_size(
        netCDFOut, key, pd, nRows, nFiles, fileSizes.data(), fileChunks.data()
    );

    blockEnds.clear();

    for (step = firstStep; step < nCalls; step++) {
        writeit[pd] = (step < nSimSteps) ? swTRUE : swFALSE;
        if (writeit[pd] != swFALSE) {
            ASSERT_LT(irow_OUT[key][pd], nRows);
            buffer[irow_OUT[key][pd]] = 100. + (double) step;
        }
        nFilled = irow_OUT[key][pd] + ((writeit[pd] != swFALSE) ? 1 : 0);

        SW_NCOUT_write_output(
            OutDom,
            p_OUT,
            nFiles,
            1, // nSites
            1, // nActiveSites
            spatialStarts,
            spatialCounts,
            NULL, // no packed output
            NULL,
            openOutFileIDs,
            fileNames,
            outVarIDs,
            swTRUE,                                  // site domain
            (step == nCalls - 1) ? swTRUE : swFALSE, // forced final write
            writeit,
            irow_OUT,
            timeSizes,
            timeChunks,
            &LogInfo
        );
        ASSERT_EQ(LogInfo.stopRun, swFALSE) << LogInfo.errorMsg;

        // The buffer is emptied if (and only if) a block was written
        if (nFilled > 0 && irow_OUT[key][pd] == 0) {
            blockEnds.push_back(step + ((writeit[pd] != swFALSE) ? 1 : 0));
        } else {
            EXPECT_EQ(irow_OUT[key][pd], nFilled);
        }
    }

    if (openOutFileIDs[key][pd] > -1) {
        ASSERT_EQ(nc_close(openOutFileIDs[key][pd]), NC_NOERR);
    }

    values.assign(nFiles * nFileSteps, 0.);
    for (file = 0; file < nFiles; file++) {
        ASSERT_EQ(
            nc_open(names[file].c_str(), NC_NOWRITE, &ncFileID), NC_NOERR
        );
        ASSERT_EQ(
            nc_get_var_double(
                ncFileID, varIDs[pd], values.data() + (file * nFileSteps)
            ),
            NC_NOERR
        );
        ASSERT_EQ(nc_close(ncFileID), NC_NOERR);
        EXPECT_EQ(remove(names[file].c_str()), 0);
    }
}

// Test that a partly filled last time chunk writes only its filled time steps,
// i.e., no values of earlier chunks and no fill values
TEST(NCOutTest, NCOutWritePartlyFilledTimeChunk) {
    const size_t nRows = 3;
    const size_t nTotalSteps = 12; // more than simulated (untrimmed output)
    const unsigned int testNFiles[] = {1, 3};
    const double initValue = -1.; // differs from simulated and fill values
    std::vector<double> values;
    std::vector<size_t> blockEnds;
    size_t nSimSteps;
    size_t step;
    unsigned int k;
    int endsWithPeriod;

    for (k = 0; k < sw_length(testNFiles); k++) {
        for (endsWithPeriod = 0; endsWithPeriod <= 1; endsWithPeriod++) {
            // Simulation ends on the first row of the third chunk, or
            // after two complete chunks within a period that is not output
            nSimSteps = (endsWithPeriod != 0) ? 7 : 6;

            writeOutputInTimeChunks(
                testNFiles[k],
                nTotalSteps / testNFiles[k],
                nRows,
                nRows, // time chunks of the files
                0,     // first simulated time step
                nSimSteps,
                (endsWithPeriod != 0) ? swTRUE : swFALSE,
                initValue,
                values,
                blockEnds
            );
            ASSERT_FALSE(HasFatalFailure());
            ASSERT_EQ(values.size(), nTotalSteps);

            for (step = 0; step < nTotalSteps; step++) {
                EXPECT_DOUBLE_EQ(
                    values[step],
                    (step < nSimSteps) ? 100. + (double) step : initValue
                ) << "step = "
                  << step << ", files = " << testNFiles[k]
                  << ", ends with period = " << endsWithPeriod;
            }
        }
    }
}

// Test that blocks of time steps end at the boundaries of the time chunks of
// the files after a restart within a chunk and in later files
TEST(NCOutTest, NCOutWriteBlocksAlignedWithTimeChunks) {
    const unsigned int nFiles = 2;
    const size_t nFileSteps = 10;
    const size_t firstStep = 2; // within the first chunk
    const size_t nSimSteps = 18;
    const double initValue = -1.;
    std::vector<double> values;
    std::vector<size_t> blockEnds;
    size_t step;

    // Buffer holds one chunk: the first file has chunks 0-3, 4-7, and 8-9
    writeOutputInTimeChunks(
        nFiles,
        nFileSteps,
        4, // rows of the buffer
        4, // time chunks of the files
        firstStep,
        nSimSteps,
        swTRUE,
        initValue,
        values,
        blockEnds
    );
    ASSERT_FALSE(HasFatalFailure());
    EXPECT_THAT(blockEnds, ElementsAre(4, 8, 10, 14, 18));

    for (step = 0; step < nFiles * nFileSteps; step++) {
        EXPECT_DOUBLE_EQ(
            values[step],
            (step >= firstStep && step < nSimSteps) ? 100. + (double) step :
                                                      initValue
        ) << "step = "
          << step;
    }
}
#endif // !SWMPI

// Test that chunks of existing files that may slow down output are reported
// once
TEST(NCOutTest, NCOutCheckChunks) {
    const char *fileName = "Output/AET_1980_day.nc";
    const size_t runSizes[] = {100, 5, 20}; // time, y, x

    struct ChunkCase {
        size_t chunks[3]; // file: time, y, x
        Bool checkSpace;
        Bool timeMismatch;  // expected
        Bool spaceMismatch; // expected
    };

    const ChunkCase cases[] = {
        {{100, 5, 20}, swTRUE, swFALSE, swFALSE},
        {{50, 5, 20}, swTRUE, swFALSE, swFALSE}, // buffer holds two chunks
        {{101, 5, 20}, swTRUE, swTRUE, swFALSE},
        {{100, 4, 20}, swTRUE, swFALSE, swTRUE},
        {{100, 5, 21}, swTRUE, swFALSE, swTRUE},
        {{100, 4, 21}, swFALSE, swFALSE, swFALSE}, // one process
        {{365, 4, 21}, swTRUE, swTRUE, swTRUE},
        {{0, 0, 0}, swTRUE, swFALSE, swFALSE}, // unknown chunks
    };

    for (const ChunkCase &x : cases) {
        LOG_INFO LogInfo;
        Bool timeMismatch = swFALSE;
        Bool spaceMismatch = swFALSE;
        const int nWarnings = ((x.timeMismatch != swFALSE) ? 1 : 0) +
                              ((x.spaceMismatch != swFALSE) ? 1 : 0);
        int k;

        sw_init_logs(NULL, &LogInfo);

        // Second call: mismatches are not reported again
        for (k = 0; k < 2; k++) {
            SW_NCOUT_check_chunks(
                fileName,
                x.chunks,
                runSizes,
                x.checkSpace,
                swTRUE, // report
                &timeMismatch,
                &spaceMismatch,
                &LogInfo
            );
            EXPECT_EQ(timeMismatch, x.timeMismatch) << "time " << x.chunks[0];
            EXPECT_EQ(spaceMismatch, x.spaceMismatch) << "y " << x.chunks[1];
            EXPECT_EQ(LogInfo.numWarnings, nWarnings);
            EXPECT_EQ(LogInfo.stopRun, swFALSE);
        }

        if (x.timeMismatch != swFALSE) {
            EXPECT_THAT(LogInfo.warningMsgs[0], HasSubstr("'AET_1980_day.nc'"));
            EXPECT_THAT(LogInfo.warningMsgs[0], HasSubstr("new output files."));
        }
    }

    // Other processes find mismatches but do not report them
    LOG_INFO LogInfo;
    Bool timeMismatch = swFALSE;
    Bool spaceMismatch = swFALSE;
    const size_t chunks[] = {365, 4, 21};

    sw_init_logs(NULL, &LogInfo);
    SW_NCOUT_check_chunks(
        fileName,
        chunks,
        runSizes,
        swTRUE,
        swFALSE, // do not report
        &timeMismatch,
        &spaceMismatch,
        &LogInfo
    );
    EXPECT_EQ(timeMismatch, swTRUE);
    EXPECT_EQ(spaceMismatch, swTRUE);
    EXPECT_EQ(LogInfo.numWarnings, 0);
}

// Test the number of time steps of an output block
TEST(NCOutTest, NCOutSetBlockSize) {
    const int key = eSW_Temp;
    const OutPeriod pd = eSW_Day;
    const unsigned int nFiles = 3;
    const size_t timeSizes[] = {10, 10, 0};

    struct BlockCase {
        size_t nrow;       // time steps that the buffer can hold
        size_t chunk;      // length of the time chunks of the file
        unsigned int file; // next write: file
        size_t start;      // next write: time step in the file
        size_t expected;   // expected time steps of the block
    };

    const BlockCase cases[] = {
        // Buffer and chunks have the same length
        {4, 4, 0, 0, 4}, // at a boundary
        {4, 4, 0, 2, 2}, // within a chunk: up to the next boundary
        {4, 4, 0, 8, 2}, // up to the end of the file
        {4, 4, 1, 0, 4}, // next file
        // Buffer is longer than chunks
        {7, 4, 0, 0, 4},
        {7, 4, 0, 2, 6},  // across one boundary up to the next one
        {7, 4, 0, 3, 7},  // up to the end of the file (within a chunk)
        {20, 4, 0, 1, 9}, // up to the end of the file, not into the next one
        {20, 10, 1, 0, 10},
        // Buffer is shorter than chunks
        {3, 4, 0, 0, 3},
        {3, 4, 0, 3, 1}, // not across a boundary
        // Length of chunks is unknown
        {4, 0, 0, 2, 4},
        {4, 0, 0, 7, 3},
        // Nothing left to write: file without time steps, after the last file
        {4, 4, 2, 0, 4},
        {4, 4, 3, 0, 4},
    };

    std::vector<SW_NETCDF_OUT> netCDFOuts(1);
    SW_NETCDF_OUT *netCDFOut = netCDFOuts.data();

    for (const BlockCase &x : cases) {
        const size_t timeChunks[] = {x.chunk, x.chunk, x.chunk};

        netCDFOut->runOutFileIndex[key][pd] = x.file;
        netCDFOut->outTempStart[key][pd] = x.start;

        SW_NCOUT_set_block_size(
            netCDFOut, key, pd, x.nrow, nFiles, timeSizes, timeChunks
        );

        EXPECT_EQ(netCDFOut->nBlockRows[key][pd], x.expected)
            << "nrow = " << x.nrow << ", chunk = " << x.chunk
            << ", file = " << x.file << ", start = " << x.start;
    }
}
} // namespace

#endif // SWNETCDF
