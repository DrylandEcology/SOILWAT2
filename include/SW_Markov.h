/********************************************************/
/********************************************************/
/*	Source file: SW_Markov.h
 Type: header
 Application: SOILWAT - soilwater dynamics simulator
 Purpose: Definitions for Markov-generated weather
 functions.
 History:
 (9/11/01) -- INITIAL CODING - cwb
 */
/********************************************************/
/********************************************************/
#ifndef SW_MARKOV_H
#define SW_MARKOV_H

#include "include/generic.h"        // for Bool
#include "include/SW_datastructs.h" // for SW_MARKOV, LOG_INFO
#include "include/SW_Defines.h"     // for TimeInt
#include "include/SW_Weather.h"     // for SW_WEATHER_HIST
#include <stddef.h>                 // for size_t

#ifdef __cplusplus
extern "C" {
#endif

#define SW2_WET_LIMIT_CM 0.0

/* =================================================== */
/*             Global Function Declarations            */
/* --------------------------------------------------- */
void SW_MKV_construct(size_t rng_seed, SW_MARKOV_INPUTS *SW_MarkovIn);

void SW_MKV_init_ptrs(SW_MARKOV_INPUTS *SW_MarkovIn);

void allocateMKV(SW_MARKOV_INPUTS *SW_MarkovIn, LOG_INFO *LogInfo);

void deallocateMKV(SW_MARKOV_INPUTS *SW_Markov);

void SW_MKV_deconstruct(SW_MARKOV_INPUTS *SW_MarkovIn);

void copyMKV(SW_MARKOV_INPUTS *dest_MKV, SW_MARKOV_INPUTS *template_MKV);

Bool SW_MKV_read_prob(
    char *txtInFiles[], SW_MARKOV_INPUTS *SW_MarkovIn, LOG_INFO *LogInfo
);

Bool SW_MKV_read_cov(
    char *txtInFiles[], SW_MARKOV_INPUTS *SW_MarkovIn, LOG_INFO *LogInfo
);

void SW_MKV_setup(
    SW_MARKOV_INPUTS *SW_MarkovIn,
    size_t Weather_rng_seed,
    unsigned int Weather_genWeathMethod,
    Bool estWeathGenCoeff,
    Bool readNCMKVInputs,
    char *txtInFiles[],
    LOG_INFO *LogInfo
);

void SW_MKV_handle_wgen_coeffs(
    SW_DOMAIN *SW_Domain,
    SW_RUN *sw_template,
    SW_RUN *SW_Runs,
    double *tempVals,
    size_t nActiveSites,
    double wetLimitCM,
    char *typeCFTemp,
    char *imputeType,
    IntU imputeSpan,
    Bool propMissing,
    LOG_INFO *siteLogs,
    LOG_INFO *mainLogInfo
);

void SW_MKV_check_wgen_setup(SW_DOMAIN *SW_Domain, LOG_INFO *LogInfo);

void SW_MKV_check_wgen_coeffs(
    const SW_RUN *SW_Runs, size_t nSites, LOG_INFO *siteLogs
);

void SW_MKV_est_weath_gen_coeff(
    SW_DOMAIN *SW_Domain,
    SW_RUN *sw_template,
    SW_RUN *SW_Runs,
    double *tempVals,
    size_t nActiveSites,
    double wetLimitCM,
    char *typeCFTemp,
    char *imputeType,
    IntU imputeSpan,
    Bool propMissing,
    LOG_INFO *siteLogs,
    LOG_INFO *mainLogInfo
);

void SW_MKV_today(
    SW_MARKOV_INPUTS *SW_MarkovIn,
    TimeInt doy0,
    TimeInt year,
    double *tmax,
    double *tmin,
    double *rain,
    LOG_INFO *LogInfo
);


#ifdef SWDEBUG
// Test hooks: function pointers to static functions, defined in the source
// file (declared here so that the compiler checks the signatures)
// NOLINTBEGIN(cppcoreguidelines-avoid-non-const-global-variables)
extern void (*test_temp_correct_wetdry)(
    double *, double *, double, double, double, double, double
);
extern void (*test_mvnorm)(double *, double *, double, double, double, double, double, sw_random_t *, LOG_INFO *);
extern void (*test_impute_values_mean)(IntU, IntU, double[]);
extern IntU (*test_count_and_impute_values_mean)(IntU, IntU, double[], Bool);
// NOLINTEND(cppcoreguidelines-avoid-non-const-global-variables)
#endif


#ifdef __cplusplus
}
#endif

#endif
