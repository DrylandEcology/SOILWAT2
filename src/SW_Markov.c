/********************************************************/
/********************************************************/
/*  Source file: Markov.c
 *  Type: module; used by Weather.c
 *
 *  Application: SOILWAT - soilwater dynamics simulator
 *  Purpose: Read / write and otherwise manage the markov
 *           weather generation information.
 *  History:
 *     (8/28/01) -- INITIAL CODING - cwb
 *    12/02 - IMPORTANT CHANGE - cwb
 *          refer to comments in Times.h regarding base0
 06/27/2013	(drs)	closed open files if LogError() with LOGERROR is called
 in SW_MKV_read_prob(), SW_MKV_read_cov()
 */
/********************************************************/
/********************************************************/


/* =================================================== */
/*                INCLUDES / DEFINES                   */
/* --------------------------------------------------- */
#include "include/SW_Markov.h"      // for SW_MKV_construct, SW_MKV_deconst...
#include "include/filefuncs.h"      // for LogError, CloseFile, GetALine
#include "include/generic.h"        // for LOGERROR, swFALSE, GT
#include "include/myMemory.h"       // for Mem_Calloc, Mem_Copy
#include "include/rands.h"          // for RandNorm, RandSeed, RandUni
#include "include/SW_datastructs.h" // for SW_MARKOV_INPUTS, LOG_INFO
#include "include/SW_Defines.h"     // for MAX_DAYS, MAX_FILENAMESIZE, TimeInt
#include "include/SW_Files.h"       // for eMarkovCov, eMarkovProb
#include "include/SW_Weather.h"     // for wgMKV
#include "include/Times.h"          // for doy2week, WKDAYS
#include <math.h>                   // for isfinite
#include <stdio.h>                  // for NULL, sscanf, FILE, size_t
#include <stdlib.h>                 // for free

#if defined(SWNETCDF)
#include "include/SW_netCDF_Input.h" // for SW_NCIN_read_inputs

#if defined(SWMPI)
#include "include/SW_MPI.h" // for SW_MPI_setup_fail
#endif
#endif

/* =================================================== */
/*             Local Function Definitions              */
/* --------------------------------------------------- */

/**
@brief Adjust average maximum/minimum daily temperature for whether day is
     wet or dry

This function accounts for the situation such as daily maximum temperature
being reduced on wet days compared to average (e.g., clouds prevent warming
during daylight hours) and such as daily minimum temperature being increased
on wet days compared to average (e.g., clouds prevent radiative losses
during the night).

All temperature values are in units of degree Celsius.

@param tmax The average daily maximum temperature to be corrected
    (as produced by `mvnorm`).
@param tmin The average daily minimum temperature to be corrected
    (as produced by `mvnorm`).
@param rain Today's rain amount.
@param cfmax_wet The additive correction factor for maximum temperature on a
    wet day.
@param cfmax_dry The additive correction factor for maximum temperature on a
    dry day.
@param cfmin_wet The additive correction factor for minimum temperature on a
    wet day.
@param cfmin_dry The additive correction factor for minimum temperature on a
    dry day.

@return tmax The corrected maximum temperature, i.e., tmax + cfmax.
@return tmin The corrected minimum temperature, i.e., tmin + cfmin.
*/
static void temp_correct_wetdry(
    double *tmax,
    double *tmin,
    double rain,
    double cfmax_wet,
    double cfmax_dry,
    double cfmin_wet,
    double cfmin_dry
) {

    if (GT(rain, 0.)) {
        // today is wet: use wet-day correction factors
        *tmax = *tmax + cfmax_wet;
        *tmin = fmin(*tmax, *tmin + cfmin_wet);

    } else {
        // today is dry: use dry-day correction factors
        *tmax = *tmax + cfmax_dry;
        *tmin = fmin(*tmax, *tmin + cfmin_dry);
    }
}


#ifdef SWDEBUG
// since `temp_correct_wetdry` is static we cannot do unit tests unless we set
// it up as an externed function pointer
// NOLINTBEGIN(cppcoreguidelines-avoid-non-const-global-variables)
void (*test_temp_correct_wetdry)(
    double *, double *, double, double, double, double, double
) = &temp_correct_wetdry;
// NOLINTEND(cppcoreguidelines-avoid-non-const-global-variables)
#endif


/** Calculate multivariate normal variates for a set of
    minimum and maximum temperature means, variances, and their covariance
    for a specific day

    @param wTmax Mean weekly maximum daily temperature (degree Celsius);
           previously `_ucov[0]`
    @param wTmin Mean weekly minimum daily temperature (degree Celsius);
           previously `_ucov[1]`
    @param wTmax_var Mean weekly variance of maximum daily temperature;
           previously `vc00 = _vcov[0][0]`
    @param wTmin_var Mean weekly variance of minimum daily temperature;
           previously `vc11 = _vcov[1][1]`
    @param wT_covar Mean weekly covariance between maximum and minimum
           daily temperature; previously `vc10 = _vcov[1][0]`
    @param markov_rng Random number generator of the weather
                generator
    @param LogInfo Holds information on warnings and errors

    @return Daily minimum (*tmin) and maximum (*tmax) temperature.
*/
static void mvnorm(
    double *tmax,
    double *tmin,
    double wTmax,
    double wTmin,
    double wTmax_var,
    double wTmin_var,
    double wT_covar,
    sw_random_t *markov_rng,
    LOG_INFO *LogInfo
) {
    /* --------------------------------------------------- */
    /* This proc is distilled from a much more general function
     * in the original fortran version which was prepared to
     * handle any number of variates.  In our case, there are
     * only two, tmax and tmin, so there can be many fewer
     * lines.  The purpose is to compute a random normal tmin
     * value that covaries with tmax based on the covariance
     * file read in at startup.
     *
     * cwb - 09-Dec-2002 -- This used to be two functions but
     *       after some extensive debugging in this and the
     *       RandNorm() function, it seems silly to maintain
     *       the extra function call.
     * cwb - 24-Oct-03 -- Note the switch to double (double).
     *       C converts the floats transparently.
     */
    double s;
    double z1;
    double z2;
    double wTmax_sd;
    double vc10;
    double vc11;

    // Gentle, J. E. 2009. Computational statistics. Springer, Dordrecht; New
    // York.
    // ==> mvnorm = mean + A * z
    // where
    //   z = vector of standard normal variates
    //   A = Cholesky factor or the square root of the variance-covariance
    //   matrix

    // 2-dimensional case:
    //   mvnorm1 = mean1 + sd1 * z1
    //   mvnorm2 = mean2 + sd2 * (rho * z1 + sqrt(1 - rho^2) * z2)
    //      where rho(Pearson) = covariance / (sd1 * sd2)

    // mvnorm2 = sd2 * rho * z1 + sd2 * sqrt(1 - rho^2) * z2
    // mvnorm2 = covar / sd1 * z1 + sd2 * sqrt(1 - covar ^ 2 / (var1 * var2)) *
    // z2 mvnorm2 = covar / sd1 * z1 + sqrt(var2 - covar ^ 2 / var1) * z2
    // mvnorm2 = vc10 * z1 + vc11 * z2
    // with
    //   vc10 = covar / sd1
    //   s = covar ^ 2 / var1
    //   vc11 = sqrt(var2 - covar ^ 2 / var1)

    // Generate two independent standard normal random numbers
    z1 = RandNorm(0., 1., markov_rng);
    z2 = RandNorm(0., 1., markov_rng);

    wTmax_sd = sqrt(wTmax_var);
    vc10 = (GT(wTmax_sd, 0.)) ? wT_covar / wTmax_sd : 0;
    s = vc10 * vc10;

    if (GT(s, wTmin_var)) {
        LogError(LogInfo, LOGERROR, "Bad covariance matrix in mvnorm()");
        return; // Exit function prematurely due to error
    }

    /* Apparently, it's possible for some but not all setups that
       for some values of `s` and `wTmin_var` (e.g., 99.264050000, 99.264050000)
       that both `GT(s, wTmin_var)` and `EQ(wTmin_var, s)` are FALSE;
       and thus, `vc11` becomes `NaN` */
    vc11 = (LE(wTmin_var, s)) ? 0. : sqrt(wTmin_var - s);

    // mvnorm = mean + A * z
    *tmax = wTmax_sd * z1 + wTmax;
    *tmin = fmin(*tmax, (vc10 * z1) + (vc11 * z2) + wTmin);
}

#ifdef SWDEBUG
// since `mvnorm` is static we cannot do unit tests unless we set it up
// as an externed function pointer
// NOLINTBEGIN(cppcoreguidelines-avoid-non-const-global-variables)
void (*test_mvnorm)(double *, double *, double, double, double, double, double, sw_random_t *, LOG_INFO *) =
    &mvnorm;
// NOLINTEND(cppcoreguidelines-avoid-non-const-global-variables)
#endif

/**
@brief Validate estimated wet- and dry-day probabilities for every day of year.

Both probabilities must be finite and within the inclusive range [0, 1]. If an
invalid value is found, log an error identifying the day and return without
modifying the probabilities.

@param[in] MarkovIn Markov weather-generator inputs containing the probabilities
    to validate.
@param[in,out] LogInfo Logging state updated if a probability is invalid.
*/
static void check_valid_markov_prob_info(
    const SW_MARKOV_INPUTS *MarkovIn, LOG_INFO *LogInfo
) {
    for (TimeInt doy = 0; doy < MAX_DAYS; doy++) {
        if (!isfinite(MarkovIn->wetprob[doy]) ||
            LT(MarkovIn->wetprob[doy], 0.) || GT(MarkovIn->wetprob[doy], 1.) ||
            !isfinite(MarkovIn->dryprob[doy]) ||
            LT(MarkovIn->dryprob[doy], 0.) || GT(MarkovIn->dryprob[doy], 1.)) {

            LogError(
                LogInfo,
                LOGERROR,
                "Estimated Markov probabilities for day %d are out of range "
                "[0, 1]: wetprob = %f, dryprob = %f.",
                doy + 1,
                MarkovIn->wetprob[doy],
                MarkovIn->dryprob[doy]
            );

            return;
        }
    }

    // TODO: Implement imputation for missing probabilities if necessary
}

/**
@brief Initialize all weather-generator coefficient buffer pointers to `NULL`.

@param[out] coeffInfo Structure whose buffer pointers are initialized.
*/
static void init_SW_WGEN_COEFF_INFO(SW_WGEN_COEFF_INFO *coeffInfo) {
    coeffInfo->pptMissing = NULL;
    coeffInfo->yestWet = NULL;
    coeffInfo->doyPPTAvg = NULL;
    coeffInfo->doyPPTSqr = NULL;
    coeffInfo->nWetDays = NULL;
    coeffInfo->nYearsWithFollowWet = NULL;
    coeffInfo->nYearsWithFollowDry = NULL;
    coeffInfo->nYearsWithYestWet = NULL;
    coeffInfo->nYearsWithYestDry = NULL;
}

/**
@brief Free weather-generator coefficient buffers and clear their pointers.

The per-site arrays are traversed using `nActiveSites`; each buffer pointer is
set to `NULL` after it is freed.

@param[in] nActiveSites Number of active sites represented by the per-site
    arrays.
@param[in,out] coeffInfo Structure containing the buffers to free.
*/
static void free_SW_WGEN_COEFF_INFO(
    size_t nActiveSites, SW_WGEN_COEFF_INFO *coeffInfo
) {
    const IntU nDoubleArrs = 2;
    const IntU nSize2DArrs = 5;

    double ***doubleArrs[] = {&coeffInfo->doyPPTAvg, &coeffInfo->doyPPTSqr};

    size_t ***size2DArrs[] = {
        &coeffInfo->nWetDays,
        &coeffInfo->nYearsWithFollowWet,
        &coeffInfo->nYearsWithFollowDry,
        &coeffInfo->nYearsWithYestWet,
        &coeffInfo->nYearsWithYestDry
    };

    IntU index;
    size_t site;

    if (!isnull(coeffInfo->yestWet)) {
        free((void *) coeffInfo->yestWet);
        coeffInfo->yestWet = NULL;
    }

    if (!isnull(coeffInfo->pptMissing)) {
        for (site = 0; site < nActiveSites; site++) {
            if (!isnull(coeffInfo->pptMissing[site])) {
                free((void *) coeffInfo->pptMissing[site]);
                coeffInfo->pptMissing[site] = NULL;
            }
        }

        free((void *) coeffInfo->pptMissing);
        coeffInfo->pptMissing = NULL;
    }

    for (index = 0; index < nDoubleArrs; index++) {
        if (!isnull(*doubleArrs[index])) {
            for (site = 0; site < nActiveSites; site++) {
                if (!isnull((*doubleArrs[index])[site])) {
                    free((void *) (*doubleArrs[index])[site]);
                    (*doubleArrs[index])[site] = NULL;
                }
            }

            free((void *) *doubleArrs[index]);
            *doubleArrs[index] = NULL;
        }
    }

    for (index = 0; index < nSize2DArrs; index++) {
        if (!isnull(*size2DArrs[index])) {
            for (site = 0; site < nActiveSites; site++) {
                if (!isnull((*size2DArrs[index])[site])) {
                    free((void *) (*size2DArrs[index])[site]);
                    (*size2DArrs[index])[site] = NULL;
                }
            }

            free((void *) *size2DArrs[index]);
            *size2DArrs[index] = NULL;
        }
    }
}

/**
@brief Allocate or free the temporary weather-generator coefficient buffers.

When `alloc` is true, allocate and zero-initialize the per-site buffers in
`coeffInfo`. Otherwise, free the buffers and set their pointers to `NULL`.
If allocation fails, any buffers allocated so far are freed.

@param[in] alloc Whether to allocate (`swTRUE`) or free (`swFALSE`) the buffers.
@param[in] nActiveSites Number of active sites for which to allocate buffers.
@param[in,out] coeffInfo Buffer pointers to initialize or release.
@param[out] LogInfo Holds information on warnings and errors
*/
static void handle_SW_WGEN_COEFF_INFO(
    Bool alloc,
    size_t nActiveSites,
    SW_WGEN_COEFF_INFO *coeffInfo,
    LOG_INFO *LogInfo
) {
    const IntU nDoubleArrs = 2;
    const IntU nSize2DArrs = 5;

    double ***doubleArrs[] = {&coeffInfo->doyPPTAvg, &coeffInfo->doyPPTSqr};

    size_t ***size2DArrs[] = {
        &coeffInfo->nWetDays,
        &coeffInfo->nYearsWithFollowWet,
        &coeffInfo->nYearsWithFollowDry,
        &coeffInfo->nYearsWithYestWet,
        &coeffInfo->nYearsWithYestDry
    };

    IntU index;
    size_t site;

    if (!alloc) {
        free_SW_WGEN_COEFF_INFO(nActiveSites, coeffInfo);
        return;
    }

    coeffInfo->pptMissing = (Bool **) Mem_Calloc(
        nActiveSites, sizeof(Bool *), "handle_SW_WGEN_COEFF_INFO", LogInfo
    );
    if (LogInfo->stopRun) {
        return;
    }

    for (site = 0; site < nActiveSites; site++) {
        coeffInfo->pptMissing[site] = (Bool *) Mem_Calloc(
            MAX_DAYS, sizeof(Bool), "handle_SW_WGEN_COEFF_INFO", LogInfo
        );
        if (LogInfo->stopRun) {
            return;
        }
    }

    coeffInfo->yestWet = (Bool *) Mem_Calloc(
        nActiveSites, sizeof(Bool), "handle_SW_WGEN_COEFF_INFO", LogInfo
    );
    if (LogInfo->stopRun) {
        return;
    }

    for (index = 0; index < nDoubleArrs; index++) {
        *doubleArrs[index] = (double **) Mem_Calloc(
            nActiveSites, sizeof(double *), "handle_SW_WGEN_COEFF_INFO", LogInfo
        );
        if (LogInfo->stopRun) {
            return;
        }

        for (site = 0; site < nActiveSites; site++) {
            (*doubleArrs[index])[site] = (double *) Mem_Calloc(
                MAX_DAYS, sizeof(double), "handle_SW_WGEN_COEFF_INFO", LogInfo
            );
            if (LogInfo->stopRun) {
                return;
            }
        }
    }

    for (index = 0; index < nSize2DArrs; index++) {
        *size2DArrs[index] = (size_t **) Mem_Calloc(
            nActiveSites, sizeof(size_t *), "handle_SW_WGEN_COEFF_INFO", LogInfo
        );
        if (LogInfo->stopRun) {
            return;
        }

        for (site = 0; site < nActiveSites; site++) {
            (*size2DArrs[index])[site] = (size_t *) Mem_Calloc(
                MAX_DAYS, sizeof(size_t), "handle_SW_WGEN_COEFF_INFO", LogInfo
            );
            if (LogInfo->stopRun) {
                return;
            }
        }
    }
}

/**
@brief Update precipitation statistics and wet/dry transition state for one
day of observed weather.

A day is wet when `ppt` is not missing and exceeds `wetLimitCM`. Wet-day
precipitation updates the running mean and squared-deviation accumulator.
Missing precipitation is recorded in `pptMissing` and does not update those
statistics. A missing day is treated as dry when updating `yestWet`. The
function also records whether the previous day was wet or dry, then updates
`yestWet` with the classification of the current day.

@param[in] ppt Observed precipitation for the current day.
@param[in] wetLimitCM Precipitation threshold above which a day is considered
wet.
@param[in,out] nWetDays Running count of wet days.
@param[in,out] pptMissing Flag indicating whether any precipitation value is
missing.
@param[in,out] yestWet In/out flag for whether the current day is wet; on input
it represents the previous day's wet/dry state.
@param[in,out] doyPPTAvg In/out running mean of wet-day precipitation.
@param[in,out] doyPPTSqr In/out running squared-deviation accumulator for
wet-day precipitation.
@param[in,out] doyHasFollowWet Set to true when the previous day was wet.
@param[in,out] doyHasFollowDry Set to true when the previous day was dry.
*/
static void get_markov_prob_info(
    double ppt,
    double wetLimitCM,
    size_t *nWetDays,
    Bool *pptMissing,
    Bool *yestWet,
    double *doyPPTAvg,
    double *doyPPTSqr,
    Bool *doyHasFollowWet,
    Bool *doyHasFollowDry
) {
    double prevMean = *doyPPTAvg;

    Bool isWet = (Bool) (!missing(ppt) && GT(ppt, wetLimitCM));

    *nWetDays += isWet ? 1 : 0;

    if (isWet) {
        *doyPPTAvg = get_running_mean(*nWetDays, prevMean, ppt);
        *doyPPTSqr = get_running_sqr(prevMean, *doyPPTAvg, ppt);
    }

    *pptMissing = (Bool) (*pptMissing || missing(ppt));

    if (*yestWet) {
        *doyHasFollowWet = *yestWet;
    } else {
        *doyHasFollowDry = (Bool) (!*yestWet);
    }

    *yestWet = isWet;
}

/**
@brief Calculate the wet- and dry-day transition probabilities for each day
of the year from observed precipitation counts.

These returned values are part of the input file `mkv_prob.in`

For each day, `wetProb` is the probability of precipitation following a wet
day, and `dryProb` is the probability of precipitation following a dry day.
If there are no observations for the corresponding previous-day condition,
the overall wet-day frequency for that day is used instead.

@param[in] n_years Number of years in the simulation to average specific
doy's information across all years
@param[in] nWetDays Number of wet days observed for each day of a year.
@param[in] nYearsWithFollowWet Number of wet days following a wet day for each
    day of the year.
@param[in] nYearsWithFollowDry Number of wet days following a dry day for each
    day of the year.
@param[in] nYearsWithYestWet Number of years with a wet previous day for
    each day of the year.
@param[in] nYearsWithYestDry Number of years with a dry previous day for
    each day of the year.
@param[out] wetProb Output probability of a wet day following a wet day, for
each day of the year.
@param[out] dryProb Output probability of a wet day following a dry day, for
each day of the year.
*/
static void calc_markov_prob_info(
    TimeInt n_years,
    const size_t *nWetDays,
    const size_t *nYearsWithFollowWet,
    const size_t *nYearsWithFollowDry,
    const size_t *nYearsWithYestWet,
    const size_t *nYearsWithYestDry,
    double *wetProb,
    double *dryProb
) {
    double wetDayProbDef;

    for (TimeInt doy = 0; doy < MAX_DAYS; doy++) {
        // Probablity of a wet day for this doy
        wetDayProbDef = (double) nWetDays[doy] / (double) n_years;

        // Probablity of this doy to be a wet day following a wet day
        wetProb[doy] = wetDayProbDef;
        if (nYearsWithYestWet[doy] > 0) {
            wetProb[doy] = (double) nYearsWithFollowWet[doy] /
                           (double) nYearsWithYestWet[doy];
        }

        // Probablity of this doy to be a wet day following a dry day
        dryProb[doy] = wetDayProbDef;
        if (nYearsWithYestDry[doy] > 0) {
            dryProb[doy] = (double) nYearsWithFollowDry[doy] /
                           (double) nYearsWithYestDry[doy];
        }
    }
}

// /**
// @brief Helper function to `SW_MKV_est_weath_gen_coeff()` to calculate the
// relevant information per-day found within `mkv_covar.in`

// @note The values calculated in this function is:
//     1) Average maximum temperature for a week (deg;C)
//     2) Average minimum temperature for a week (deg;C)
//     3) Running variance of maximum temperature for a week across all
//         simulation years (deg;C), as well as a running mean
//     4) Running variance of minimum temperature for a week across all
//         simulation years (deg;C), as well as a running mean
//     5) Running covariance between maximum and minimum temperature for a week

// @note Welford/Knuth Variance will be used as the running variance/covariance
//       calculation method
// */
// static void get_markov_covar_info() {
//     // Sum weekly temp min/max values
//     // Sum for specific circumstances:
//     // dry day (weekly sum), wet day (weekly sum),
//     // any day (overall)
//     // Sum tmax and tmin for the current week of the year

//     // Check if day is end of week
//     // Add sum to current week of the year
//     // Increment week index

//     // Update the running covariance between weekly temp max and
//     // temp min, keep track of if we ignore missing values or not
//     // Update the running variance for max and min temp
// }

/**
@brief Helper function to `SW_MKV_est_weath_gen_coeff()` to calculate the
relevant information per-day found within `mkv_covar.in`
*/
// static void calc_markov_covar_info() {
//     // Check if type_cftemp is set to true
//     // Go through each week
//     // Set values for Tmax_mean_wet, Tmax_mean_dry,
//     // Tmin_mean_wet, Tmin_mean_dry

//     // Set values for CF_Tmax_wet, CF_Tmin_wet, CF_Tmax_dry, CF_Tmin_dry
// }

// /**
// @brief Check that the information calculated between
// `get_markov_covar_info()` & `calc_markov_covar_info()` is valid

// */
// static void check_valid_markov_covar_impute() {
//     // Check for any missing coefficients
//     // TODO: Look into the imputing
// }


/* =================================================== */
/*             Global Function Definitions             */
/* --------------------------------------------------- */

/**
@brief Initialize all possible markov pointers to NULL

@param[in,out] SW_MarkovIn Struct of type SW_MARKOV_INPUTS which holds values
    related to temperature and weather generator
*/
void SW_MKV_init_ptrs(SW_MARKOV_INPUTS *SW_MarkovIn) {
    SW_MarkovIn->wetprob = NULL;
    SW_MarkovIn->dryprob = NULL;
    SW_MarkovIn->avg_ppt = NULL;
    SW_MarkovIn->std_ppt = NULL;
    SW_MarkovIn->cfxw = NULL;
    SW_MarkovIn->cfxd = NULL;
    SW_MarkovIn->cfnw = NULL;
    SW_MarkovIn->cfnd = NULL;
}

/**
@brief Markov constructor for global variables.

@param[in] rng_seed Initial state for MarkovIn
@param[out] SW_MarkovIn Struct of type SW_MARKOV_INPUTS which holds values
    related to temperature and weather generator
*/
void SW_MKV_construct(size_t rng_seed, SW_MARKOV_INPUTS *SW_MarkovIn) {
/* =================================================== */

/* Set seed of `markov_rng`
  - SOILWAT2: set seed here
  - STEPWAT2: `main()` uses `Globals.randseed` to (re-)set for each iteration
  - rSOILWAT2: R API handles RNGs
*/
#if defined(SOILWAT)
    RandSeed(rng_seed, 1u, &SW_MarkovIn->markov_rng);

    SW_MarkovIn->eoy_rng_state[0] = SW_MarkovIn->markov_rng.state;
    SW_MarkovIn->eoy_rng_state[1] = SW_MarkovIn->markov_rng.state;
#else
    (void) rng_seed; // Silence compiler flag `-Wunused-parameter`
#endif

    SW_MarkovIn->ppt_events = 0;
}

/**
@brief Dynamically allocate memory for SW_MARKOV elements

@param[out] SW_MarkovIn Struct of type SW_MARKOV_INPUTS which holds values
    related to temperature and weather generator
@param[out] LogInfo Holds information on warnings and errors
*/
void allocateMKV(SW_MARKOV_INPUTS *SW_MarkovIn, LOG_INFO *LogInfo) {
    size_t s = sizeof(double);

    SW_MarkovIn->wetprob =
        (double *) Mem_Calloc(MAX_DAYS, s, "allocateMKV", LogInfo);
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }

    SW_MarkovIn->dryprob =
        (double *) Mem_Calloc(MAX_DAYS, s, "allocateMKV", LogInfo);
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }

    SW_MarkovIn->avg_ppt =
        (double *) Mem_Calloc(MAX_DAYS, s, "allocateMKV", LogInfo);
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }

    SW_MarkovIn->std_ppt =
        (double *) Mem_Calloc(MAX_DAYS, s, "allocateMKV", LogInfo);
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }

    SW_MarkovIn->cfxw =
        (double *) Mem_Calloc(MAX_DAYS, s, "allocateMKV", LogInfo);
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }

    SW_MarkovIn->cfxd =
        (double *) Mem_Calloc(MAX_DAYS, s, "allocateMKV", LogInfo);
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }

    SW_MarkovIn->cfnw =
        (double *) Mem_Calloc(MAX_DAYS, s, "allocateMKV", LogInfo);
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }

    SW_MarkovIn->cfnd =
        (double *) Mem_Calloc(MAX_DAYS, s, "allocateMKV", LogInfo);
}

/**
@brief Free dynamically allocated memory in SW_MARKOV

@param[in,out] SW_MarkovIn Struct of type SW_MARKOV_INPUTS which holds values
    related to temperature and weather generator
*/
void deallocateMKV(SW_MARKOV_INPUTS *SW_MarkovIn) {

    if (!isnull(SW_MarkovIn->wetprob)) {
        free(SW_MarkovIn->wetprob);
        SW_MarkovIn->wetprob = NULL;
    }

    if (!isnull(SW_MarkovIn->dryprob)) {
        free(SW_MarkovIn->dryprob);
        SW_MarkovIn->dryprob = NULL;
    }

    if (!isnull(SW_MarkovIn->avg_ppt)) {
        free(SW_MarkovIn->avg_ppt);
        SW_MarkovIn->avg_ppt = NULL;
    }

    if (!isnull(SW_MarkovIn->std_ppt)) {
        free(SW_MarkovIn->std_ppt);
        SW_MarkovIn->std_ppt = NULL;
    }

    if (!isnull(SW_MarkovIn->cfxw)) {
        free(SW_MarkovIn->cfxw);
        SW_MarkovIn->cfxw = NULL;
    }

    if (!isnull(SW_MarkovIn->cfxd)) {
        free(SW_MarkovIn->cfxd);
        SW_MarkovIn->cfxd = NULL;
    }

    if (!isnull(SW_MarkovIn->cfnw)) {
        free(SW_MarkovIn->cfnw);
        SW_MarkovIn->cfnw = NULL;
    }

    if (!isnull(SW_MarkovIn->cfnd)) {
        free(SW_MarkovIn->cfnd);
        SW_MarkovIn->cfnd = NULL;
    }
}

/**
@brief Markov deconstructor; frees up memory space.

@param[in,out] SW_MarkovIn Struct of type SW_MARKOV_INPUTS which holds values
    related to temperature and weather generator
*/
void SW_MKV_deconstruct(SW_MARKOV_INPUTS *SW_MarkovIn) {
    deallocateMKV(SW_MarkovIn);
}

/** Copy SW_MARKOV memory

 @param[out] dest_MKV Struct of type SW_MARKOV_INPUTS which holds parameters
 for the weather generator

 @param[in] template_MKV Struct of type SW_MARKOV_INPUTS which holds parameters
 for the weather generator
*/
void copyMKV(SW_MARKOV_INPUTS *dest_MKV, SW_MARKOV_INPUTS *template_MKV) {
    size_t s = sizeof(double) * MAX_DAYS; /* see `allocateMKV()` */

    Mem_Copy(dest_MKV->wetprob, template_MKV->wetprob, s);
    Mem_Copy(dest_MKV->dryprob, template_MKV->dryprob, s);
    Mem_Copy(dest_MKV->avg_ppt, template_MKV->avg_ppt, s);
    Mem_Copy(dest_MKV->std_ppt, template_MKV->std_ppt, s);
    Mem_Copy(dest_MKV->cfxw, template_MKV->cfxw, s);
    Mem_Copy(dest_MKV->cfxd, template_MKV->cfxd, s);
    Mem_Copy(dest_MKV->cfnw, template_MKV->cfnw, s);
    Mem_Copy(dest_MKV->cfnd, template_MKV->cfnd, s);
}

/**
@brief Calculates precipitation and temperature.

@param[in,out] SW_MarkovIn Struct of type SW_MARKOV_INPUTS which holds values
        related to temperature and weather generator
@param[in] doy0 Day of the year (base0).
@param[in] year Current year in simulation
@param[out] *tmax Maximum temperature (&deg;C).
@param[out] *tmin Mininum temperature (&deg;C).
@param[out] *rain Rainfall (cm).
@param[out] LogInfo Holds information on warnings and errors

@sideeffect *tmax Updated maximum temperature (&deg;C).
@sideeffect *tmin Updated minimum temperature (&deg;C).
@sideeffect *rain Updated rainfall (cm).
*/
void SW_MKV_today(
    SW_MARKOV_INPUTS *SW_MarkovIn,
    TimeInt doy0,
    TimeInt year,
    double *tmax,
    double *tmin,
    double *rain,
    LOG_INFO *LogInfo
) {
    /* =================================================== */
    /* enter with rain == yesterday's ppt, doy0 as array index: [0, 365] = doy -
     * 1 leave with rain == today's ppt
     */
#ifdef SWDEBUG
    short debug = 0;
#endif

    TimeInt week;
    double prob;
    double p;
    double x;

#ifdef SWDEBUG
    if (debug) {
        sw_printf(
            "mkv(before): yr=%u/doy0=%u: ppt=%.3f, tmax=%.3f, tmin=%.3f\n",
            year,
            doy0,
            *rain,
            *tmax,
            *tmin
        );
    }
#endif

    /* Calculate Precipitation:
            prop = probability that it precipitates today depending on whether
       it was wet (precipitated) yesterday `wetprob` or whether it was dry
       yesterday `dryprob` */
    prob = (GT(*rain, 0.0)) ? SW_MarkovIn->wetprob[doy0] :
                              SW_MarkovIn->dryprob[doy0];

    p = RandUni(&SW_MarkovIn->markov_rng);
    if (LE(p, prob)) {
        x = RandNorm(
            SW_MarkovIn->avg_ppt[doy0],
            SW_MarkovIn->std_ppt[doy0],
            &SW_MarkovIn->markov_rng
        );
        *rain = fmax(0., x);
    } else {
        *rain = 0.;
    }

    if (GT(*rain, 0.)) {
        SW_MarkovIn->ppt_events++;
    }

    /* Calculate temperature */
    week = doy2week(doy0 + 1);

    mvnorm(
        tmax,
        tmin,
        // mean weekly maximum daily temp
        SW_MarkovIn->u_cov[week][0],
        // mean weekly minimum daily temp
        SW_MarkovIn->u_cov[week][1],
        // mean weekly variance of maximum daily temp
        SW_MarkovIn->v_cov[week][0][0],
        // mean weekly variance of minimum daily temp
        SW_MarkovIn->v_cov[week][1][1],
        // mean weekly covariance of min/max daily temp
        SW_MarkovIn->v_cov[week][1][0],
        &SW_MarkovIn->markov_rng,
        LogInfo
    );
    if (LogInfo->stopRun) {
        return; // Exit the function prematurely due to error
    }

    temp_correct_wetdry(
        tmax,
        tmin,
        *rain,
        // correction factor for tmax for wet days
        SW_MarkovIn->cfxw[week],
        // correction factor for tmax for dry days
        SW_MarkovIn->cfxd[week],
        // correction factor for tmin for wet days
        SW_MarkovIn->cfnw[week],
        // correction factor for tmin for dry days
        SW_MarkovIn->cfnd[week]
    );

#ifdef SWDEBUG
    if (debug) {
        sw_printf(
            "mkv(after): yr=%u/doy0=%u/week=%u: ppt=%.3f, tmax=%.3f, "
            "tmin=%.3f\n",
            year,
            doy0,
            week,
            *rain,
            *tmax,
            *tmin
        );
    }
#else
    /* Silence compiler for year not being used if SWDEBUG isn't defined */
    (void) year;
#endif
}

/**
@brief Reads prob file in and checks input variables for errors, then stores
files in SW_MarkovIn.

The file must provide exactly one line for each day of year 1-#MAX_DAYS,
listed in consecutive order.

@param[in] txtInFiles Array of program in/output files
@param[out] SW_MarkovIn Struct of type SW_MARKOV_INPUTS which holds values
        related to temperature and weather generator
@param[out] LogInfo Holds information on warnings and errors

@return swTRUE Returns true if prob file is correctly opened and closed.
*/
Bool SW_MKV_read_prob(
    char *txtInFiles[], SW_MARKOV_INPUTS *SW_MarkovIn, LOG_INFO *LogInfo
) {
    /* =================================================== */
    const int nitems = 5;
    const int numFloatInStrings = 4;

    FILE *f;
    int lineno = 0;
    int day;
    int x;
    int index;
    double wet;
    double dry;
    double avg;
    double std;
    double *doubleVals[4] = {&wet, &dry, &avg, &std};
    char inbuf[MAX_FILENAMESIZE];
    char dayStr[4] = {'\0'};
    char inDoubleStrs[4][20] = {{'\0'}};

    Bool result = swTRUE;

    /* note that Files.read() must be called prior to this. */
    char *MyFileName = txtInFiles[eMarkovProb];
    f = OpenFile(MyFileName, "r", LogInfo);
    if (LogInfo->stopRun) {
        return swFALSE;
    }

    while (GetALine(f, inbuf, MAX_FILENAMESIZE, LogInfo)) {
        if (++lineno > MAX_DAYS) {
            continue; /* count but don't process extra lines */
        }

        x = sscanf(
            inbuf,
            "%3s %19s %19s %19s %19s",
            dayStr,
            inDoubleStrs[0],
            inDoubleStrs[1],
            inDoubleStrs[2],
            inDoubleStrs[3]
        );

        day = sw_strtoi(dayStr, MyFileName, LogInfo);
        if (LogInfo->stopRun) {
            result = swFALSE;
            goto closeFile;
        }

        for (index = 0; index < numFloatInStrings; index++) {
            *(doubleVals[index]) =
                sw_strtod(inDoubleStrs[index], MyFileName, LogInfo);
            if (LogInfo->stopRun) {
                result = swFALSE;
                goto closeFile;
            }
        }

        // Check that text file is ok:
        if (x < nitems) {
            LogError(
                LogInfo,
                LOGERROR,
                "Missing input values in line %d of file %s.",
                lineno,
                MyFileName
            );
            result = swFALSE;
            goto closeFile;
        }

        // Check that input values meet requirements:

        // day is a real calendar day
        if (!isfinite((float) day) || day < 1 || day > MAX_DAYS) {
            LogError(
                LogInfo,
                LOGERROR,
                "'day' = %d is out of range in line %d of file %s.",
                day,
                lineno,
                MyFileName
            );
            result = swFALSE;
            goto closeFile;
        }

        // days are consecutive, i.e., line i provides values for day i
        if (day != lineno) {
            LogError(
                LogInfo,
                LOGERROR,
                "'day' = %d in line %d of file %s is not consecutive; "
                "days must be listed in order 1-%d.",
                day,
                lineno,
                MyFileName,
                MAX_DAYS
            );
            result = swFALSE;
            goto closeFile;
        }

        // Probabilities are in [0, 1]
        if (!isfinite(wet) || LT(wet, 0.) || GT(wet, 1.) || !isfinite(dry) ||
            LT(dry, 0.) || GT(dry, 1.)) {
            LogError(
                LogInfo,
                LOGERROR,
                "Probabilities of being wet = %f"
                " and/or of being dry = %f are out of range in line"
                " %d of file %s.",
                wet,
                dry,
                lineno,
                MyFileName
            );
            result = swFALSE;
            goto closeFile;
        }

        // Mean and SD of daily precipitation are >= 0
        if (!isfinite(avg) || LT(avg, 0.) || !isfinite(std) || LT(std, 0.)) {
            LogError(
                LogInfo,
                LOGERROR,
                "Mean daily precipitation"
                " = %f and/or SD = %f are out of range in line"
                " %d of file %s.",
                avg,
                std,
                lineno,
                MyFileName
            );
            result = swFALSE;
            goto closeFile;
        }

        // Store values in `SW_MarkovIn`
        day--; // base1 -> base0

        // probability of being wet today given a wet yesterday
        SW_MarkovIn->wetprob[day] = wet;
        // probability of being wet today given a dry yesterday
        SW_MarkovIn->dryprob[day] = dry;
        // mean precip (cm) of wet days
        SW_MarkovIn->avg_ppt[day] = avg;
        // std dev. for precip of wet days
        SW_MarkovIn->std_ppt[day] = std;
    }
    if (LogInfo->stopRun) {
        goto closeFile;
    }

    // Check that one line was provided for each day of year
    if (lineno != MAX_DAYS) {
        LogError(
            LogInfo,
            LOGERROR,
            "File %s provides %d lines; exactly one line is required for "
            "each day 1-%d.",
            MyFileName,
            lineno,
            MAX_DAYS
        );
        result = swFALSE;
    }

closeFile: { CloseFile(&f, LogInfo); }

    return result;
}

/**
@brief Reads cov file in and checks input variables for errors, then stores
files in SW_MarkovIn.

The file must provide exactly one line for each week 1-#MAX_WEEKS
(weeks are periods of #WKDAYS days), listed in consecutive order, and the
variance of maximum temperature must be positive.

@param[in] txtInFiles Array of program in/output files
@param[out] SW_MarkovIn Struct of type SW_MARKOV_INPUTS which holds values
        related to temperature and weather generator
@param[out] LogInfo Holds information on warnings and errors

@return Returns true if cov file is correctly opened and closed.
*/
Bool SW_MKV_read_cov(
    char *txtInFiles[], SW_MARKOV_INPUTS *SW_MarkovIn, LOG_INFO *LogInfo
) {
    /* =================================================== */
    const int nitems = 11;
    FILE *f;
    int lineno = 0;
    int week;
    int x;
    int index;
    char inbuf[MAX_FILENAMESIZE];
    double t1;
    double t2;
    double t3;
    double t4;
    double t5;
    double t6;
    double cfxw;
    double cfxd;
    double cfnw;
    double cfnd;
    double *doubleVals[] = {
        &t1, &t2, &t3, &t4, &t5, &t6, &cfxw, &cfxd, &cfnw, &cfnd
    };
    char weekStr[3] = {'\0'};
    char inDoubleStrs[10][20] = {{'\0'}};
    const int numDoubleVals = 10;
    Bool result = swTRUE;

    char *MyFileName = txtInFiles[eMarkovCov];
    f = OpenFile(MyFileName, "r", LogInfo);
    if (LogInfo->stopRun) {
        return swFALSE;
    }

    while (GetALine(f, inbuf, MAX_FILENAMESIZE, LogInfo)) {
        if (++lineno > MAX_WEEKS) {
            continue; /* count but don't process extra lines */
        }

        x = sscanf(
            inbuf,
            "%2s %19s %19s %19s %19s %19s %19s %19s %19s %19s %19s",
            weekStr,
            inDoubleStrs[0],
            inDoubleStrs[1],
            inDoubleStrs[2],
            inDoubleStrs[3],
            inDoubleStrs[4],
            inDoubleStrs[5],
            inDoubleStrs[6],
            inDoubleStrs[7],
            inDoubleStrs[8],
            inDoubleStrs[9]
        );

        // Check that text file is ok:
        if (x < nitems) {
            LogError(
                LogInfo,
                LOGERROR,
                "Missing input values in line %d of file %s.",
                lineno,
                MyFileName
            );
            result = swFALSE;
            goto closeFile;
        }

        week = sw_strtoi(weekStr, MyFileName, LogInfo);
        if (LogInfo->stopRun) {
            result = swFALSE;
            goto closeFile;
        }

        for (index = 0; index < numDoubleVals; index++) {
            *(doubleVals[index]) =
                sw_strtod(inDoubleStrs[index], MyFileName, LogInfo);
            if (LogInfo->stopRun) {
                result = swFALSE;
                goto closeFile;
            }
        }

        // week is a real calendar week
        if (!isfinite((float) week) || week < 1 || week > MAX_WEEKS) {
            LogError(
                LogInfo,
                LOGERROR,
                "'week' = %d is out of range in line %d of file %s.",
                week,
                lineno,
                MyFileName
            );
            result = swFALSE;
            goto closeFile;
        }

        // weeks are consecutive, i.e., line i provides values for week i
        if (week != lineno) {
            LogError(
                LogInfo,
                LOGERROR,
                "'week' = %d in line %d of file %s is not consecutive; "
                "weeks must be listed in order 1-%d.",
                week,
                lineno,
                MyFileName,
                MAX_WEEKS
            );
            result = swFALSE;
            goto closeFile;
        }

        // Mean weekly temperature values are real numbers
        if (!isfinite(t1) || !isfinite(t2)) {
            LogError(
                LogInfo,
                LOGERROR,
                "Mean weekly temperature (max = %f and/or min = %f) "
                "are not real numbers in line %d of file %s.",
                t1,
                t2,
                lineno,
                MyFileName
            );
            result = swFALSE;
            goto closeFile;
        }

        // Covariance values are finite
        if (!isfinite(t3) || !isfinite(t4) || !isfinite(t5) || !isfinite(t6)) {
            LogError(
                LogInfo,
                LOGERROR,
                "One of the covariance values is"
                " not a real number (t3 = %f; t4 = %f; t5 = %f; t6 = %f)"
                " in line %d of file %s.",
                t3,
                t4,
                t5,
                t6,
                lineno,
                MyFileName
            );
            result = swFALSE;
            goto closeFile;
        }

        // Variance of maximum temperature is positive
        if (!GT(t3, 0.)) {
            LogError(
                LogInfo,
                LOGERROR,
                "Variance of maximum temperature (t3 = %f) is not positive"
                " in line %d of file %s.",
                t3,
                lineno,
                MyFileName
            );
            result = swFALSE;
            goto closeFile;
        }

        // Correction factors are real numbers
        if (!isfinite(cfxw) || !isfinite(cfxd) || !isfinite(cfnw) ||
            !isfinite(cfnd)) {
            LogError(
                LogInfo,
                LOGERROR,
                "One of the correction factor is not"
                " a real number (cfxw = %f; cfxd = %f; cfnw = %f; cfnd = %f)"
                " in line %d of file %s.",
                cfxw,
                cfxd,
                cfnw,
                cfnd,
                lineno,
                MyFileName
            );
            result = swFALSE;
            goto closeFile;
        }

        // Store values in `SW_MarkovIn`
        week--; // base1 -> base0

        // mean weekly maximum daily temp
        SW_MarkovIn->u_cov[week][0] = t1;
        // mean weekly minimum daily temp
        SW_MarkovIn->u_cov[week][1] = t2;
        // mean weekly variance of maximum daily temp
        SW_MarkovIn->v_cov[week][0][0] = t3;
        // mean weekly covariance of min/max daily temp
        SW_MarkovIn->v_cov[week][0][1] = t4;
        // mean weekly covariance of min/max daily temp
        SW_MarkovIn->v_cov[week][1][0] = t5;
        // mean weekly variance of minimum daily temp
        SW_MarkovIn->v_cov[week][1][1] = t6;
        // correction factor for tmax for wet days
        SW_MarkovIn->cfxw[week] = cfxw;
        // correction factor for tmax for dry days
        SW_MarkovIn->cfxd[week] = cfxd;
        // correction factor for tmin for wet days
        SW_MarkovIn->cfnw[week] = cfnw;
        // correction factor for tmin for dry days
        SW_MarkovIn->cfnd[week] = cfnd;
    }
    if (LogInfo->stopRun) {
        goto closeFile;
    }

    // Check that one line was provided for each week of year
    if (lineno != MAX_WEEKS) {
        LogError(
            LogInfo,
            LOGERROR,
            "File %s provides %d lines; exactly one line is required for "
            "each %d-day week 1-%d.",
            MyFileName,
            lineno,
            WKDAYS,
            MAX_WEEKS
        );
        result = swFALSE;
    }

closeFile: { CloseFile(&f, LogInfo); }

    return result;
}

void SW_MKV_setup(
    SW_MARKOV_INPUTS *SW_MarkovIn,
    size_t Weather_rng_seed,
    unsigned int Weather_genWeathMethod,
    char *txtInFiles[],
    LOG_INFO *LogInfo
) {

    Bool read_prob;
    Bool read_cov;

    SW_MKV_construct(Weather_rng_seed, SW_MarkovIn);
    allocateMKV(SW_MarkovIn, LogInfo);
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }

    read_prob = SW_MKV_read_prob(txtInFiles, SW_MarkovIn, LogInfo);
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }

    if (!read_prob && Weather_genWeathMethod == wgMKV) {
        LogError(
            LogInfo,
            LOGERROR,
            "Weather generator requested but could not open file '%s'.",
            txtInFiles[eMarkovProb]
        );
        return; // Exit function prematurely due to error
    }

    read_cov = SW_MKV_read_cov(txtInFiles, SW_MarkovIn, LogInfo);
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }

    if (!read_cov && Weather_genWeathMethod == wgMKV) {
        LogError(
            LogInfo,
            LOGERROR,
            "Weather generator requested but could not open file '%s'.",
            txtInFiles[eMarkovCov]
        );
    }
}

/**
@brief Estimate weather generator coefficients from observed weather.

Processes precipitation from each simulation year to estimate the daily
probability of a wet day following a wet or dry day, and wet-day precipitation
means and standard deviations. The estimated values are written to each active
site's `MarkovIn` structure.

@param[in,out] SW_Domain Domain and simulation state used to access weather
    inputs; netCDF weather-input state may be updated during reading.
@param[in,out] SW_Runs Per-site weather histories read by the estimator and
    Markov coefficients populated with the estimates.
@param[in] tempVals Temporary buffer passed to the netCDF weather reader;
    unused in text-input mode.
@param[in] nActiveSites Number of active sites to process.
@param[out] siteLogs Per-site log states used to skip sites with errors and
    record site-specific read errors.
@param[out] mainLogInfo Main log state used to record allocation and input
    errors.
*/
void SW_MKV_est_weath_gen_coeff(
    SW_DOMAIN *SW_Domain,
    SW_RUN *SW_Runs,
    // NOLINTNEXTLINE(readability-non-const-parameter)
    double *tempVals,
    size_t nActiveSites,
    LOG_INFO *siteLogs,
    LOG_INFO *mainLogInfo
) {
    const Bool alloc = swTRUE;
    const Bool dealloc = swFALSE;

    const TimeInt n_years = SW_Domain->SW_ConstInfo.ModelIn.endyr -
                            SW_Domain->SW_ConstInfo.ModelIn.startyr + 1;

#if defined(SWNETCDF)
    const IntU prevWeathFileIndex =
        SW_Domain->SW_PathInputs.weathStartFileIndex;
#endif
    size_t site;

    TimeInt year;
    TimeInt nDaysInYear;
    TimeInt doy;
    TimeInt yearIndex = 0;

#if defined(SWNETCDF)
    const Bool readTempPPTOnly = swTRUE;
    const Bool readConstInfo = swFALSE;

    SW_SOIL_RUN_INPUTS *nullSoils = NULL;
#endif

    double wetLimitCM = 0.;      // TODO: make an input to function/program
    Bool removeMissing = swTRUE; // TODO: make an input to function/program

    SW_WGEN_COEFF_INFO coeffInfo;

    init_SW_WGEN_COEFF_INFO(&coeffInfo);
    handle_SW_WGEN_COEFF_INFO(alloc, nActiveSites, &coeffInfo, mainLogInfo);
    checkReturn(mainLogInfo->stopRun);

    // Loop through all years of the simulation
    for (year = 0; year < n_years; year++) {
        // If NC-mode
        // Read current year's weather (read_weather_input)
#if defined(SWNETCDF)
        SW_NCIN_read_inputs(
            SW_Runs,
            SW_Domain,
            readConstInfo,
            tempVals,
            readTempPPTOnly,
            nActiveSites,
            nullSoils,
            siteLogs,
            mainLogInfo
        );
        checkJumpToLabel(mainLogInfo->stopRun, freeMem);
#else
        (void) tempVals;
#endif

#if !defined(SWNETCDF)
        yearIndex = year;
#endif

        // Loop through each site
        for (site = 0; site < nActiveSites; site++) {
            if (siteLogs[site].stopRun) {
                continue; // Skip this site due to error
            }

            // Calculate the relevant information for this year's weather;
            // loop through every day of the year
            nDaysInYear = Time_get_lastdoy_y(year + SW_Domain->startyr);
            for (doy = 0; doy < nDaysInYear; doy++) {
                Bool doyHasFollowWetDay = swFALSE;
                Bool doyHasFollowDryDay = swFALSE;

                // `mkv_prob.in`
                // Function: `get_markov_prob_info()`
                // NOLINTBEGIN(clang-analyzer-core.NullDereference)
                get_markov_prob_info(
                    SW_Runs[site].RunIn.weathRunAllHist[yearIndex].ppt[doy],
                    wetLimitCM,
                    &coeffInfo.nWetDays[site][doy],
                    &coeffInfo.pptMissing[site][doy],
                    &coeffInfo.yestWet[site],
                    &coeffInfo.doyPPTAvg[site][doy],
                    &coeffInfo.doyPPTSqr[site][doy],
                    &doyHasFollowWetDay,
                    &doyHasFollowDryDay
                );

                if (doyHasFollowWetDay) {
                    coeffInfo.nYearsWithFollowWet[site][doy]++;
                }

                if (doyHasFollowDryDay) {
                    coeffInfo.nYearsWithFollowDry[site][doy]++;
                }
                // NOLINTEND(clang-analyzer-core.NullDereference)

                // `mkv_covar.in`
                // Function: `get_markov_covar_info()`
            }
        }
    }

    // Calculate final values for `mkv_prob.in` values

    for (site = 0; site < nActiveSites; site++) {
        for (doy = 0; doy < MAX_DAYS; doy++) {
            // NOLINTNEXTLINE(clang-analyzer-core.NullDereference)
            if (coeffInfo.nWetDays[site][doy] > 0) {
                coeffInfo.doyPPTSqr[site][doy] = final_running_sd(
                    coeffInfo.nWetDays[site][doy],
                    coeffInfo.doyPPTSqr[site][doy]
                );

                if (!removeMissing && coeffInfo.pptMissing[site][doy]) {
                    coeffInfo.doyPPTAvg[site][doy] = SW_MISSING;
                    coeffInfo.doyPPTSqr[site][doy] = SW_MISSING;
                }
            }

            SW_Runs[site].MarkovIn.avg_ppt[doy] =
                coeffInfo.doyPPTAvg[site][doy];
            SW_Runs[site].MarkovIn.std_ppt[doy] =
                coeffInfo.doyPPTSqr[site][doy];
        }
    }

    // Calculate info found in `mkv_prob.in`
    // Function: `calc_markov_prob_info()`
    for (site = 0; site < nActiveSites; site++) {
        calc_markov_prob_info(
            n_years,
            coeffInfo.nWetDays[site],
            coeffInfo.nYearsWithFollowWet[site],
            coeffInfo.nYearsWithFollowDry[site],
            coeffInfo.nYearsWithYestWet[site],
            coeffInfo.nYearsWithYestDry[site],
            SW_Runs[site].MarkovIn.wetprob,
            SW_Runs[site].MarkovIn.dryprob
        );
    }

    // Calculate info found in `mkv_covar.in`
    // Function: `calc_markov_covar_info()`

    // Check valid estimates/finalize for information found in `mkv_prob.in`
    for (site = 0; site < nActiveSites; site++) {
        check_valid_markov_prob_info(&SW_Runs[site].MarkovIn, &siteLogs[site]);
    }

    // Check valid estimates/finalize for information found in `mkv_covar.in`
    // Function: `check_valid_markov_covar_impute()`

#if defined(SWNETCDF)
    SW_Domain->SW_PathInputs.weathStartFileIndex = prevWeathFileIndex;

freeMem:
#endif

    handle_SW_WGEN_COEFF_INFO(dealloc, nActiveSites, &coeffInfo, mainLogInfo);
}
