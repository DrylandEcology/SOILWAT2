#include "include/generic.h"        // for GT, fmin
#include "include/myMemory.h"       // for Str_Dup
#include "include/SW_datastructs.h" // for LOG_INFO, SW_MARKOV_INPUTS, SW_NFILES
#include "include/SW_Defines.h"     // for sw_random_t
#include "include/SW_Files.h"       // for SW_F_deconstruct, eMarkovCov
#include "include/SW_Main_lib.h"    // for sw_fail_on_error, sw_init_logs
#include "include/SW_Markov.h"      // for SW_MKV_deconstruct, SW_MKV_init_...
#include "include/SW_Weather.h"     // for wgMKV
#include "include/Times.h"          // for WKDAYS
#include "tests/gtests/sw_testhelpers.h" // for WeatherFixtureTest
#include "gmock/gmock.h" // for HasSubstr, MakePredicateFormatte...
#include "gtest/gtest.h" // for Test, Message, TestPartResult, Po...
#include <stdio.h>       // for NULL, size_t
#include <stdlib.h>      // for free

using ::testing::HasSubstr;

namespace {
SW_WEATHER_HIST *estimation_weather(SW_RUN *sw_template, SW_RUN *SW_Run) {
#if defined(SWNETCDF)
    (void) SW_Run;
    return sw_template->RunIn.weathRunAllHist;
#else
    (void) sw_template;
    return SW_Run->RunIn.weathRunAllHist;
#endif
}

void estimate_weather_coefficients(
    SW_DOMAIN *SW_Domain,
    SW_RUN *sw_template,
    SW_RUN *SW_Run,
    char *typeCFTemp,
    char *imputeType,
    IntU imputeSpan,
    Bool propMissing,
    LOG_INFO *siteLogOut
) {
    LOG_INFO localSiteLog;
    LOG_INFO mainLog;
    LOG_INFO *siteLog = !isnull(siteLogOut) ? siteLogOut : &localSiteLog;
    sw_init_logs(NULL, siteLog);
    sw_init_logs(NULL, &mainLog);

    if (isnull(SW_Run->MarkovIn.wetprob)) {
        allocateMKV(&SW_Run->MarkovIn, &mainLog);
        sw_fail_on_error(ROOT_PROC, &mainLog);
    }

    SW_MKV_est_weath_gen_coeff(
        SW_Domain,
        sw_template,
        SW_Run,
        NULL,
        1,
        SW2_WET_LIMIT_CM,
        typeCFTemp,
        imputeType,
        imputeSpan,
        propMissing,
        siteLog,
        &mainLog
    );
    sw_fail_on_error(ROOT_PROC, &mainLog);
    if (isnull(siteLogOut)) {
        sw_fail_on_error(ROOT_PROC, siteLog);
    }
}

// Test the SW_MARKOV_INPUTS constructor 'SW_MKV_construct'
TEST(WeatherGeneratorTest, WeatherGeneratorConstructor) {
    SW_MARKOV_INPUTS SW_MarkovIn;

    LOG_INFO LogInfo;
    // Initialize logs and silence warn/error reporting
    sw_init_logs(NULL, &LogInfo);

    size_t const rng_seed = 8;

    SW_MKV_construct(rng_seed, &SW_MarkovIn);
    allocateMKV(&SW_MarkovIn, &LogInfo);
    sw_fail_on_error(ROOT_PROC, &LogInfo);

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

TEST_F(WeatherFixtureTest, EstimatesCoefficientsFromHistoricalWeather) {
    char typeCFTemp[] = "all";
    char imputeType[] = "none";
    const double tol = 1e-6;
    const TimeInt midYearDoy = (MAX_DAYS - 1) / 2;
    const TimeInt lastDoy = MAX_DAYS - 1;
    const TimeInt midYearWeek = MAX_WEEKS / 2;
    const TimeInt lastWeek = MAX_WEEKS - 1;

    estimate_weather_coefficients(
        &SW_Domain,
        &SW_Run_Template,
        &SW_Run,
        typeCFTemp,
        imputeType,
        0,
        swFALSE,
        NULL
    );

    EXPECT_NEAR(SW_Run.MarkovIn.wetprob[0], 0.764705, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.dryprob[0], 0.230769, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.avg_ppt[0], 0.266470, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.std_ppt[0], 0.295168, tol);

    EXPECT_NEAR(SW_Run.MarkovIn.wetprob[midYearDoy], 0.64285714, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.dryprob[midYearDoy], 0.23529412, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.avg_ppt[midYearDoy], 0.18923077, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.std_ppt[midYearDoy], 0.20155485, tol);

    EXPECT_NEAR(SW_Run.MarkovIn.wetprob[lastDoy], 0.6, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.dryprob[lastDoy], 0., tol);
    EXPECT_NEAR(SW_Run.MarkovIn.avg_ppt[lastDoy], 0.14, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.std_ppt[lastDoy], 0.06557439, tol);

#if defined(SW_WEEKDAYS) && SW_WEEKDAYS == PENTAD
    EXPECT_NEAR(SW_Run.MarkovIn.wTempMax[0], -3.106, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.wTempMin[0], -16.2137419, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.tMaxVar[0], 22.2261293, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.tMaxMinCovar[0], 24.9986851, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.tMinVar[0], 38.8892547, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfxw[0], 0.7630329, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfxd[0], -1.0849375, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfnw[0], 2.1757199, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfnd[0], -3.0936018, tol);

    EXPECT_NEAR(SW_Run.MarkovIn.wTempMax[midYearWeek], 27.43387097, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.wTempMin[midYearWeek], 6.94716129, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.tMaxVar[midYearWeek], 10.91282388, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.tMaxMinCovar[midYearWeek], 2.57863314, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.tMinVar[midYearWeek], 7.81209319, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfxw[midYearWeek], -1.18498208, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfxd[midYearWeek], 0.81145512, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfnw[midYearWeek], 1.40887046, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfnd[midYearWeek], -0.96476999, tol);

    EXPECT_NEAR(SW_Run.MarkovIn.wTempMax[lastWeek], 0.23125, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.wTempMin[lastWeek], -13.56125, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.tMaxVar[lastWeek], 25.00892679, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.tMaxMinCovar[lastWeek], 18.99623036, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.tMinVar[lastWeek], 32.76504107, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfxw[lastWeek], -3.14791667, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfxd[lastWeek], 1.88875, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfnw[lastWeek], -1.08541667, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfnd[lastWeek], 0.65125, tol);
#else
    EXPECT_NEAR(SW_Run.MarkovIn.wTempMax[0], -3.2409216, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.wTempMin[0], -16.1029032, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.tMaxVar[0], 20.1975093, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.tMaxMinCovar[0], 22.7318584, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.tMinVar[0], 37.1879632, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfxw[0], 0.6449526, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfxd[0], -0.9454419, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfnw[0], 2.0704226, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfnd[0], -3.0350513, tol);

    EXPECT_NEAR(SW_Run.MarkovIn.wTempMax[midYearWeek], 27.27834101, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.wTempMin[midYearWeek], 6.50110599, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.tMaxVar[midYearWeek], 11.40399446, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.tMaxMinCovar[midYearWeek], 3.33052036, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.tMinVar[midYearWeek], 7.69734785, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfxw[midYearWeek], -1.50245866, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfxd[midYearWeek], 0.96749232, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfnw[midYearWeek], 1.07301166, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfnd[midYearWeek], -0.69095448, tol);

    EXPECT_NEAR(SW_Run.MarkovIn.wTempMax[lastWeek], -2.24307692, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.wTempMin[lastWeek], -14.61974359, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.tMaxVar[lastWeek], 23.53115870, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.tMaxMinCovar[lastWeek], 20.07799028, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.tMinVar[lastWeek], 29.92246046, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfxw[lastWeek], -1.00344482, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfxd[lastWeek], 1.44245192, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfnw[lastWeek], 0.12583055, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfnd[lastWeek], -0.18088141, tol);
#endif
}

TEST_F(WeatherFixtureTest, EstimatesCoefficientsFromDifferentWeatherYearRange) {
    char typeCFTemp[] = "all";
    char imputeType[] = "none";
    const double tol = 1e-6;
    const TimeInt midYearDoy = (MAX_DAYS - 1) / 2;
    const TimeInt lastDoy = MAX_DAYS - 1;
    const TimeInt midYearWeek = MAX_WEEKS / 2;
    const TimeInt lastWeek = MAX_WEEKS - 1;

    SW_Domain.SW_ConstInfo.WeatherIn.estYrStart = 1980;
    SW_Domain.SW_ConstInfo.WeatherIn.estYrEnd = 1990;

    estimate_weather_coefficients(
        &SW_Domain,
        &SW_Run_Template,
        &SW_Run,
        typeCFTemp,
        imputeType,
        0,
        swFALSE,
        NULL
    );

    EXPECT_NEAR(SW_Run.MarkovIn.wetprob[0], 0.85714286, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.dryprob[0], 0., tol);
    EXPECT_NEAR(SW_Run.MarkovIn.avg_ppt[0], 0.28142857, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.std_ppt[0], 0.33047585, tol);

#if defined(SW_WEEKDAYS) && SW_WEEKDAYS == PENTAD
    EXPECT_NEAR(SW_Run.MarkovIn.wTempMax[0], -3.46054545, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.wTempMin[0], -17.60490909, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.tMaxVar[0], 29.25631266, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.tMaxMinCovar[0], 27.96547505, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.tMinVar[0], 37.86269582, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfxw[0], 0.37687879, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfxd[0], -0.45225455, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfnw[0], 1.78990909, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfnd[0], -2.14789091, tol);
#else
    EXPECT_NEAR(SW_Run.MarkovIn.wTempMax[0], -3.36818182, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.wTempMin[0], -17.07298701, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.tMaxVar[0], 26.38264402, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.tMaxMinCovar[0], 26.13120945, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.tMinVar[0], 38.46745280, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfxw[0], 0.32655391, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfxd[0], -0.41299465, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfnw[0], 1.88298701, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfnd[0], -2.38142475, tol);
#endif

    SW_Domain.SW_ConstInfo.WeatherIn.estYrStart = 1995;
    SW_Domain.SW_ConstInfo.WeatherIn.estYrEnd = 2010;

    estimate_weather_coefficients(
        &SW_Domain,
        &SW_Run_Template,
        &SW_Run,
        typeCFTemp,
        imputeType,
        0,
        swFALSE,
        NULL
    );

    EXPECT_NEAR(SW_Run.MarkovIn.wetprob[0], 0.85714286, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.dryprob[0], 0.375, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.avg_ppt[0], 0.28333333, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.std_ppt[0], 0.28913665, tol);

    EXPECT_NEAR(SW_Run.MarkovIn.wetprob[midYearDoy], 0.83333333, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.dryprob[midYearDoy], 0.2, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.avg_ppt[midYearDoy], 0.13714286, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.std_ppt[midYearDoy], 0.09673233, tol);

    EXPECT_NEAR(SW_Run.MarkovIn.wetprob[lastDoy], 0.5, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.dryprob[lastDoy], 0., tol);
    EXPECT_NEAR(SW_Run.MarkovIn.avg_ppt[lastDoy], 0.13, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.std_ppt[lastDoy], 0., tol);

#if defined(SW_WEEKDAYS) && SW_WEEKDAYS == PENTAD
    EXPECT_NEAR(SW_Run.MarkovIn.wTempMax[0], -2.7905, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.wTempMin[0], -15.04475, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.tMaxVar[0], 18.83977949, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.tMaxMinCovar[0], 23.65568873, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.tMinVar[0], 38.73723538, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfxw[0], 0.62030769, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfxd[0], -1.152, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfnw[0], 1.93417308, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfnd[0], -3.59203571, tol);

    EXPECT_NEAR(SW_Run.MarkovIn.wTempMax[midYearWeek], 27.781875, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.wTempMin[midYearWeek], 7.206625, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.tMaxVar[midYearWeek], 7.64315214, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.tMaxMinCovar[midYearWeek], 2.21538362, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.tMinVar[midYearWeek], 7.52351884, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfxw[midYearWeek], -0.86473214, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfxd[midYearWeek], 0.465625, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfnw[midYearWeek], 1.41373214, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfnd[midYearWeek], -0.76124038, tol);

    EXPECT_NEAR(SW_Run.MarkovIn.wTempMax[lastWeek], 0.715, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.wTempMin[lastWeek], -11.325, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.tMaxVar[lastWeek], 9.0465, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.tMaxMinCovar[lastWeek], 13.29216667, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.tMinVar[lastWeek], 24.3227, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfxw[lastWeek], -2.415, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfxd[lastWeek], 0.805, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfnw[lastWeek], -0.805, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfnd[lastWeek], 0.26833333, tol);
#else
    EXPECT_NEAR(SW_Run.MarkovIn.wTempMax[0], -3.04366071, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.wTempMin[0], -15.32017857, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.tMaxVar[0], 17.72359819, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.tMaxMinCovar[0], 22.06304529, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.tMinVar[0], 37.57409186, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfxw[0], 0.59957621, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfxd[0], -1.03829051, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfnw[0], 1.96736167, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfnd[0], -3.40689460, tol);

    EXPECT_NEAR(SW_Run.MarkovIn.wTempMax[midYearWeek], 27.59258929, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.wTempMin[midYearWeek], 6.94160714, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.tMaxVar[midYearWeek], 10.28785540, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.tMaxMinCovar[midYearWeek], 3.18138229, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.tMinVar[midYearWeek], 7.31541361, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfxw[midYearWeek], -1.36081151, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfxd[midYearWeek], 0.91397788, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfnw[midYearWeek], 0.82639286, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfnd[midYearWeek], -0.55503998, tol);

    EXPECT_NEAR(SW_Run.MarkovIn.wTempMax[lastWeek], -2.132, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.wTempMin[lastWeek], -13.2805, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.tMaxVar[lastWeek], 21.48170105, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.tMaxMinCovar[lastWeek], 21.40309895, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.tMinVar[lastWeek], 31.29605763, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfxw[lastWeek], -1.59, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfxd[lastWeek], 1.59, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfnw[lastWeek], -0.6405, tol);
    EXPECT_NEAR(SW_Run.MarkovIn.cfnd[lastWeek], 0.6405, tol);
#endif
}

TEST_F(
    WeatherFixtureTest, EstimatesCoefficientsWithTemperatureCorrectionModes
) {
    char allType[] = "all";
    char noneType[] = "none";
    char wetType[] = "wet";
    char dryType[] = "dry";
    char imputeType[] = "none";
    double wetMaxOffset;
    double wetMinOffset;
    double dryMaxOffset;
    double dryMinOffset;

    estimate_weather_coefficients(
        &SW_Domain,
        &SW_Run_Template,
        &SW_Run,
        allType,
        imputeType,
        0,
        swFALSE,
        NULL
    );
    wetMaxOffset = SW_Run.MarkovIn.cfxw[0];
    wetMinOffset = SW_Run.MarkovIn.cfnw[0];
    dryMaxOffset = SW_Run.MarkovIn.cfxd[0];
    dryMinOffset = SW_Run.MarkovIn.cfnd[0];

    estimate_weather_coefficients(
        &SW_Domain,
        &SW_Run_Template,
        &SW_Run,
        noneType,
        imputeType,
        0,
        swFALSE,
        NULL
    );
    EXPECT_DOUBLE_EQ(SW_Run.MarkovIn.cfxw[0], 0.);
    EXPECT_DOUBLE_EQ(SW_Run.MarkovIn.cfxd[0], 0.);
    EXPECT_DOUBLE_EQ(SW_Run.MarkovIn.cfnw[0], 0.);
    EXPECT_DOUBLE_EQ(SW_Run.MarkovIn.cfnd[0], 0.);

    estimate_weather_coefficients(
        &SW_Domain,
        &SW_Run_Template,
        &SW_Run,
        wetType,
        imputeType,
        0,
        swFALSE,
        NULL
    );
    EXPECT_DOUBLE_EQ(SW_Run.MarkovIn.cfxw[0], wetMaxOffset);
    EXPECT_DOUBLE_EQ(SW_Run.MarkovIn.cfnw[0], wetMinOffset);
    EXPECT_DOUBLE_EQ(SW_Run.MarkovIn.cfxd[0], 0.);
    EXPECT_DOUBLE_EQ(SW_Run.MarkovIn.cfnd[0], 0.);

    estimate_weather_coefficients(
        &SW_Domain,
        &SW_Run_Template,
        &SW_Run,
        dryType,
        imputeType,
        0,
        swFALSE,
        NULL
    );
    EXPECT_DOUBLE_EQ(SW_Run.MarkovIn.cfxd[0], dryMaxOffset);
    EXPECT_DOUBLE_EQ(SW_Run.MarkovIn.cfnd[0], dryMinOffset);
    EXPECT_DOUBLE_EQ(SW_Run.MarkovIn.cfxw[0], 0.);
    EXPECT_DOUBLE_EQ(SW_Run.MarkovIn.cfnw[0], 0.);
}

TEST_F(WeatherFixtureTest, MissingCoefficientsWithoutImputationLogsError) {
    char allType[] = "all";
    char noImputation[] = "none";
    const TimeInt missingTmaxDoy = 101;
    const TimeInt week = missingTmaxDoy / WKDAYS;
    const TimeInt nYears = SW_Domain.endyr - SW_Domain.startyr + 1;
    SW_WEATHER_HIST *weather = estimation_weather(&SW_Run_Template, &SW_Run);
    LOG_INFO imputeLog;

    for (TimeInt year = 0; year < nYears; year++) {
        weather[year].temp_max[missingTmaxDoy] = SW_MISSING;
    }

    estimate_weather_coefficients(
        &SW_Domain,
        &SW_Run_Template,
        &SW_Run,
        allType,
        noImputation,
        0,
        swTRUE,
        &imputeLog
    );

    EXPECT_TRUE(imputeLog.stopRun);
    EXPECT_THAT(
        imputeLog.errorMsg,
        HasSubstr("Weather-generator coefficient imputation is disabled")
    );
    EXPECT_TRUE(missing(SW_Run.MarkovIn.wTempMax[week]));
}

TEST_F(WeatherFixtureTest, ImputesCoefficientsWithMissingTemperatureAndPpt) {
    char allType[] = "all";
    char noImputation[] = "none";
    char meanImputation[] = "mean";
    const TimeInt missingTmaxDoy = 101;
    const TimeInt week = missingTmaxDoy / WKDAYS;
    const TimeInt missingPptDoy = 20;

    const TimeInt wrapDoys[] = {0, MAX_DAYS - 1};
    TimeInt wrapDoy;
    TimeInt behindDoy;
    TimeInt forwardDoy;

    SW_WEATHER_HIST *weather = estimation_weather(&SW_Run_Template, &SW_Run);
    const TimeInt nYears = SW_Domain.endyr - SW_Domain.startyr + 1;
    double *originalTmax = new double[nYears];
    double *originalPpt = new double[nYears];
    double *originalPptAtWrapDoy = new double[nYears];
    double expectedWrappedPptMean;
    double expectedTmaxMean;
    double expectedPptMean;
    double expectedTmaxMeanSpan5 = 0.;
    double expectedPptMeanSpan5 = 0.;
    LOG_INFO imputeLog;

    // Impute missing maximum temperature at a mid-series week
    // Check both impute spans of size 1 and 5 work
    for (TimeInt year = 0; year < nYears; year++) {
        originalTmax[year] = weather[year].temp_max[missingTmaxDoy];
        weather[year].temp_max[missingTmaxDoy] = SW_MISSING;
    }

    estimate_weather_coefficients(
        &SW_Domain,
        &SW_Run_Template,
        &SW_Run,
        allType,
        noImputation,
        0,
        swTRUE,
        &imputeLog
    );
    EXPECT_TRUE(imputeLog.stopRun);
    EXPECT_THAT(
        imputeLog.errorMsg,
        HasSubstr("Weather-generator coefficient imputation is disabled")
    );
    EXPECT_TRUE(missing(SW_Run.MarkovIn.wTempMax[week]));

    expectedTmaxMean = (SW_Run.MarkovIn.wTempMax[week - 1] +
                        SW_Run.MarkovIn.wTempMax[week + 1]) /
                       2.;
    for (TimeInt span = 1; span <= 5; span++) {
        expectedTmaxMeanSpan5 += SW_Run.MarkovIn.wTempMax[week - span] +
                                 SW_Run.MarkovIn.wTempMax[week + span];
    }
    expectedTmaxMeanSpan5 /= 10.;

    estimate_weather_coefficients(
        &SW_Domain,
        &SW_Run_Template,
        &SW_Run,
        allType,
        meanImputation,
        1,
        swTRUE,
        NULL
    );

    EXPECT_NEAR(SW_Run.MarkovIn.wTempMax[week], expectedTmaxMean, 1e-6);

    estimate_weather_coefficients(
        &SW_Domain,
        &SW_Run_Template,
        &SW_Run,
        allType,
        meanImputation,
        5,
        swTRUE,
        NULL
    );

    EXPECT_NEAR(SW_Run.MarkovIn.wTempMax[week], expectedTmaxMeanSpan5, 1e-6);

    for (TimeInt year = 0; year < nYears; year++) {
        weather[year].temp_max[missingTmaxDoy] = originalTmax[year];
    }

    // Impute missing precipitation means using neighboring days
    // Check both impute spans of size 1 and 5 work
    for (TimeInt year = 0; year < nYears; year++) {
        originalPpt[year] = weather[year].ppt[missingPptDoy];
        weather[year].ppt[missingPptDoy] = SW_MISSING;
    }

    estimate_weather_coefficients(
        &SW_Domain,
        &SW_Run_Template,
        &SW_Run,
        allType,
        noImputation,
        0,
        swTRUE,
        &imputeLog
    );
    EXPECT_TRUE(imputeLog.stopRun);
    EXPECT_THAT(
        imputeLog.errorMsg,
        HasSubstr("Weather-generator coefficient imputation is disabled")
    );
    EXPECT_TRUE(missing(SW_Run.MarkovIn.avg_ppt[missingPptDoy]));

    expectedPptMean = (SW_Run.MarkovIn.avg_ppt[missingPptDoy - 1] +
                       SW_Run.MarkovIn.avg_ppt[missingPptDoy + 1]) /
                      2.;
    for (TimeInt span = 1; span <= 5; span++) {
        expectedPptMeanSpan5 += SW_Run.MarkovIn.avg_ppt[missingPptDoy - span] +
                                SW_Run.MarkovIn.avg_ppt[missingPptDoy + span];
    }
    expectedPptMeanSpan5 /= 10.;

    estimate_weather_coefficients(
        &SW_Domain,
        &SW_Run_Template,
        &SW_Run,
        allType,
        meanImputation,
        1,
        swTRUE,
        NULL
    );
    EXPECT_NEAR(SW_Run.MarkovIn.avg_ppt[missingPptDoy], expectedPptMean, 1e-6);

    estimate_weather_coefficients(
        &SW_Domain,
        &SW_Run_Template,
        &SW_Run,
        allType,
        meanImputation,
        5,
        swTRUE,
        NULL
    );
    EXPECT_NEAR(
        SW_Run.MarkovIn.avg_ppt[missingPptDoy], expectedPptMeanSpan5, 1e-6
    );

    for (TimeInt year = 0; year < nYears; year++) {
        weather[year].ppt[missingPptDoy] = originalPpt[year];
    }

    // Verify span-five imputation wraps around both ends of the daily series
    for (size_t wrapIdx = 0; wrapIdx < 2; wrapIdx++) {
        wrapDoy = wrapDoys[wrapIdx]; // First or last doy

        for (TimeInt year = 0; year < nYears; year++) {
            originalPptAtWrapDoy[year] = weather[year].ppt[wrapDoy];
            weather[year].ppt[wrapDoy] = SW_MISSING;
        }
        estimate_weather_coefficients(
            &SW_Domain,
            &SW_Run_Template,
            &SW_Run,
            allType,
            noImputation,
            0,
            swTRUE,
            &imputeLog
        );
        EXPECT_TRUE(imputeLog.stopRun);
        EXPECT_THAT(
            imputeLog.errorMsg,
            HasSubstr("Weather-generator coefficient imputation is disabled")
        );
        EXPECT_TRUE(missing(SW_Run.MarkovIn.avg_ppt[wrapDoy]));

        expectedWrappedPptMean = 0.;
        for (TimeInt span = 1; span <= 5; span++) {
            behindDoy = (wrapDoy + MAX_DAYS - span) % MAX_DAYS;
            forwardDoy = (wrapDoy + span) % MAX_DAYS;
            expectedWrappedPptMean += SW_Run.MarkovIn.avg_ppt[behindDoy] +
                                      SW_Run.MarkovIn.avg_ppt[forwardDoy];
        }
        expectedWrappedPptMean /= 10.;

        estimate_weather_coefficients(
            &SW_Domain,
            &SW_Run_Template,
            &SW_Run,
            allType,
            meanImputation,
            5,
            swTRUE,
            NULL
        );

        EXPECT_NEAR(
            SW_Run.MarkovIn.avg_ppt[wrapDoy], expectedWrappedPptMean, 1e-6
        );
        for (TimeInt year = 0; year < nYears; year++) {
            weather[year].ppt[wrapDoy] = originalPptAtWrapDoy[year];
        }
    }

    delete[] originalTmax;
    delete[] originalPpt;
    delete[] originalPptAtWrapDoy;
}

TEST_F(WeatherFixtureTest, ImputesOneWeekMissingWithPropMissingFalse) {
    char allType[] = "all";
    char meanImputation[] = "mean";
    const TimeInt week = 10;
    const TimeInt firstDoy = week * WKDAYS;
    const TimeInt nYears = SW_Domain.endyr - SW_Domain.startyr + 1;
    SW_WEATHER_HIST *weather = estimation_weather(&SW_Run_Template, &SW_Run);
    double *originalTmax = new double[nYears * WKDAYS];
    double *originalTmin = new double[nYears * WKDAYS];
    LOG_INFO imputeLog;
    TimeInt year;
    TimeInt offset;
    TimeInt doy;
    size_t index;

    for (year = 0; year < nYears; year++) {
        for (offset = 0; offset < WKDAYS; offset++) {
            doy = firstDoy + offset;
            index = year * WKDAYS + offset;
            originalTmax[index] = weather[year].temp_max[doy];
            originalTmin[index] = weather[year].temp_min[doy];
        }
    }

    for (year = 0; year < nYears; year++) {
        for (offset = 0; offset < WKDAYS; offset++) {
            weather[year].temp_max[firstDoy + offset] = SW_MISSING;
        }
    }

    estimate_weather_coefficients(
        &SW_Domain,
        &SW_Run_Template,
        &SW_Run,
        allType,
        meanImputation,
        5,
        swFALSE,
        &imputeLog
    );

    EXPECT_FALSE(imputeLog.stopRun);
    EXPECT_FALSE(missing(SW_Run.MarkovIn.wTempMax[week]));
    EXPECT_FALSE(missing(SW_Run.MarkovIn.tMaxVar[week]));
    EXPECT_FALSE(missing(SW_Run.MarkovIn.tMaxMinCovar[week]));
    EXPECT_FALSE(missing(SW_Run.MarkovIn.tMinVar[week]));
    EXPECT_FALSE(missing(SW_Run.MarkovIn.cfxw[week]));
    EXPECT_FALSE(missing(SW_Run.MarkovIn.cfxd[week]));

    for (year = 0; year < nYears; year++) {
        for (offset = 0; offset < WKDAYS; offset++) {
            doy = firstDoy + offset;
            index = year * WKDAYS + offset;
            weather[year].temp_max[doy] = originalTmax[index];
            weather[year].temp_min[doy] = SW_MISSING;
        }
    }

    estimate_weather_coefficients(
        &SW_Domain,
        &SW_Run_Template,
        &SW_Run,
        allType,
        meanImputation,
        5,
        swFALSE,
        &imputeLog
    );

    EXPECT_FALSE(imputeLog.stopRun);
    EXPECT_FALSE(missing(SW_Run.MarkovIn.wTempMin[week]));
    EXPECT_FALSE(missing(SW_Run.MarkovIn.tMaxVar[week]));
    EXPECT_FALSE(missing(SW_Run.MarkovIn.tMaxMinCovar[week]));
    EXPECT_FALSE(missing(SW_Run.MarkovIn.tMinVar[week]));
    EXPECT_FALSE(missing(SW_Run.MarkovIn.cfnw[week]));
    EXPECT_FALSE(missing(SW_Run.MarkovIn.cfnd[week]));

    for (year = 0; year < nYears; year++) {
        for (offset = 0; offset < WKDAYS; offset++) {
            doy = firstDoy + offset;
            index = year * WKDAYS + offset;
            weather[year].temp_min[doy] = originalTmin[index];
            weather[year].ppt[doy] = SW_MISSING;
        }
    }

    estimate_weather_coefficients(
        &SW_Domain,
        &SW_Run_Template,
        &SW_Run,
        allType,
        meanImputation,
        5,
        swFALSE,
        &imputeLog
    );

    EXPECT_FALSE(imputeLog.stopRun);
    for (doy = firstDoy; doy < firstDoy + WKDAYS; doy++) {
        EXPECT_TRUE(missing(SW_Run.MarkovIn.wetprob[doy]));
        EXPECT_TRUE(missing(SW_Run.MarkovIn.dryprob[doy]));
        EXPECT_TRUE(missing(SW_Run.MarkovIn.avg_ppt[doy]));
        EXPECT_TRUE(missing(SW_Run.MarkovIn.std_ppt[doy]));
    }

    delete[] originalTmax;
    delete[] originalTmin;
}

TEST_F(
    WeatherFixtureTest,
    RejectsOneWeekMissingWithNoneImputationAndPropMissingFalse
) {
    char allType[] = "all";
    char noImputation[] = "none";
    const TimeInt week = 10;
    const TimeInt firstDoy = week * WKDAYS;
    const TimeInt nYears = SW_Domain.endyr - SW_Domain.startyr + 1;
    SW_WEATHER_HIST *weather = estimation_weather(&SW_Run_Template, &SW_Run);
    double *originalTmax = new double[nYears * WKDAYS];
    double *originalTmin = new double[nYears * WKDAYS];
    LOG_INFO imputeLog;
    TimeInt year;
    TimeInt offset;
    TimeInt doy;
    size_t index;

    for (year = 0; year < nYears; year++) {
        for (offset = 0; offset < WKDAYS; offset++) {
            doy = firstDoy + offset;
            index = year * WKDAYS + offset;
            originalTmax[index] = weather[year].temp_max[doy];
            originalTmin[index] = weather[year].temp_min[doy];
        }
    }

    for (year = 0; year < nYears; year++) {
        for (offset = 0; offset < WKDAYS; offset++) {
            weather[year].temp_max[firstDoy + offset] = SW_MISSING;
        }
    }

    estimate_weather_coefficients(
        &SW_Domain,
        &SW_Run_Template,
        &SW_Run,
        allType,
        noImputation,
        0,
        swFALSE,
        &imputeLog
    );

    EXPECT_TRUE(imputeLog.stopRun);
    EXPECT_THAT(
        imputeLog.errorMsg,
        HasSubstr("Weather-generator coefficient imputation is disabled")
    );
    EXPECT_TRUE(missing(SW_Run.MarkovIn.wTempMax[week]));

    for (year = 0; year < nYears; year++) {
        for (offset = 0; offset < WKDAYS; offset++) {
            doy = firstDoy + offset;
            index = year * WKDAYS + offset;
            weather[year].temp_max[doy] = originalTmax[index];
            weather[year].temp_min[doy] = SW_MISSING;
        }
    }

    estimate_weather_coefficients(
        &SW_Domain,
        &SW_Run_Template,
        &SW_Run,
        allType,
        noImputation,
        0,
        swFALSE,
        &imputeLog
    );

    EXPECT_TRUE(imputeLog.stopRun);
    EXPECT_THAT(
        imputeLog.errorMsg,
        HasSubstr("Weather-generator coefficient imputation is disabled")
    );
    EXPECT_TRUE(missing(SW_Run.MarkovIn.wTempMin[week]));

    for (year = 0; year < nYears; year++) {
        for (offset = 0; offset < WKDAYS; offset++) {
            doy = firstDoy + offset;
            index = year * WKDAYS + offset;
            weather[year].temp_min[doy] = originalTmin[index];
            weather[year].ppt[doy] = SW_MISSING;
        }
    }

    estimate_weather_coefficients(
        &SW_Domain,
        &SW_Run_Template,
        &SW_Run,
        allType,
        noImputation,
        0,
        swFALSE,
        &imputeLog
    );

    EXPECT_TRUE(imputeLog.stopRun);
    EXPECT_THAT(
        imputeLog.errorMsg,
        HasSubstr("Weather-generator coefficient imputation is disabled")
    );
    for (doy = firstDoy; doy < firstDoy + WKDAYS; doy++) {
        EXPECT_TRUE(missing(SW_Run.MarkovIn.wetprob[doy]));
        EXPECT_TRUE(missing(SW_Run.MarkovIn.dryprob[doy]));
        EXPECT_TRUE(missing(SW_Run.MarkovIn.avg_ppt[doy]));
        EXPECT_TRUE(missing(SW_Run.MarkovIn.std_ppt[doy]));
    }

    delete[] originalTmax;
    delete[] originalTmin;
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
        sw_fail_on_error(ROOT_PROC, &LogInfo);
        *readInVars[k] = swFALSE;
    }

    SW_F_init_ptrs(&SW_PathInput);

    SW_PathInput.txtInFiles[eMarkovCov] =
        Str_Dup("Input/mkv_covar.in", &LogInfo);
    sw_fail_on_error(ROOT_PROC, &LogInfo);
    SW_PathInput.txtInFiles[eMarkovProb] =
        Str_Dup("Input/mkv_prob.in", &LogInfo);
    sw_fail_on_error(ROOT_PROC, &LogInfo);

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
        swFALSE,
        swFALSE,
        SW_PathInput.txtInFiles,
        &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    ppt = 0.; // `SW_MKV_today()` uses incoming value of `ppt`

    for (k = 0; k < n; k++) {
        SW_MKV_today(
            &SW_MarkovIn, k, year, &tmax0[k], &tmin0[k], &ppt, &LogInfo
        );
        sw_fail_on_error(ROOT_PROC, &LogInfo);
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
        swFALSE,
        swFALSE,
        SW_PathInput.txtInFiles,
        &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    ppt = 0.; // `SW_MKV_today()` uses incoming value of `ppt`

    for (k = 0; k < n; k++) {
        SW_MKV_today(&SW_MarkovIn, k, year, &tmax, &tmin, &ppt, &LogInfo);
        sw_fail_on_error(ROOT_PROC, &LogInfo);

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
        swFALSE,
        swFALSE,
        SW_PathInput.txtInFiles,
        &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    ppt = 0.; // `SW_MKV_today()` uses incoming value of `ppt`

    for (k = 0; k < n; k++) {
        SW_MKV_today(&SW_MarkovIn, k, year, &tmax, &tmin, &ppt, &LogInfo);
        sw_fail_on_error(ROOT_PROC, &LogInfo);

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

TEST_F(WeatherFixtureTest, MarkovGeneratesMissingWeatherForOneYear) {
#if defined(SW_WEEKDAYS) && SW_WEEKDAYS == PENTAD
    GTEST_SKIP() << "No example weather generator inputs with pentad weeks";
#endif

    const TimeInt simYear = 1980;
    const TimeInt nYears = 1;
    SW_WEATHER_HIST *weather = SW_Run.RunIn.weathRunAllHist;

    const TimeInt expectedDoys[] = {0, 1, 2, 100, 200, 365};
    const double expectedTempMax[] = {
        -10.452655749,
        -1.363384468,
        -2.473672378,
        15.031064591,
        28.661956333,
        -1.022648566
    };
    const double expectedTempMin[] = {
        -21.084440424,
        -10.370652549,
        -20.417221743,
        0.562076991,
        9.973689073,
        -17.427782444
    };
    const double expectedPpt[] = {
        0.027082208, 0., 0., 0.294740888, 0.327515921, 0.
    };

    swtest_set_simulation_years(&SW_Domain, simYear, simYear);
    SW_Run.WeatherIn->generateWeatherMethod = 2;

    SW_MKV_deconstruct(&SW_Run.MarkovIn);
    SW_MKV_init_ptrs(&SW_Run.MarkovIn);
    SW_MKV_setup(
        &SW_Run.MarkovIn,
        SW_Run.WeatherIn->rng_seed,
        SW_Run.WeatherIn->generateWeatherMethod,
        swFALSE,
        swFALSE,
        SW_Domain.SW_PathInputs.txtInFiles,
        &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    for (TimeInt doy = 0; doy < MAX_DAYS; doy++) {
        weather[0].temp_max[doy] = SW_MISSING;
        weather[0].temp_min[doy] = SW_MISSING;
        weather[0].temp_avg[doy] = SW_MISSING;
        weather[0].ppt[doy] = SW_MISSING;
        weather[0].cloudcov_daily[doy] = SW_MISSING;
        weather[0].windspeed_daily[doy] = SW_MISSING;
        weather[0].r_humidity_daily[doy] = SW_MISSING;
        weather[0].shortWaveRad[doy] = SW_MISSING;
        weather[0].actualVaporPressure[doy] = SW_MISSING;
    }
    weather[0].finalized = swFALSE;

    SW_WTH_finalize_yearly_weather(
        &SW_Run.MarkovIn,
        SW_Run.WeatherIn,
        weather,
        &SW_Run.WeatherSim,
        SW_Domain.SW_ConstInfo.ModelSim.cum_monthdays,
        SW_Domain.SW_ConstInfo.ModelSim.days_in_month,
        SW_Domain.SW_ConstInfo.ModelSim.year,
        nYears,
        SW_Domain.startstart,
        SW_Domain.endend,
        SW_Domain.startyr,
        SW_Domain.endyr,
        SW_Run.WeatherSim.trivialScaling,
        &LogInfo
    );
    sw_fail_on_error(ROOT_PROC, &LogInfo);

    for (size_t i = 0; i < sw_length(expectedDoys); i++) {
        EXPECT_NEAR(
            weather[0].temp_max[expectedDoys[i]], expectedTempMax[i], 1e-9
        );
        EXPECT_NEAR(
            weather[0].temp_min[expectedDoys[i]], expectedTempMin[i], 1e-9
        );
        EXPECT_NEAR(weather[0].ppt[expectedDoys[i]], expectedPpt[i], 1e-9);
    }

    for (TimeInt doy = 0; doy < Time_get_lastdoy_y(simYear); doy++) {
        EXPECT_FALSE(missing(weather[0].temp_max[doy]));
        EXPECT_FALSE(missing(weather[0].temp_min[doy]));
        EXPECT_FALSE(missing(weather[0].temp_avg[doy]));
        EXPECT_FALSE(missing(weather[0].ppt[doy]));
        EXPECT_DOUBLE_EQ(
            weather[0].temp_avg[doy],
            (weather[0].temp_max[doy] + weather[0].temp_min[doy]) / 2.
        );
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
        sw_fail_on_error(ROOT_PROC, &LogInfo);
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
        sw_fail_on_error(ROOT_PROC, &LogInfo);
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
        sw_fail_on_error(ROOT_PROC, &LogInfo);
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
        sw_fail_on_error(ROOT_PROC, &LogInfo);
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
} // namespace
