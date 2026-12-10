#include "include/generic.h"        // for GT, fmin
#include "include/myMemory.h"       // for Str_Dup
#include "include/SW_datastructs.h" // for LOG_INFO, SW_MARKOV_INPUTS, SW_NFILES
#include "include/SW_Defines.h"     // for sw_random_t
#include "include/SW_Files.h"       // for SW_F_deconstruct, eMarkovCov
#include "include/SW_Main_lib.h"    // for sw_fail_on_error, sw_init_logs
#include "include/SW_Markov.h"      // for SW_MKV_deconstruct, SW_MKV_init_...
#include "include/SW_Weather.h"     // for wgMKV
#include "gmock/gmock.h"            // for HasSubstr, MakePredicateFormatte...
#include "gtest/gtest.h"            // for Test, Message, TestPartResult, Po...
#include <stdio.h>                  // for NULL, size_t
#include <stdlib.h>                 // for free

using ::testing::HasSubstr;

// NOLINTBEGIN(cppcoreguidelines-avoid-non-const-global-variables)
extern void (*test_mvnorm)(double *, double *, double, double, double, double, double, sw_random_t *, LOG_INFO *);
extern void (*test_temp_correct_wetdry)(
    double *, double *, double, double, double, double, double
);
extern void (*test_impute_values_mean)(IntU, IntU, double[]);
extern IntU (*test_count_and_impute_values_mean)(IntU, IntU, double[], Bool);
extern IntU (*test_impute_v_cov_values_mean)(
    IntU, double[MAX_WEEKS][2][2], IntU, IntU, Bool
);
extern IntU (*test_impute_u_cov_values_mean)(
    IntU, double[MAX_WEEKS][2], IntU, Bool
);

// NOLINTEND(cppcoreguidelines-avoid-non-const-global-variables)

namespace {
// Test the SW_MARKOV_INPUTS constructor 'SW_MKV_construct'
TEST(WeatherGeneratorTest, WeatherGeneratorConstructor) {
    SW_MARKOV_INPUTS SW_MarkovIn;

    LOG_INFO LogInfo;
    // Initialize logs and silence warn/error reporting
    sw_init_logs(NULL, &LogInfo);

    size_t const rng_seed = 8;

    SW_MKV_construct(rng_seed, &SW_MarkovIn);
    allocateMKV(&SW_MarkovIn, &LogInfo);
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    // Check that at least first array elements are initialized to zero
    EXPECT_DOUBLE_EQ(0., SW_MarkovIn.wetprob[0]);
    EXPECT_DOUBLE_EQ(0., SW_MarkovIn.dryprob[0]);
    EXPECT_DOUBLE_EQ(0., SW_MarkovIn.avg_ppt[0]);
    EXPECT_DOUBLE_EQ(0., SW_MarkovIn.std_ppt[0]);
    EXPECT_DOUBLE_EQ(0., SW_MarkovIn.cfxw[0]);
    EXPECT_DOUBLE_EQ(0., SW_MarkovIn.cfxd[0]);
    EXPECT_DOUBLE_EQ(0., SW_MarkovIn.cfnw[0]);
    EXPECT_DOUBLE_EQ(0., SW_MarkovIn.cfnd[0]);

    SW_MKV_deconstruct(&SW_MarkovIn);
}

// Check seeding of RNG for weather generator
TEST(WeatherGeneratorTest, WeatherGeneratorRNGSeeding) {
#if defined(SW_WEEKDAYS) && SW_WEEKDAYS == PENTAD
    GTEST_SKIP() << "No example weather generator inputs with pentad weeks";
#endif

    SW_MARKOV_INPUTS SW_MarkovIn;

    LOG_INFO LogInfo;
    // Initialize logs and silence warn/error reporting
    sw_init_logs(NULL, &LogInfo);

    SW_PATH_INPUTS SW_PathInput;

    short k;

    // Dummy value for SW_F_deconstruct
    Bool *readInVars[SW_NINKEYSNC];
    for (k = 0; k < SW_NINKEYSNC; k++) {
        readInVars[k] = (Bool *) Mem_Malloc(
            sizeof(Bool), "WeatherGeneratorRNGSeeding", &LogInfo
        );
        sw_fail_on_error(
            ROOT_PROC, &LogInfo
        ); // exit test program if unexpected error
        *readInVars[k] = swFALSE;
    }

    SW_F_init_ptrs(&SW_PathInput);

    SW_PathInput.txtInFiles[eMarkovCov] =
        Str_Dup("Input/mkv_covar.in", &LogInfo);
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error
    SW_PathInput.txtInFiles[eMarkovProb] =
        Str_Dup("Input/mkv_prob.in", &LogInfo);
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    size_t rng_seed;
    // Turn on Markov weather generator
    unsigned int const generateWeatherMethod = wgMKV;

    short const n = 18;
    short const seed = 42;
    short const year = 1980;
    double tmax;
    double tmin;
    double ppt;
    double *tmax0 = new double[n];
    double *tmin0 = new double[n];
    double *ppt0 = new double[n];


    //--- Generate some weather values with fixed seed ------

    // Initialize weather generator and read input files mkv_cover and mkv_prob
    rng_seed = seed;
    SW_MKV_init_ptrs(&SW_MarkovIn);
    SW_MKV_setup(
        &SW_MarkovIn,
        rng_seed,
        generateWeatherMethod,
        SW_PathInput.txtInFiles,
        &LogInfo
    );
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    ppt = 0.; // `SW_MKV_today()` uses incoming value of `ppt`

    for (k = 0; k < n; k++) {
        SW_MKV_today(
            &SW_MarkovIn, k, year, &tmax0[k], &tmin0[k], &ppt, &LogInfo
        );
        sw_fail_on_error(
            ROOT_PROC, &LogInfo
        ); // exit test program if unexpected error
        ppt0[k] = ppt;
    }

    // Reset weather generator
    SW_MKV_deconstruct(&SW_MarkovIn);


    //--- Expect that generated weather is different with time-varying seed ----
    // Initialize weather generator and read input files mkv_cover and mkv_prob
    rng_seed = 0;
    SW_MKV_init_ptrs(&SW_MarkovIn);
    SW_MKV_setup(
        &SW_MarkovIn,
        rng_seed,
        generateWeatherMethod,
        SW_PathInput.txtInFiles,
        &LogInfo
    );
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    ppt = 0.; // `SW_MKV_today()` uses incoming value of `ppt`

    for (k = 0; k < n; k++) {
        SW_MKV_today(&SW_MarkovIn, k, year, &tmax, &tmin, &ppt, &LogInfo);
        sw_fail_on_error(
            ROOT_PROC, &LogInfo
        ); // exit test program if unexpected error

        EXPECT_NE(tmax, tmax0[k]);
        EXPECT_NE(tmin, tmin0[k]);
        // ppt is different on wet days
        if (GT(ppt, 0.)) {
            EXPECT_NE(ppt, ppt0[k]);
        }
    }

    // Reset weather generator
    SW_MKV_deconstruct(&SW_MarkovIn);


    //--- Expect that generated weather is reproducible with same seed ------
    // Initialize weather generator and read input files mkv_cover and mkv_prob
    rng_seed = seed;
    SW_MKV_init_ptrs(&SW_MarkovIn);
    SW_MKV_setup(
        &SW_MarkovIn,
        rng_seed,
        generateWeatherMethod,
        SW_PathInput.txtInFiles,
        &LogInfo
    );
    sw_fail_on_error(
        ROOT_PROC, &LogInfo
    ); // exit test program if unexpected error

    ppt = 0.; // `SW_MKV_today()` uses incoming value of `ppt`

    for (k = 0; k < n; k++) {
        SW_MKV_today(&SW_MarkovIn, k, year, &tmax, &tmin, &ppt, &LogInfo);
        sw_fail_on_error(
            ROOT_PROC, &LogInfo
        ); // exit test program if unexpected error

        EXPECT_DOUBLE_EQ(tmax, tmax0[k]);
        EXPECT_DOUBLE_EQ(tmin, tmin0[k]);
        EXPECT_DOUBLE_EQ(ppt, ppt0[k]);
    }


    // Reset weather generator
    SW_MKV_deconstruct(&SW_MarkovIn);


    // Deallocate arrays
    delete[] tmax0;
    delete[] tmin0;
    delete[] ppt0;

    SW_F_deconstruct(&SW_PathInput);

    for (k = 0; k < SW_NINKEYSNC; k++) {
        free(readInVars[k]);
    }
}

// Test drawing multivariate normal variates for daily maximum/minimum temp
TEST(WeatherGeneratorTest, WeatherGeneratormvnorm) {
    SW_MARKOV_INPUTS SW_MarkovIn;

    LOG_INFO LogInfo;
    // Initialize logs and silence warn/error reporting
    sw_init_logs(NULL, &LogInfo);

    size_t const rng_seed = 9;
    short k;
    short const n = 3;
    double tmax = 0.;
    double tmin = 0.;
    double tval;

    SW_MKV_init_ptrs(&SW_MarkovIn);
    SW_MKV_construct(rng_seed, &SW_MarkovIn); // initialize markov_rng
    allocateMKV(&SW_MarkovIn, &LogInfo);

    for (k = 0; k < n; k++) {
        // Create temperature values: here with n = 3: -10, 0, +10
        tval = -10. + 10. * k;

        // Case: wtmax = wtmin, variance = 0, covar = 0 ==> input = output
        (test_mvnorm)(
            &tmax,
            &tmin,
            tval,
            tval,
            0.,
            0.,
            0.,
            &SW_MarkovIn.markov_rng,
            &LogInfo
        );
        sw_fail_on_error(
            ROOT_PROC, &LogInfo
        ); // exit test program if unexpected error
        EXPECT_DOUBLE_EQ(tmax, tval);
        EXPECT_DOUBLE_EQ(tmin, tval);
        EXPECT_DOUBLE_EQ(tmin, tmax);

        // Case: wtmax = wtmin, variance = 0, covar > 0 ==> input = output
        (test_mvnorm)(
            &tmax,
            &tmin,
            tval,
            tval,
            0.,
            0.,
            1.,
            &SW_MarkovIn.markov_rng,
            &LogInfo
        );
        sw_fail_on_error(
            ROOT_PROC, &LogInfo
        ); // exit test program if unexpected error
        EXPECT_DOUBLE_EQ(tmax, tval);
        EXPECT_DOUBLE_EQ(tmin, tval);
        EXPECT_DOUBLE_EQ(tmin, tmax);

        // Case: wtmax > wtmin, variance > 0, covar > 0 ==> tmin <= tmax
        (test_mvnorm)(
            &tmax,
            &tmin,
            tval + 1.,
            tval,
            1.,
            1.,
            1.,
            &SW_MarkovIn.markov_rng,
            &LogInfo
        );
        sw_fail_on_error(
            ROOT_PROC, &LogInfo
        ); // exit test program if unexpected error
        EXPECT_LE(tmin, tmax);

        // Case: wtmax < wtmin, variance > 0, covar > 0 ==> tmin == tmax
        (test_mvnorm)(
            &tmax,
            &tmin,
            tval - 1.,
            tval,
            1.,
            1.,
            1.,
            &SW_MarkovIn.markov_rng,
            &LogInfo
        );
        sw_fail_on_error(
            ROOT_PROC, &LogInfo
        ); // exit test program if unexpected error
        EXPECT_DOUBLE_EQ(tmin, tmax);

        SW_MKV_deconstruct(&SW_MarkovIn);
    }
}

TEST(WeatherGeneratorTest, WeatherGeneratormvnormDeathTest) {
    SW_MARKOV_INPUTS SW_MarkovIn;

    LOG_INFO LogInfo;
    // Initialize logs and silence warn/error reporting
    sw_init_logs(NULL, &LogInfo);

    size_t const rng_seed = 11;
    double tmax = 0.;
    double tmin = 0.;

    SW_MKV_init_ptrs(&SW_MarkovIn);
    SW_MKV_construct(rng_seed, &SW_MarkovIn); // initialize markov_rng
    allocateMKV(&SW_MarkovIn, &LogInfo);      // allocates memory

    // Case: (wT_covar ^ 2 / wTmax_var) > wTmin_var --> LOGERROR
    (test_mvnorm)(
        &tmax, &tmin, 0., 0., 1., 1., 2., &SW_MarkovIn.markov_rng, &LogInfo
    );
    // expect error: don't exit test program via `sw_fail_on_error(ROOT_PROC,
    // &LogInfo)`

    // Detect failure by error message
    EXPECT_THAT(LogInfo.errorMsg, HasSubstr("Bad covariance matrix"));

    SW_MKV_deconstruct(&SW_MarkovIn);
}

// Test correcting daily temperatures for wet/dry days
TEST(WeatherGeneratorTest, WeatherGeneratorWetDryTemperatureCorrection) {
    SW_MARKOV_INPUTS SW_MarkovIn;

    LOG_INFO LogInfo;
    // Initialize logs and silence warn/error reporting
    sw_init_logs(NULL, &LogInfo);

    int const rng_seed = 13;
    double tmax = 0.;
    double tmin = 0.;
    double const t0 = 0.;
    double const t10 = 10.;
    double const wet = 1.;
    double const dry = 0.;
    double const cf0 = 0.;
    double const cf_pos = 5.;
    double const cf_neg = -5.;

    SW_MKV_init_ptrs(&SW_MarkovIn);
    SW_MKV_construct(rng_seed, &SW_MarkovIn); // initialize markov_rng
    allocateMKV(&SW_MarkovIn, &LogInfo);      // allocates memory

    // Case: tmax = tmin; wet; cf_*_wet = 0 ==> input = output
    tmax = t0;
    tmin = t0;
    (test_temp_correct_wetdry)(&tmax, &tmin, wet, cf0, cf_pos, cf0, cf_pos);
    EXPECT_DOUBLE_EQ(tmin, tmax);

    // Case: tmax > tmin; wet; cf_*_wet != 0 ==> input + cf_*_wet = output
    tmax = t10;
    tmin = t0;
    (test_temp_correct_wetdry)(
        &tmax, &tmin, wet, cf_neg, cf_pos, cf_neg, cf_pos
    );
    EXPECT_DOUBLE_EQ(tmax, t10 + cf_neg);
    EXPECT_DOUBLE_EQ(tmin, t0 + cf_neg);
    EXPECT_LE(tmin, tmax);

    // Case: tmax > tmin; dry; cf_*_dry != 0 ==> input + cf_*_dry = output
    tmax = t10;
    tmin = t0;
    (test_temp_correct_wetdry)(
        &tmax, &tmin, dry, cf_neg, cf_pos, cf_neg, cf_pos
    );
    EXPECT_DOUBLE_EQ(tmax, t10 + cf_pos);
    EXPECT_DOUBLE_EQ(tmin, t0 + cf_pos);
    EXPECT_LE(tmin, tmax);

    // Case: tmax < tmin; wet; cf_*_wet > 0 ==> tmin <= tmax
    tmax = t0;
    tmin = t10;
    (test_temp_correct_wetdry)(
        &tmax, &tmin, wet, cf_pos, cf_pos, cf_pos, cf_pos
    );
    EXPECT_DOUBLE_EQ(tmax, t0 + cf_pos);
    EXPECT_DOUBLE_EQ(tmin, fmin(tmax, t10 + cf_pos));
    EXPECT_LE(tmin, tmax);

    SW_MKV_deconstruct(&SW_MarkovIn);
}

TEST(WeatherGeneratorTest, ImputeValuesMeanUsesCircularNeighbors) {
    IntU const nValues = 4;
    IntU const imputeSpan = 1;
    double const missingValue = SW_MISSING;
    double const expectedMean = 3.;
    double const expectedWrappedMean = 5.;
    double values[] = {1., missingValue, 5., 7.};
    double wrappedValues[] = {missingValue, 2., 4., 8.};

    (test_impute_values_mean)(nValues, imputeSpan, values);

    EXPECT_DOUBLE_EQ(values[0], 1.);
    EXPECT_DOUBLE_EQ(values[1], expectedMean);
    EXPECT_DOUBLE_EQ(values[2], 5.);
    EXPECT_DOUBLE_EQ(values[3], 7.);

    (test_impute_values_mean)(nValues, imputeSpan, wrappedValues);
    EXPECT_DOUBLE_EQ(wrappedValues[0], expectedWrappedMean);
}

TEST(WeatherGeneratorTest, ImputeValuesMeanLeavesUnfillableValuesMissing) {
    IntU const nValues = 4;
    IntU const imputeSpan = 1;
    IntU const shortSeriesSize = 3;
    IntU const zeroSpan = 0;
    IntU const largeSpan = nValues + 1;
    double const missingValue = SW_MISSING;
    double values[] = {1., missingValue, missingValue, 4.};
    double zeroSpanValues[] = {1., missingValue, 3.};

    (test_impute_values_mean)(nValues, imputeSpan, values);

    EXPECT_DOUBLE_EQ(values[0], 1.);
    EXPECT_TRUE(missing(values[1]));
    EXPECT_TRUE(missing(values[2]));
    EXPECT_DOUBLE_EQ(values[3], 4.);

    (test_impute_values_mean)(shortSeriesSize, zeroSpan, zeroSpanValues);
    EXPECT_TRUE(missing(zeroSpanValues[1]));

    (test_impute_values_mean)(shortSeriesSize, shortSeriesSize, zeroSpanValues);
    EXPECT_TRUE(missing(zeroSpanValues[1]));

    (test_impute_values_mean)(shortSeriesSize, largeSpan, zeroSpanValues);
    EXPECT_TRUE(missing(zeroSpanValues[1]));
}

TEST(WeatherGeneratorTest, CountAndImputeValuesMeanCountsBeforeImputation) {
    IntU const nValues = 4;
    IntU const imputeSpan = 1;
    IntU const expectedMissingCount = 1;
    double const missingValue = SW_MISSING;
    double const expectedMean = 4.;
    double values[] = {2., missingValue, 6., 8.};
    double unchangedValues[] = {2., missingValue, 6., 8.};

    EXPECT_EQ(
        (test_count_and_impute_values_mean) (nValues, imputeSpan, values, swTRUE
        ),
        expectedMissingCount
    );
    EXPECT_DOUBLE_EQ(values[1], expectedMean);

    EXPECT_EQ(
        (test_count_and_impute_values_mean) (nValues,
                                             imputeSpan,
                                             unchangedValues,
                                             swFALSE),
        expectedMissingCount
    );
    EXPECT_TRUE(missing(unchangedValues[1]));
}

TEST(WeatherGeneratorTest, ImputeVCovValuesMeanUpdatesSelectedCell) {
    IntU const imputeSpan = 1;
    IntU const row = 1;
    IntU const col = 0;
    IntU const nCovarianceVars = 2;
    IntU const expectedMissingCount = 1;
    double const missingValue = SW_MISSING;
    double const rowOffset = 100.;
    double const colOffset = 10.;
    double const previousWeekValue = 10.;
    double const nextWeekValue = 30.;
    double const expectedMean = 20.;
    double v_cov[MAX_WEEKS][2][2];

    for (IntU week = 0; week < MAX_WEEKS; week++) {
        for (IntU cellRow = 0; cellRow < nCovarianceVars; cellRow++) {
            for (IntU cellCol = 0; cellCol < nCovarianceVars; cellCol++) {
                v_cov[week][cellRow][cellCol] =
                    rowOffset * cellRow + colOffset * cellCol + week;
            }
        }
    }

    v_cov[0][row][col] = previousWeekValue;
    v_cov[1][row][col] = missingValue;
    v_cov[2][row][col] = nextWeekValue;

    EXPECT_EQ(
        (test_impute_v_cov_values_mean) (imputeSpan, v_cov, row, col, swTRUE),
        expectedMissingCount
    );
    EXPECT_DOUBLE_EQ(v_cov[1][row][col], expectedMean);
}

TEST(WeatherGeneratorTest, ImputeUCovValuesMeanUpdatesSelectedColumn) {
    IntU const imputeSpan = 1;
    IntU const col = 1;
    IntU const expectedMissingCount = 1;
    double const missingValue = SW_MISSING;
    double const colOffset = 100.;
    double const previousWeekValue = 2.;
    double const nextWeekValue = 8.;
    double const expectedMean = 5.;
    double u_cov[MAX_WEEKS][2];

    for (IntU week = 0; week < MAX_WEEKS; week++) {
        for (IntU currentCol = 0; currentCol < 2; currentCol++) {
            u_cov[week][currentCol] = colOffset * currentCol + week;
        }
    }

    u_cov[0][col] = previousWeekValue;
    u_cov[1][col] = missingValue;
    u_cov[2][col] = nextWeekValue;

    EXPECT_EQ(
        (test_impute_u_cov_values_mean) (imputeSpan, u_cov, col, swTRUE),
        expectedMissingCount
    );
    EXPECT_DOUBLE_EQ(u_cov[1][col], expectedMean);
}
} // namespace
