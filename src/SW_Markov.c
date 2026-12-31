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
@brief Validate and bound estimated wet- and dry-day probabilities.

For each day, if both probabilities are finite, snap them to [0, 1]. If either
is non-finite, log an error identifying the day and return; probabilities for
earlier days may already have been snapped.

@param[in,out] MarkovIn Markov weather-generator inputs whose probabilities are
    checked and snapped.
@param[in,out] LogInfo Logging state updated if a probability is invalid.
*/
static void check_valid_markov_prob_info(
    const SW_MARKOV_INPUTS *MarkovIn, LOG_INFO *LogInfo
) {
    for (TimeInt doy = 0; doy < MAX_DAYS; doy++) {
        if (isfinite(MarkovIn->wetprob[doy]) &&
            isfinite(MarkovIn->dryprob[doy])) {

            if (!missing(MarkovIn->wetprob[doy])) {
                MarkovIn->wetprob[doy] = fmin(MarkovIn->wetprob[doy], 1.0);
                MarkovIn->wetprob[doy] = fmax(MarkovIn->wetprob[doy], 0.0);
            }

            if (!missing(MarkovIn->dryprob[doy])) {
                MarkovIn->dryprob[doy] = fmin(MarkovIn->dryprob[doy], 1.0);
                MarkovIn->dryprob[doy] = fmax(MarkovIn->dryprob[doy], 0.0);
            }
        } else {
            LogError(
                LogInfo,
                LOGERROR,
                "Estimated Markov probabilities for day %d are not finite"
                ": wetprob = %f, dryprob = %f.",
                doy + 1,
                MarkovIn->wetprob[doy],
                MarkovIn->dryprob[doy]
            );

            return;
        }
    }
}

/**
@brief Initialize all weather-generator coefficient buffer pointers to `NULL`.

@param[out] coeffInfo Structure whose buffer pointers are initialized.
*/
static void init_SW_WGEN_COEFF_INFO(SW_WGEN_COEFF_INFO *coeffInfo) {
    coeffInfo->pptMissing = NULL;
    coeffInfo->wTMaxMissing = NULL;
    coeffInfo->wTMinMissing = NULL;
    coeffInfo->yestWet = swFALSE;
    coeffInfo->yestPPTMissing = swFALSE;
    coeffInfo->doyPPTAvg = NULL;
    coeffInfo->doyPPTSqr = NULL;
    coeffInfo->nWetDays = NULL;
    coeffInfo->nYearsWithFollowWet = NULL;
    coeffInfo->nYearsWithFollowDry = NULL;
    coeffInfo->nYearsWithYestWet = NULL;
    coeffInfo->nYearsWithYestDry = NULL;
    coeffInfo->nYearsValidDefYears = NULL;
    coeffInfo->wTmax_C = NULL;
    coeffInfo->wTmin_C = NULL;
    coeffInfo->tMaxVar = NULL;
    coeffInfo->tMinVar = NULL;
    coeffInfo->tMaxMinCovar = NULL;
    coeffInfo->wTmaxCovarMean = NULL;
    coeffInfo->wTminCovarMean = NULL;
    coeffInfo->wTempWetMaxSum = NULL;
    coeffInfo->wTempWetMinSum = NULL;
    coeffInfo->wTempDryMaxSum = NULL;
    coeffInfo->wTempDryMinSum = NULL;
    coeffInfo->wTempMaxSum = NULL;
    coeffInfo->wTempMinSum = NULL;
    coeffInfo->wTempWetMaxAvg = NULL;
    coeffInfo->wTempDryMaxAvg = NULL;
    coeffInfo->wTempWetMinAvg = NULL;
    coeffInfo->wTempDryMinAvg = NULL;
    coeffInfo->nValidWeekDaysMax = NULL;
    coeffInfo->nValidWeekDaysMin = NULL;
    coeffInfo->nValidDaysWeekMax = NULL;
    coeffInfo->nValidDaysWeekMin = NULL;
    coeffInfo->nValidDaysInWetMaxAvg = NULL;
    coeffInfo->nValidDaysInWetMinAvg = NULL;
    coeffInfo->nValidDaysInDryMaxAvg = NULL;
    coeffInfo->nValidDaysInDryMinAvg = NULL;
    coeffInfo->nValidDaysWetMax = NULL;
    coeffInfo->nValidDaysWetMin = NULL;
    coeffInfo->nValidDaysDryMax = NULL;
    coeffInfo->nValidDaysDryMin = NULL;
    coeffInfo->nValidDailyPairs = NULL;
}

/**
@brief Free one site's weather-generator coefficient buffers and clear their
pointers.

@param[in,out] coeffInfo Structure containing the buffers to free.
*/
static void free_SW_WGEN_COEFF_INFO(SW_WGEN_COEFF_INFO *coeffInfo) {
    const IntU nBoolArrs = 3;
    const IntU nDoubleArrs = 2;
    const IntU nWeeklyDoubleArrs = 17;
    const IntU nWeeklyIntArrs = 13;
    const IntU nSize2DArrs = 6;

    double **doubleArrs[] = {&coeffInfo->doyPPTAvg, &coeffInfo->doyPPTSqr};
    double **weeklyDoubleArrs[] = {
        &coeffInfo->wTmax_C,
        &coeffInfo->wTmin_C,
        &coeffInfo->tMaxVar,
        &coeffInfo->tMinVar,
        &coeffInfo->tMaxMinCovar,
        &coeffInfo->wTmaxCovarMean,
        &coeffInfo->wTminCovarMean,
        &coeffInfo->wTempWetMaxSum,
        &coeffInfo->wTempWetMinSum,
        &coeffInfo->wTempDryMaxSum,
        &coeffInfo->wTempDryMinSum,
        &coeffInfo->wTempMaxSum,
        &coeffInfo->wTempMinSum,
        &coeffInfo->wTempWetMaxAvg,
        &coeffInfo->wTempDryMaxAvg,
        &coeffInfo->wTempWetMinAvg,
        &coeffInfo->wTempDryMinAvg
    };
    IntU **weeklyIntArrs[] = {
        &coeffInfo->nValidWeekDaysMax,
        &coeffInfo->nValidWeekDaysMin,
        &coeffInfo->nValidDaysWeekMax,
        &coeffInfo->nValidDaysWeekMin,
        &coeffInfo->nValidDaysInWetMaxAvg,
        &coeffInfo->nValidDaysInWetMinAvg,
        &coeffInfo->nValidDaysInDryMaxAvg,
        &coeffInfo->nValidDaysInDryMinAvg,
        &coeffInfo->nValidDaysWetMax,
        &coeffInfo->nValidDaysWetMin,
        &coeffInfo->nValidDaysDryMax,
        &coeffInfo->nValidDaysDryMin,
        &coeffInfo->nValidDailyPairs
    };
    size_t **size2DArrs[] = {
        &coeffInfo->nWetDays,
        &coeffInfo->nYearsWithFollowWet,
        &coeffInfo->nYearsWithFollowDry,
        &coeffInfo->nYearsWithYestWet,
        &coeffInfo->nYearsWithYestDry,
        &coeffInfo->nYearsValidDefYears
    };
    Bool **boolArrs[] = {
        &coeffInfo->pptMissing,
        &coeffInfo->wTMaxMissing,
        &coeffInfo->wTMinMissing
    };

    IntU index;
    for (index = 0; index < nBoolArrs; index++) {
        if (!isnull(*boolArrs[index])) {
            free((void *) *boolArrs[index]);
            *boolArrs[index] = NULL;
        }
    }

    for (index = 0; index < nDoubleArrs; index++) {
        if (!isnull(*doubleArrs[index])) {
            free((void *) *doubleArrs[index]);
            *doubleArrs[index] = NULL;
        }
    }

    for (index = 0; index < nWeeklyDoubleArrs; index++) {
        if (!isnull(*weeklyDoubleArrs[index])) {
            free((void *) *weeklyDoubleArrs[index]);
            *weeklyDoubleArrs[index] = NULL;
        }
    }

    for (index = 0; index < nWeeklyIntArrs; index++) {
        if (!isnull(*weeklyIntArrs[index])) {
            free((void *) *weeklyIntArrs[index]);
            *weeklyIntArrs[index] = NULL;
        }
    }

    for (index = 0; index < nSize2DArrs; index++) {
        if (!isnull(*size2DArrs[index])) {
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
@param[in,out] coeffInfo Pointer to the per-site coefficient structure array.
@param[out] LogInfo Holds information on warnings and errors
*/
static void handle_SW_WGEN_COEFF_INFO(
    Bool alloc,
    size_t nActiveSites,
    SW_WGEN_COEFF_INFO **coeffInfo,
    LOG_INFO *LogInfo
) {
    const IntU nDailyBoolArrs = 1;
    const IntU nWeeklyBoolArrs = 2;
    const IntU nDoubleArrs = 2;
    const IntU nWeeklyDoubleArrs = 17;
    const IntU nWeeklyIntArrs = 13;
    const IntU nSize2DArrs = 6;

    IntU index;
    size_t site;

    if (!alloc) {
        if (!isnull(*coeffInfo)) {
            for (site = 0; site < nActiveSites; site++) {
                free_SW_WGEN_COEFF_INFO(&(*coeffInfo)[site]);
            }

            free((void *) *coeffInfo);
            *coeffInfo = NULL;
        }

        return;
    }

    *coeffInfo = (SW_WGEN_COEFF_INFO *) Mem_Calloc(
        nActiveSites,
        sizeof(SW_WGEN_COEFF_INFO),
        "handle_SW_WGEN_COEFF_INFO",
        LogInfo
    );
    if (LogInfo->stopRun) {
        return;
    }

    for (site = 0; site < nActiveSites; site++) {
        init_SW_WGEN_COEFF_INFO(&(*coeffInfo)[site]);
    }

    for (site = 0; site < nActiveSites; site++) {
        double **doubleArrs[] = {
            &(*coeffInfo)[site].doyPPTAvg, &(*coeffInfo)[site].doyPPTSqr
        };
        double **weeklyDoubleArrs[] = {
            &(*coeffInfo)[site].wTmax_C,
            &(*coeffInfo)[site].wTmin_C,
            &(*coeffInfo)[site].tMaxVar,
            &(*coeffInfo)[site].tMinVar,
            &(*coeffInfo)[site].tMaxMinCovar,
            &(*coeffInfo)[site].wTmaxCovarMean,
            &(*coeffInfo)[site].wTminCovarMean,
            &(*coeffInfo)[site].wTempWetMaxSum,
            &(*coeffInfo)[site].wTempWetMinSum,
            &(*coeffInfo)[site].wTempDryMaxSum,
            &(*coeffInfo)[site].wTempDryMinSum,
            &(*coeffInfo)[site].wTempMaxSum,
            &(*coeffInfo)[site].wTempMinSum,
            &(*coeffInfo)[site].wTempWetMaxAvg,
            &(*coeffInfo)[site].wTempDryMaxAvg,
            &(*coeffInfo)[site].wTempWetMinAvg,
            &(*coeffInfo)[site].wTempDryMinAvg
        };
        IntU **weeklyIntArrs[] = {
            &(*coeffInfo)[site].nValidWeekDaysMax,
            &(*coeffInfo)[site].nValidWeekDaysMin,
            &(*coeffInfo)[site].nValidDaysWeekMax,
            &(*coeffInfo)[site].nValidDaysWeekMin,
            &(*coeffInfo)[site].nValidDaysInWetMaxAvg,
            &(*coeffInfo)[site].nValidDaysInWetMinAvg,
            &(*coeffInfo)[site].nValidDaysInDryMaxAvg,
            &(*coeffInfo)[site].nValidDaysInDryMinAvg,
            &(*coeffInfo)[site].nValidDaysWetMax,
            &(*coeffInfo)[site].nValidDaysWetMin,
            &(*coeffInfo)[site].nValidDaysDryMax,
            &(*coeffInfo)[site].nValidDaysDryMin,
            &(*coeffInfo)[site].nValidDailyPairs
        };
        size_t **size2DArrs[] = {
            &(*coeffInfo)[site].nWetDays,
            &(*coeffInfo)[site].nYearsWithFollowWet,
            &(*coeffInfo)[site].nYearsWithFollowDry,
            &(*coeffInfo)[site].nYearsWithYestWet,
            &(*coeffInfo)[site].nYearsWithYestDry,
            &(*coeffInfo)[site].nYearsValidDefYears
        };
        Bool **boolArrs[] = {&(*coeffInfo)[site].pptMissing};
        Bool **weeklyBoolArrs[] = {
            &(*coeffInfo)[site].wTMaxMissing, &(*coeffInfo)[site].wTMinMissing
        };

        for (index = 0; index < nDailyBoolArrs; index++) {
            *boolArrs[index] = (Bool *) Mem_Calloc(
                MAX_DAYS, sizeof(Bool), "handle_SW_WGEN_COEFF_INFO", LogInfo
            );
            if (LogInfo->stopRun) {
                goto allocationFailure;
            }
        }

        for (index = 0; index < nWeeklyBoolArrs; index++) {
            *weeklyBoolArrs[index] = (Bool *) Mem_Calloc(
                MAX_WEEKS, sizeof(Bool), "handle_SW_WGEN_COEFF_INFO", LogInfo
            );
            if (LogInfo->stopRun) {
                goto allocationFailure;
            }
        }

        for (index = 0; index < nDoubleArrs; index++) {
            *doubleArrs[index] = (double *) Mem_Calloc(
                MAX_DAYS, sizeof(double), "handle_SW_WGEN_COEFF_INFO", LogInfo
            );
            if (LogInfo->stopRun) {
                goto allocationFailure;
            }
        }

        for (index = 0; index < nWeeklyDoubleArrs; index++) {
            *weeklyDoubleArrs[index] = (double *) Mem_Calloc(
                MAX_WEEKS, sizeof(double), "handle_SW_WGEN_COEFF_INFO", LogInfo
            );
            if (LogInfo->stopRun) {
                goto allocationFailure;
            }
        }

        for (index = 0; index < nWeeklyIntArrs; index++) {
            *weeklyIntArrs[index] = (IntU *) Mem_Calloc(
                MAX_WEEKS, sizeof(IntU), "handle_SW_WGEN_COEFF_INFO", LogInfo
            );
            if (LogInfo->stopRun) {
                goto allocationFailure;
            }
        }

        for (index = 0; index < nSize2DArrs; index++) {
            *size2DArrs[index] = (size_t *) Mem_Calloc(
                MAX_DAYS, sizeof(size_t), "handle_SW_WGEN_COEFF_INFO", LogInfo
            );
            if (LogInfo->stopRun) {
                goto allocationFailure;
            }
        }
    }

    return;

allocationFailure:
    for (site = 0; site < nActiveSites; site++) {
        free_SW_WGEN_COEFF_INFO(&(*coeffInfo)[site]);
    }

    free((void *) *coeffInfo);
    *coeffInfo = NULL;
}

/**
@brief Update precipitation statistics and wet/dry transition state for one
day of observed weather.

A day is wet when `ppt` is not missing and exceeds `wetLimitCM`. Wet-day
precipitation updates the running mean and squared-deviation accumulator.
Missing precipitation is recorded in `pptMissing`, does not update those
statistics, and is treated as dry for the next day's previous-day state.
Valid counts are updated only when both the current and previous
precipitation values are present and the current day is not the first day of
the simulation. After updating the transition counts, `yestWet` is set to the
current day's classification and `yestPPTMissing` records whether the current
precipitation value is missing.

@param[in] ppt Observed precipitation for the current day.
@param[in] wetLimitCM Precipitation threshold; a non-missing value strictly
above it is considered wet.
@param[in] doy Zero-based day of year currently being processed.
@param[in] firstDayOfSim Whether the current day is the first day of the
simulation.
@param[in,out] coeffInfo Weather-generation coefficient information to update
for the current day.
*/
static void get_markov_prob_info(
    double ppt,
    double wetLimitCM,
    TimeInt doy,
    Bool firstDayOfSim,
    SW_WGEN_COEFF_INFO *coeffInfo
) {
    // NOLINTBEGIN(clang-analyzer-core.NullDereference)
    double prevMean = coeffInfo->doyPPTAvg[doy];
    Bool missingPPT = (Bool) missing(ppt);
    Bool yestMissingPPT = coeffInfo->yestPPTMissing;

    Bool isWet = (Bool) (!missingPPT && GT(ppt, wetLimitCM));
    Bool doyHasFollowWetDay = swFALSE;
    Bool doyHasFollowDryDay = swFALSE;

    if (isWet) {
        coeffInfo->nWetDays[doy]++;

        coeffInfo->doyPPTAvg[doy] =
            get_running_mean(coeffInfo->nWetDays[doy], prevMean, ppt);

        coeffInfo->doyPPTSqr[doy] +=
            get_running_sqr(prevMean, coeffInfo->doyPPTAvg[doy], ppt);
    }

    if (!missingPPT) {
        coeffInfo->nYearsValidDefYears[doy]++;
    }

    coeffInfo->pptMissing[doy] =
        (Bool) (coeffInfo->pptMissing[doy] || missingPPT);

    if (!firstDayOfSim && !yestMissingPPT) {
        doyHasFollowWetDay = coeffInfo->yestWet;
        doyHasFollowDryDay = (Bool) !coeffInfo->yestWet;
    }

    coeffInfo->yestWet = isWet;
    coeffInfo->yestPPTMissing = missingPPT;

    if (!firstDayOfSim && !missingPPT && !yestMissingPPT) {
        if (doyHasFollowWetDay) {
            coeffInfo->nYearsWithYestWet[doy]++;

            // Wet day follows a wet yesterday, `yest` is updated
            // to today's status
            if (isWet) {
                coeffInfo->nYearsWithFollowWet[doy]++;
            }
        }

        if (doyHasFollowDryDay) {
            coeffInfo->nYearsWithYestDry[doy]++;

            // Wet day follows a dry yesterday, `yest` is updated
            // to today's status
            if (isWet) {
                coeffInfo->nYearsWithFollowDry[doy]++;
            }
        }
    }
    // NOLINTEND(clang-analyzer-core.NullDereference)
}

/**
@brief Calculate the wet- and dry-day transition probabilities for each day
of the year from observed precipitation counts.

These values provide the wet- and dry-day probabilities used in `mkv_prob.in`.

For each day, `wetProb` is the probability of a wet day following a wet day,
and `dryProb` is the probability of a wet day following a dry day. If there
are no observations for the corresponding previous-day condition, the baseline
wet-day frequency is used. That baseline is calculated from `nWetDays` and
`nYearsValidDefYears`.

@param[in] removeMissing Whether missing precipitation values are excluded
    from the probability calculations.
@param[in,out] coeffInfo Accumulated precipitation statistics and counts to use
    and update for each day of the year.
@param[out] wetProb Probability of a wet day following a wet day for each day
    of the year.
@param[out] dryProb Probability of a wet day following a dry day for each day
    of the year.
@param[out] avg_ppt Mean wet-day precipitation for each day of the year.
@param[out] std_ppt Standard deviation of wet-day precipitation for each day
    of the year.
*/
static void calc_markov_prob_info(
    Bool removeMissing,
    SW_WGEN_COEFF_INFO *coeffInfo,
    double *wetProb,
    double *dryProb,
    double *avg_ppt,
    double *std_ppt
) {
    Bool setToMissing;

    double wetDayProbDef;

    for (TimeInt doy = 0; doy < MAX_DAYS; doy++) {
        // NOLINTNEXTLINE(clang-analyzer-core.NullDereference)
        setToMissing = (Bool) (coeffInfo->pptMissing[doy] && !removeMissing);

        // Probablity of a wet day for this doy
        wetDayProbDef = SW_MISSING;
        if (!setToMissing && coeffInfo->nYearsValidDefYears[doy] > 0) {
            wetDayProbDef = (double) coeffInfo->nWetDays[doy] /
                            (double) coeffInfo->nYearsValidDefYears[doy];
        }

        // Probablity of this doy to be a wet day following a wet day
        wetProb[doy] = wetDayProbDef;
        if (!setToMissing && coeffInfo->nYearsWithYestWet[doy] > 0) {
            wetProb[doy] = (double) coeffInfo->nYearsWithFollowWet[doy] /
                           (double) coeffInfo->nYearsWithYestWet[doy];
        }

        // Probablity of this doy to be a wet day following a dry day
        dryProb[doy] = wetDayProbDef;
        if (!setToMissing && coeffInfo->nYearsWithYestDry[doy] > 0) {
            dryProb[doy] = (double) coeffInfo->nYearsWithFollowDry[doy] /
                           (double) coeffInfo->nYearsWithYestDry[doy];
        }

        if (!setToMissing && coeffInfo->nWetDays[doy] > 0) {
            coeffInfo->doyPPTSqr[doy] = final_running_sd(
                coeffInfo->nWetDays[doy], coeffInfo->doyPPTSqr[doy]
            );
        }

        avg_ppt[doy] = std_ppt[doy] = SW_MISSING;
        if (!setToMissing && coeffInfo->nYearsValidDefYears[doy] > 0) {
            avg_ppt[doy] = coeffInfo->doyPPTAvg[doy];
            std_ppt[doy] = coeffInfo->doyPPTSqr[doy];
        }
    }
}

/**
@brief Accumulate a value while applying the missing-value policy.

@param[in] valMissing Whether the value to add is missing
@param[in] valToAdd Value to add to the accumulated total
@param[in,out] val Accumulated total; set to missing when required
@param[in,out] nValidVals Number of valid values accumulated
*/
static void handle_covar_missing_info(
    Bool valMissing, double valToAdd, double *val, IntU *nValidVals
) {
    if (!valMissing) {
        if (*nValidVals == 0) {
            *val = 0.;
        }

        *val += valToAdd;

        (*nValidVals)++;
    }
}

/**
@brief Update a pooled daily mean using the current week's values - weighing
all weeks/daily values equally.

@param[in] weeklyVal Sum of the values accumulated for the current week
@param[in] prevMean Mean of the previously accumulated daily values
@param[in] nValidDaysInWeek Number of valid daily values in the current week
@param[in,out] nValidVals Number of valid daily values accumulated
@param[in,out] val Running mean to update
*/
static void handle_weekly_covar_mean_info(
    double weeklyVal,
    double prevMean,
    IntU nValidDaysInWeek,
    IntU *nValidVals,
    double *val
) {
    if (!missing(weeklyVal) && nValidDaysInWeek > 0) {
        *val = prevMean + (weeklyVal - nValidDaysInWeek * prevMean) /
                              (*nValidVals + nValidDaysInWeek);
        *nValidVals += nValidDaysInWeek;
    }
}

/**
@brief Finalize the running means for the specified week.

@param[in,out] coeffInfo Weather-generation coefficient information to update
@param[in] week Zero-based week index to finalize
*/
static void handle_covar_running_means(
    SW_WGEN_COEFF_INFO *coeffInfo, TimeInt week
) {
    // Average weekly temp max/min
    handle_weekly_covar_mean_info(
        coeffInfo->wTempMaxSum[week],
        coeffInfo->wTmax_C[week],
        coeffInfo->nValidWeekDaysMax[week],
        &coeffInfo->nValidDaysWeekMax[week],
        &coeffInfo->wTmax_C[week]
    );

    handle_weekly_covar_mean_info(
        coeffInfo->wTempMinSum[week],
        coeffInfo->wTmin_C[week],
        coeffInfo->nValidWeekDaysMin[week],
        &coeffInfo->nValidDaysWeekMin[week],
        &coeffInfo->wTmin_C[week]
    );

    // Average weekly wet day max/min temp
    handle_weekly_covar_mean_info(
        coeffInfo->wTempWetMaxSum[week],
        coeffInfo->wTempWetMaxAvg[week],
        coeffInfo->nValidDaysInWetMaxAvg[week],
        &coeffInfo->nValidDaysWetMax[week],
        &coeffInfo->wTempWetMaxAvg[week]
    );

    handle_weekly_covar_mean_info(
        coeffInfo->wTempWetMinSum[week],
        coeffInfo->wTempWetMinAvg[week],
        coeffInfo->nValidDaysInWetMinAvg[week],
        &coeffInfo->nValidDaysWetMin[week],
        &coeffInfo->wTempWetMinAvg[week]
    );

    // Average weekly dry day max/min temp
    handle_weekly_covar_mean_info(
        coeffInfo->wTempDryMaxSum[week],
        coeffInfo->wTempDryMaxAvg[week],
        coeffInfo->nValidDaysInDryMaxAvg[week],
        &coeffInfo->nValidDaysDryMax[week],
        &coeffInfo->wTempDryMaxAvg[week]
    );

    handle_weekly_covar_mean_info(
        coeffInfo->wTempDryMinSum[week],
        coeffInfo->wTempDryMinAvg[week],
        coeffInfo->nValidDaysInDryMinAvg[week],
        &coeffInfo->nValidDaysDryMin[week],
        &coeffInfo->wTempDryMinAvg[week]
    );
}

/**
@brief Helper function to `SW_MKV_est_weath_gen_coeff()` to calculate the
relevant information per-day found within `mkv_covar.in`

The following calculated covariates are stored/returned in `coeffInfo`:
    1) Weekly maximum and minimum temperature means
    2) Wet- and dry-day maximum and minimum means
    3) Running variances of weekly maximum and minimum temperatures, and their
       running covariance
    4) At the end of a week or year, the function finalizes these statistics
       for the week of the current year and advances `*week`.

@note Welford/Knuth algorithm will be used as the running covariance
      calculation method

@param[in] doy Zero-based day of year currently being processed
@param[in] lastDoy Number of days in the current year
@param[in] tempMax Daily maximum temperature (&deg;C)
@param[in] tempMin Daily minimum temperature (&deg;C)
@param[in] wetLimitCM Precipitation threshold (cm) for classifying a day as wet
@param[in] ppt Daily precipitation (cm)
@param[in,out] week Current zero-based week index; advanced at the end of a
                    week or year
@param[in,out] coeffInfo Weather-generation coefficient information to update
*/
static void get_markov_covar_info(
    TimeInt doy,
    TimeInt lastDoy,
    double tempMax,
    double tempMin,
    double wetLimitCM,
    double ppt,
    TimeInt *week,
    SW_WGEN_COEFF_INFO *coeffInfo
) {
    Bool missingMax = (Bool) missing(tempMax);
    Bool missingMin = (Bool) missing(tempMin);
    Bool isWet = (Bool) (!missing(ppt) && GT(ppt, wetLimitCM));
    Bool endOfWeek = (Bool) (((doy + 1) % WKDAYS == 0) || doy == lastDoy - 1);

    double prevCovarMaxMean = coeffInfo->wTmaxCovarMean[*week];
    double prevCovarMinMean = coeffInfo->wTminCovarMean[*week];

    double currentCovarMaxMean;
    double currentCovarMinMean;
    IntU nValidCovar;

    coeffInfo->wTMaxMissing[*week] =
        (Bool) (coeffInfo->wTMaxMissing[*week] || missingMax);
    coeffInfo->wTMinMissing[*week] =
        (Bool) (coeffInfo->wTMinMissing[*week] || missingMin);

    // Accumulate weekly temperature totals.
    handle_covar_missing_info(
        missingMax,
        tempMax,
        &coeffInfo->wTempMaxSum[*week],
        &coeffInfo->nValidWeekDaysMax[*week]
    );

    handle_covar_missing_info(
        missingMin,
        tempMin,
        &coeffInfo->wTempMinSum[*week],
        &coeffInfo->nValidWeekDaysMin[*week]
    );

    // Accumulate wet/dry temperature totals.
    if (isWet) {
        handle_covar_missing_info(
            missingMax,
            tempMax,
            &coeffInfo->wTempWetMaxSum[*week],
            &coeffInfo->nValidDaysInWetMaxAvg[*week]
        );

        handle_covar_missing_info(
            missingMin,
            tempMin,
            &coeffInfo->wTempWetMinSum[*week],
            &coeffInfo->nValidDaysInWetMinAvg[*week]
        );
    } else if (!missing(ppt)) {
        handle_covar_missing_info(
            missingMax,
            tempMax,
            &coeffInfo->wTempDryMaxSum[*week],
            &coeffInfo->nValidDaysInDryMaxAvg[*week]
        );

        handle_covar_missing_info(
            missingMin,
            tempMin,
            &coeffInfo->wTempDryMinSum[*week],
            &coeffInfo->nValidDaysInDryMinAvg[*week]
        );
    }

    // Accumulate covariance from complete daily pairs within each week.
    if (!missingMax && !missingMin) {
        nValidCovar = coeffInfo->nValidDailyPairs[*week] + 1;
        currentCovarMaxMean =
            get_running_mean(nValidCovar, prevCovarMaxMean, tempMax);
        currentCovarMinMean =
            get_running_mean(nValidCovar, prevCovarMinMean, tempMin);

        coeffInfo->tMaxVar[*week] +=
            get_running_sqr(prevCovarMaxMean, currentCovarMaxMean, tempMax);
        coeffInfo->tMinVar[*week] +=
            get_running_sqr(prevCovarMinMean, currentCovarMinMean, tempMin);
        coeffInfo->tMaxMinCovar[*week] +=
            (tempMax - currentCovarMaxMean) * (tempMin - prevCovarMinMean);

        coeffInfo->wTmaxCovarMean[*week] = currentCovarMaxMean;
        coeffInfo->wTminCovarMean[*week] = currentCovarMinMean;
        coeffInfo->nValidDailyPairs[*week] = nValidCovar;
    }

    // Finalize weekly statistics at the week/year boundary.
    if (endOfWeek) {
        handle_covar_running_means(coeffInfo, *week);

        coeffInfo->wTempWetMaxSum[*week] = coeffInfo->wTempWetMinSum[*week] =
            coeffInfo->wTempDryMaxSum[*week] =
                coeffInfo->wTempDryMinSum[*week] = 0.;
        coeffInfo->nValidDaysInWetMaxAvg[*week] =
            coeffInfo->nValidDaysInWetMinAvg[*week] =
                coeffInfo->nValidDaysInDryMaxAvg[*week] =
                    coeffInfo->nValidDaysInDryMinAvg[*week] = 0;

        coeffInfo->wTempMaxSum[*week] = coeffInfo->wTempMinSum[*week] = 0;

        coeffInfo->nValidWeekDaysMax[*week] =
            coeffInfo->nValidWeekDaysMin[*week] = 0;

        (*week)++;
    }
}

/**
@brief Calculate the wet- or dry-day temperature offset from the weekly mean.

If no valid subset years are available, the weekly mean is used as the subset
mean. Returns `SW_MISSING` if either mean is missing.

@param[in] subsetAvg Mean for the wet- or dry-day subset
@param[in] weeklyAvg Overall mean for the week
@param[in] nValidDays Number of valid observations in the subset
@return Difference between the subset and weekly means, or `SW_MISSING`
*/
static double get_covar_offset(
    double subsetAvg, double weeklyAvg, IntU nValidDays
) {
    if (nValidDays == 0) {
        subsetAvg = weeklyAvg;
    }

    if (missing(subsetAvg) || missing(weeklyAvg)) {
        return SW_MISSING;
    }

    return subsetAvg - weeklyAvg;
}

/**
@brief Helper function to `SW_MKV_est_weath_gen_coeff()` to calculate the
relevant information per-day found within `mkv_covar.in`

@param[in] typeCFTemp Temperature correction selection: `none`, `all`, `wet`,
                        or `dry`
@param[in] removeMissing Whether missing weather values are excluded from
                         calculations
@param[in] coeffInfo Accumulated weather-generation coefficient information
@param[out] cfxw Wet-day maximum-temperature offsets for each week
@param[out] cfxd Dry-day maximum-temperature offsets for each week
@param[out] cfnw Wet-day minimum-temperature offsets for each week
@param[out] cfnd Dry-day minimum-temperature offsets for each week
@param[out] wTempMax Weekly mean maximum temperatures
@param[out] wTempMin Weekly mean minimum temperatures
@param[out] tMaxVar Weekly variances of maximum temperatures
@param[out] tMaxMinCovar Weekly covariances of maximum and minimum
                         temperatures
@param[out] tMinVar Weekly variances of minimum temperatures
*/
static void calc_markov_covar_info(
    char *typeCFTemp,
    Bool removeMissing,
    SW_WGEN_COEFF_INFO *coeffInfo,
    double *cfxw,
    double *cfxd,
    double *cfnw,
    double *cfnd,
    double *wTempMax,
    double *wTempMin,
    double *tMaxVar,
    double *tMaxMinCovar,
    double *tMinVar
) {
    Bool noneType = (Bool) (Str_CompareI(typeCFTemp, (char *) "none") == 0);
    Bool allType = (Bool) (Str_CompareI(typeCFTemp, (char *) "all") == 0);
    Bool wetType = (Bool) (Str_CompareI(typeCFTemp, (char *) "wet") == 0);
    Bool dryType = (Bool) (Str_CompareI(typeCFTemp, (char *) "dry") == 0);

    double weekMaxAvg;
    double weekMinAvg;

    double denominator;

    for (TimeInt week = 0; week < MAX_WEEKS; week++) {

        tMaxVar[week] = tMaxMinCovar[week] = tMinVar[week] = SW_MISSING;

        // NOLINTNEXTLINE(clang-analyzer-core.NullDereference)
        if (((!coeffInfo->wTMaxMissing[week] && !coeffInfo->wTMinMissing[week]
             ) ||
             removeMissing) &&
            coeffInfo->nValidDailyPairs[week] > 1) {

            // Don't use final_running_sd() since we would square the resulting
            // value anyway, so we simply divide the running square by the
            // following denominator.
            denominator = coeffInfo->nValidDailyPairs[week] - 1;
            tMaxVar[week] = coeffInfo->tMaxVar[week] / denominator;
            tMaxMinCovar[week] = coeffInfo->tMaxMinCovar[week] / denominator;
            tMinVar[week] = coeffInfo->tMinVar[week] / denominator;
        }

        wTempMax[week] = wTempMin[week] = SW_MISSING;
        if ((!coeffInfo->wTMaxMissing[week] || removeMissing) &&
            coeffInfo->nValidDaysWeekMax[week] > 0) {

            wTempMax[week] = coeffInfo->wTmax_C[week];
        }
        if ((!coeffInfo->wTMinMissing[week] || removeMissing) &&
            coeffInfo->nValidDaysWeekMin[week] > 0) {

            wTempMin[week] = coeffInfo->wTmin_C[week];
        }

        cfxw[week] = cfxd[week] = cfnw[week] = cfnd[week] = 0.;
        if (!noneType) {
            weekMaxAvg = wTempMax[week];
            weekMinAvg = wTempMin[week];

            if (allType || wetType) {
                cfxw[week] = cfnw[week] = SW_MISSING;

                if (!coeffInfo->wTMaxMissing[week] || removeMissing) {
                    cfxw[week] = get_covar_offset(
                        coeffInfo->wTempWetMaxAvg[week],
                        weekMaxAvg,
                        coeffInfo->nValidDaysWetMax[week]
                    );
                }

                if (!coeffInfo->wTMinMissing[week] || removeMissing) {
                    cfnw[week] = get_covar_offset(
                        coeffInfo->wTempWetMinAvg[week],
                        weekMinAvg,
                        coeffInfo->nValidDaysWetMin[week]
                    );
                }
            }

            if (allType || dryType) {
                cfxd[week] = cfnd[week] = SW_MISSING;

                if (!coeffInfo->wTMaxMissing[week] || removeMissing) {
                    cfxd[week] = get_covar_offset(
                        coeffInfo->wTempDryMaxAvg[week],
                        weekMaxAvg,
                        coeffInfo->nValidDaysDryMax[week]
                    );
                }

                if (!coeffInfo->wTMinMissing[week] || removeMissing) {
                    cfnd[week] = get_covar_offset(
                        coeffInfo->wTempDryMinAvg[week],
                        weekMinAvg,
                        coeffInfo->nValidDaysDryMin[week]
                    );
                }
            }
        }
    }
}

/**
@brief Impute missing values in a circular series using neighboring means.

For each missing value, averages the values at equal distances before and
after it, wrapping around the series boundaries. A value is imputed only when
all required neighbors are present. Existing non-missing values are unchanged.
No values are imputed when the span is zero or is at least the series length.

@param[in] inputSize Number of values in the series
@param[in] imputeSpan Number of neighboring values on each side to use
@param[in,out] valSet Series to scan and update in place
*/
static void impute_values_mean(
    IntU inputSize, IntU imputeSpan, double valSet[]
) {
    if (inputSize == 0 || imputeSpan == 0 || imputeSpan >= inputSize) {
        return;
    }

    const IntU nImputeVals = 2 * imputeSpan;

    double imputeSum;
    double behindVal;
    double forwardVal;

    IntU behindIndex;
    IntU forwardIndex;

    Bool canImpute;

    for (IntU val = 0; val < inputSize; val++) {
        if (!missing(valSet[val])) {
            continue;
        }

        imputeSum = 0.;
        canImpute = swTRUE;

        for (IntU span = 1; span <= imputeSpan && canImpute; span++) {
            // Wrap around if the behind/forward index is less than
            // index 0 and/or greater than inputSize - 1
            behindIndex = (val + inputSize - span) % inputSize;
            forwardIndex = (val + span) % inputSize;

            behindVal = valSet[behindIndex];
            forwardVal = valSet[forwardIndex];

            canImpute = (Bool) !(missing(behindVal) || missing(forwardVal));

            imputeSum += (behindVal + forwardVal);
        }

        if (canImpute) {
            valSet[val] = imputeSum / nImputeVals;
        }
    }
}

/**
@brief Count missing values in a series and optionally impute them.

@param[in] inputSize Number of values in the series
@param[in] imputeSpan Number of neighboring values on each side to use
@param[in,out] valSet Series to scan and optionally update in place
@param[in] imputeValues Whether to impute missing values

@return Number of missing values found before imputation
*/
static IntU count_and_impute_values_mean(
    IntU inputSize, IntU imputeSpan, double valSet[], Bool imputeValues
) {
    IntU nMissingVals = 0;

    for (IntU val = 0; val < inputSize; val++) {
        nMissingVals += missing(valSet[val]) ? 1 : 0;
    }

    if (imputeValues && nMissingVals > 0) {
        impute_values_mean(inputSize, imputeSpan, valSet);
    }

    return nMissingVals;
}

#ifdef SWDEBUG
// Expose the static imputation helpers to unit tests.
// NOLINTBEGIN(cppcoreguidelines-avoid-non-const-global-variables)
void (*test_impute_values_mean)(IntU, IntU, double[]) = &impute_values_mean;
IntU (*test_count_and_impute_values_mean)(IntU, IntU, double[], Bool) =
    &count_and_impute_values_mean;
// NOLINTEND(cppcoreguidelines-avoid-non-const-global-variables)
#endif

/**
@brief Check estimated Markov coefficients for missing values.

When `imputeType` is `"mean"`, imputes missing values in daily and weekly
coefficient series. Otherwise, logs an error if any estimated values are
missing. Missing-value totals are counted before imputation.

@param[in] imputeType Imputation method; `"mean"` enables mean imputation
@param[in] imputeSpan Number of neighboring values on each side to use
@param[in,out] SW_MarkovIn Markov coefficients to check and optionally update
@param[in,out] LogInfo Logging state updated if missing values remain without
    imputation
*/
static void check_valid_markov_impute(
    const char *imputeType,
    IntU imputeSpan,
    SW_MARKOV_INPUTS *SW_MarkovIn,
    LOG_INFO *LogInfo
) {
    const Bool imputeTypeMean =
        (Bool) (Str_CompareI((char *) imputeType, (char *) "mean") == 0);
    const SW_MARKOV_IMPUTE_SERIES series[] = {
        {SW_MarkovIn->wetprob, MAX_DAYS, swTRUE},
        {SW_MarkovIn->dryprob, MAX_DAYS, swTRUE},
        {SW_MarkovIn->avg_ppt, MAX_DAYS, swTRUE},
        {SW_MarkovIn->std_ppt, MAX_DAYS, swTRUE},
        {SW_MarkovIn->cfxw, MAX_WEEKS, swFALSE},
        {SW_MarkovIn->cfxd, MAX_WEEKS, swFALSE},
        {SW_MarkovIn->cfnw, MAX_WEEKS, swFALSE},
        {SW_MarkovIn->cfnd, MAX_WEEKS, swFALSE}
    };
    size_t nArrs = sizeof(series) / sizeof(series[0]);
    IntU nMissingVals;

    IntU nDaysMissing = 0;
    IntU nWeeksMissing = 0;
    IntU nDailyVars = 0;
    IntU nWeeklyVars = 0;

    for (size_t arr = 0; arr < nArrs; arr++) {
        nMissingVals = count_and_impute_values_mean(
            series[arr].length, imputeSpan, series[arr].values, imputeTypeMean
        );

        if (series[arr].isDaily) {
            nDailyVars++;
            nDaysMissing += nMissingVals;
        } else {
            nWeeklyVars++;
            nWeeksMissing += nMissingVals;
        }
    }

    nWeeksMissing += count_and_impute_values_mean(
        MAX_WEEKS, imputeSpan, SW_MarkovIn->tMaxVar, imputeTypeMean
    );
    nWeeklyVars++;

    nWeeksMissing += count_and_impute_values_mean(
        MAX_WEEKS, imputeSpan, SW_MarkovIn->tMaxMinCovar, imputeTypeMean
    );
    nWeeklyVars++;

    nWeeksMissing += count_and_impute_values_mean(
        MAX_WEEKS, imputeSpan, SW_MarkovIn->tMinVar, imputeTypeMean
    );
    nWeeklyVars++;

    nWeeksMissing += count_and_impute_values_mean(
        MAX_WEEKS, imputeSpan, SW_MarkovIn->wTempMax, imputeTypeMean
    );
    nWeeklyVars++;

    nWeeksMissing += count_and_impute_values_mean(
        MAX_WEEKS, imputeSpan, SW_MarkovIn->wTempMin, imputeTypeMean
    );
    nWeeklyVars++;

    if (!imputeTypeMean && (nDaysMissing > 0 || nWeeksMissing > 0)) {
        LogError(
            LogInfo,
            LOGERROR,
            "Weather-generator coefficient imputation is disabled. "
            "%u days across %u daily variables and %u weeks across %u weekly "
            "variables have missing values after estimation.",
            nDaysMissing,
            nDailyVars,
            nWeeksMissing,
            nWeeklyVars
        );
    }
}

#if !defined(SWNETCDF)
/**
@brief Write one estimated weather-generator coefficient text file.

@param[in] filePtr Open text file to write to
@param[in] fileName Name of `filePtr`, used in error messages
@param[in] header Header line to write
@param[in] valueFormat printf-style format for coefficient values
@param[in] nRows Number of time units to write
@param[in] nValues Number of coefficient series in `values`
@param[in] values Coefficient series ordered as columns in each output row
@param[in,out] LogInfo Logging state updated on write errors
*/
static void write_mkv_text_file(
    FILE *filePtr,
    const char *fileName,
    const char *header,
    const char *valueFormat,
    size_t nRows,
    size_t nValues,
    const double *const values[],
    LOG_INFO *LogInfo
) {
    int res = fprintf(filePtr, "%s", header);
    if (res < 0) {
        LogError(
            LogInfo,
            LOGERROR,
            "Error occurred when writing header to %s.",
            fileName
        );

        return;
    }

    for (size_t row = 0; row < nRows; row++) {
        res = fprintf(filePtr, "%zu", row + 1);
        if (res < 0) {
            LogError(
                LogInfo,
                LOGERROR,
                "Error occurred when writing line to %s.",
                fileName
            );

            return;
        }

        for (size_t value = 0; value < nValues; value++) {
            res = fprintf(filePtr, "\t");
            if (res < 0) {
                LogError(
                    LogInfo,
                    LOGERROR,
                    "Error occurred when writing line to %s.",
                    fileName
                );

                return;
            }

            res = fprintf(filePtr, valueFormat, values[value][row]);
            if (res < 0) {
                LogError(
                    LogInfo,
                    LOGERROR,
                    "Error occurred when writing line to %s.",
                    fileName
                );

                return;
            }
        }

        res = fprintf(filePtr, "\n");
        if (res < 0) {
            LogError(
                LogInfo,
                LOGERROR,
                "Error occurred when writing line to %s.",
                fileName
            );

            return;
        }
    }

    res = fflush(filePtr);
    if (res < 0) {
        LogError(
            LogInfo,
            LOGERROR,
            "Error occurred when writing to file %s.",
            fileName
        );

        return;
    }
}

/**
@brief Write estimated weather-generator coefficients to text files.

Writes daily wet/dry transition probabilities and precipitation statistics,
followed by weekly temperature means, covariance, and wet/dry correction
factors

@param[in] SW_MarkovIn Estimated weather-generator coefficients to write
@param[in] filePtrs Two open file pointers ordered as probability and covariance
@param[in] fileNames Two file names ordered as probability and covariance
@param[in,out] LogInfo Logging state updated on write errors
*/
static void write_mkv_text_files(
    SW_MARKOV_INPUTS *SW_MarkovIn,
    FILE *filePtrs[],
    char *fileNames[],
    LOG_INFO *LogInfo
) {
    const char *probHeader = "# DOY\tp_W_W\tp_W_D\tPPT_avg\tPPT_sd\n";
    const char *covarHeader =
        "#\tWEEK\twTmax_C\twTmin_C\tvar_MAX\tcov_MAXMIN\tcov_MINMAX\tvar_"
        "MIN\tCF_Tmax_wet\tCF_Tmax_dry\tCF_Tmin_wet\tCF_Tmin_dry\n";
    const double *const probVals[] = {
        SW_MarkovIn->wetprob,
        SW_MarkovIn->dryprob,
        SW_MarkovIn->avg_ppt,
        SW_MarkovIn->std_ppt
    };
    const double *const covarVals[] = {
        SW_MarkovIn->wTempMax,
        SW_MarkovIn->wTempMin,
        SW_MarkovIn->tMaxVar,
        SW_MarkovIn->tMaxMinCovar,
        SW_MarkovIn->tMaxMinCovar,
        SW_MarkovIn->tMinVar,
        SW_MarkovIn->cfxw,
        SW_MarkovIn->cfxd,
        SW_MarkovIn->cfnw,
        SW_MarkovIn->cfnd
    };
    const size_t nProbVals = sizeof probVals / sizeof probVals[0];
    const size_t nCovarVals = sizeof covarVals / sizeof covarVals[0];

    write_mkv_text_file(
        filePtrs[0],
        fileNames[0],
        probHeader,
        "%2.6f",
        MAX_DAYS,
        nProbVals,
        probVals,
        LogInfo
    );
    if (LogInfo->stopRun) {
        return;
    }

    write_mkv_text_file(
        filePtrs[1],
        fileNames[1],
        covarHeader,
        "% 3.6f",
        MAX_WEEKS,
        nCovarVals,
        covarVals,
        LogInfo
    );
}

/**
@brief Create text files and store estimated weather-generator coefficients.

Creates the destination directories when needed, opens one probability file
and one covariance file for writing, and writes the estimated coefficients to
them

@param[in] SW_MarkovIn Estimated weather-generator coefficients to write
@param[in] fileNames Two output file paths ordered as probability and covariance
@param[in,out] LogInfo Logging state updated on file or write errors
*/
static void create_mkv_text_files(
    SW_MARKOV_INPUTS *SW_MarkovIn, char *fileNames[], LOG_INFO *LogInfo
) {
    char dirName[MAX_FILENAMESIZE] = "\0";

    FILE *filePtrs[] = {NULL, NULL};
    const size_t nFiles = sizeof filePtrs / sizeof filePtrs[0];

    for (size_t file = 0; file < nFiles; file++) {
        // Create files
        DirName(fileNames[file], dirName, LogInfo);
        if (LogInfo->stopRun) {
            goto closeFile;
        }

        if (!DirExists(dirName)) {
            MkDir(dirName, LogInfo);
            if (LogInfo->stopRun) {
                goto closeFile;
            }
        }

        filePtrs[file] = OpenFile(fileNames[file], "w", LogInfo);
        if (LogInfo->stopRun) {
            goto closeFile;
        }
    }

    write_mkv_text_files(SW_MarkovIn, filePtrs, fileNames, LogInfo);

closeFile:
    for (size_t file = 0; file < nFiles; file++) {
        if (!isnull(filePtrs[file])) {
            CloseFile(&filePtrs[file], LogInfo);
            if (LogInfo->stopRun) {
                return;
            }
        }
    }
}
#endif


/**
@brief Count missing weather-generator coefficients.

@param[in] SW_MarkovIn Weather-generator coefficients.
@return Number of missing daily and weekly coefficients.
*/
static IntU count_missing_coeffs(const SW_MARKOV_INPUTS *SW_MarkovIn) {
    const size_t nDailyArrs = 4;
    const size_t nWeeklyArrs = 9;
    const double *dailyArrs[] = {
        SW_MarkovIn->wetprob,
        SW_MarkovIn->dryprob,
        SW_MarkovIn->avg_ppt,
        SW_MarkovIn->std_ppt
    };
    const double *weeklyArrs[] = {
        SW_MarkovIn->cfxw,
        SW_MarkovIn->cfxd,
        SW_MarkovIn->cfnw,
        SW_MarkovIn->cfnd,
        SW_MarkovIn->tMaxVar,
        SW_MarkovIn->tMaxMinCovar,
        SW_MarkovIn->tMinVar,
        SW_MarkovIn->wTempMax,
        SW_MarkovIn->wTempMin
    };

    IntU nMissingVals = 0;

    for (size_t arr = 0; arr < nDailyArrs; arr++) {
        for (size_t val = 0; val < MAX_DAYS; val++) {
            nMissingVals += missing(dailyArrs[arr][val]) ? 1 : 0;
        }
    }

    for (size_t arr = 0; arr < nWeeklyArrs; arr++) {
        for (size_t val = 0; val < MAX_WEEKS; val++) {
            nMissingVals += missing(weeklyArrs[arr][val]) ? 1 : 0;
        }
    }

    return nMissingVals;
}

/**
@brief Mark sites with missing weather-generator coefficients as failed.

@param[in] SW_Runs Site-specific model inputs.
@param[in] nSites Number of active sites.
@param[in,out] siteLogs Site-specific logging states.
*/
void SW_MKV_check_wgen_coeffs(
    const SW_RUN *SW_Runs, size_t nSites, LOG_INFO *siteLogs
) {
    IntU nMissingVals;

    for (size_t site = 0; site < nSites; site++) {
        if (siteLogs[site].stopRun) {
            continue;
        }

        nMissingVals = count_missing_coeffs(&SW_Runs[site].MarkovIn);
        if (nMissingVals > 0) {
            LogError(
                &siteLogs[site],
                LOGERROR,
                "Weather generator coefficients contain %u missing values.",
                nMissingVals
            );
        }
    }
}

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
    double **markovArrays[] = {
        &SW_MarkovIn->wetprob,
        &SW_MarkovIn->dryprob,
        &SW_MarkovIn->avg_ppt,
        &SW_MarkovIn->std_ppt,
        &SW_MarkovIn->cfxw,
        &SW_MarkovIn->cfxd,
        &SW_MarkovIn->cfnw,
        &SW_MarkovIn->cfnd
    };
    size_t nArrays = sizeof(markovArrays) / sizeof(markovArrays[0]);

    for (size_t arr = 0; arr < nArrays; arr++) {
        *markovArrays[arr] = (double *) Mem_Calloc(
            MAX_DAYS, sizeof(double), "allocateMKV", LogInfo
        );
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }
    }
}

/**
@brief Free dynamically allocated memory in SW_MARKOV

@param[in,out] SW_MarkovIn Struct of type SW_MARKOV_INPUTS which holds values
    related to temperature and weather generator
*/
void deallocateMKV(SW_MARKOV_INPUTS *SW_MarkovIn) {
    double **markovArrays[] = {
        &SW_MarkovIn->wetprob,
        &SW_MarkovIn->dryprob,
        &SW_MarkovIn->avg_ppt,
        &SW_MarkovIn->std_ppt,
        &SW_MarkovIn->cfxw,
        &SW_MarkovIn->cfxd,
        &SW_MarkovIn->cfnw,
        &SW_MarkovIn->cfnd
    };
    size_t nArrays = sizeof(markovArrays) / sizeof(markovArrays[0]);

    for (size_t arr = 0; arr < nArrays; arr++) {
        if (!isnull(*markovArrays[arr])) {
            free(*markovArrays[arr]);
            *markovArrays[arr] = NULL;
        }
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
    double ppt_avg;
    double ppt_std;
    double gammaShape;
    double gammaScale;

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
    prob = (GT(*rain, SW2_WET_LIMIT_CM)) ? SW_MarkovIn->wetprob[doy0] :
                                           SW_MarkovIn->dryprob[doy0];
    p = RandUni(&SW_MarkovIn->markov_rng);

    *rain = 0.;
    if (LE(p, prob)) {
        ppt_avg = SW_MarkovIn->avg_ppt[doy0];
        ppt_std = SW_MarkovIn->std_ppt[doy0];

        gammaShape = (ppt_avg / ppt_std) * (ppt_avg / ppt_std);
        gammaScale = ppt_std * ppt_std / ppt_avg;
        *rain = RandGamma(gammaShape, gammaScale, &SW_MarkovIn->markov_rng);
    }

    if (GT(*rain, SW2_WET_LIMIT_CM)) {
        SW_MarkovIn->ppt_events++;
    }

    /* Calculate temperature */
    week = doy2week(doy0 + 1);

    mvnorm(
        tmax,
        tmin,
        // mean weekly maximum daily temp
        SW_MarkovIn->wTempMax[week],
        // mean weekly minimum daily temp
        SW_MarkovIn->wTempMin[week],
        // mean weekly variance of maximum daily temp
        SW_MarkovIn->tMaxVar[week],
        // mean weekly variance of minimum daily temp
        SW_MarkovIn->tMinVar[week],
        // mean weekly covariance of min/max daily temp
        SW_MarkovIn->tMaxMinCovar[week],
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
        SW_MarkovIn->wTempMax[week] = t1;
        // mean weekly minimum daily temp
        SW_MarkovIn->wTempMin[week] = t2;
        // mean weekly variance of maximum daily temp
        SW_MarkovIn->tMaxVar[week] = t3;
        // mean weekly covariance of min/max daily temp
        SW_MarkovIn->tMaxMinCovar[week] = t4;
        // mean weekly variance of minimum daily temp
        SW_MarkovIn->tMinVar[week] = t6;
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
    Bool estWeathGenCoeff,
    Bool readNCMKVInputs,
    char *txtInFiles[],
    LOG_INFO *LogInfo
) {

    Bool read_prob = swFALSE;
    Bool read_cov = swFALSE;

    Bool probFileExists = FileExists(txtInFiles[eMarkovProb]);
    Bool covarFileExists = FileExists(txtInFiles[eMarkovCov]);

    SW_MKV_construct(Weather_rng_seed, SW_MarkovIn);
    allocateMKV(SW_MarkovIn, LogInfo);
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }

    if (probFileExists && !readNCMKVInputs) {
        read_prob = SW_MKV_read_prob(txtInFiles, SW_MarkovIn, LogInfo);
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }
    }

    if (!readNCMKVInputs &&
        ((probFileExists && !read_prob) ||
         (!probFileExists && !estWeathGenCoeff)) &&
        Weather_genWeathMethod == wgMKV) {

        LogError(
            LogInfo,
            LOGERROR,
            "A problem occurred when attempting to read %s.",
            txtInFiles[eMarkovProb]
        );

        return;
    }

    if (covarFileExists && !readNCMKVInputs) {
        read_cov = SW_MKV_read_cov(txtInFiles, SW_MarkovIn, LogInfo);
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }
    }

    if (!readNCMKVInputs &&
        ((covarFileExists && !read_cov) ||
         (!covarFileExists && !estWeathGenCoeff)) &&
        Weather_genWeathMethod == wgMKV) {

        LogError(
            LogInfo,
            LOGERROR,
            "A problem occurred when attempting to read %s.",
            txtInFiles[eMarkovCov]
        );
    }
}

/**
@brief Read stored coefficients on disk or estimate weather-generator
coefficients from observed weather.

Wrapper function for `SW_MKV_est_weath_gen_coeff()` to create files for
storing the estimated weather generator coeffients

@param[in,out] SW_Domain Domain and simulation state used to access weather
    inputs; netCDF weather-input state may be updated during reading.
@param[in] sw_template Template SW_RUN for the function to use as a
reference for local versions of SW_RUN.
@param[in,out] SW_Runs Per-site weather histories read by the estimator and
    Markov coefficients populated with the estimates.
@param[in] tempVals Temporary buffer passed to the netCDF weather reader;
    unused in text-input mode.
@param[in] nActiveSites Number of active sites to process.
@param[in] wetLimitCM Precipitation threshold (cm) for classifying a day as wet.
    (default to 0.0, see SW2_WET_LIMIT_CM in SOILWAT2, rSOILWAT2 will have
     it's own user-provided value)
@param[in] typeCFTemp Temperature correction selection: `none`, `all`, `wet`,
    or `dry`. (default to "all" in SOILWAT2, rSOILWAT2 will have it's own
    user-provided value)
@param[in] imputeType Imputation method; `"mean"` enables neighboring-mean
    imputation, while other values disable imputation.
@param[in] imputeSpan Number of neighboring values on each side used for mean
    imputation. No values are imputed when the span is zero or at least the
    series length.
@param[in] propMissing Whether missing weather observations propagate to the
    estimated coefficients; if false, missing observations are excluded.
    (swFALSE for SOILWAT2, rSOILWAT2 will have it's own user-provided value)
@param[in,out] siteLogs Per-site log states used to skip sites with errors and
    record site-specific read errors.
@param[in,out] mainLogInfo Main log state used to record allocation and input
    errors.
*/
void SW_MKV_handle_wgen_coeffs(
    SW_DOMAIN *SW_Domain,
    SW_RUN *sw_template,
    SW_RUN *SW_Runs,
    // NOLINTNEXTLINE(readability-non-const-parameter)
    double *tempVals,
    size_t nActiveSites,
    double wetLimitCM,
    char *typeCFTemp,
    char *imputeType,
    IntU imputeSpan,
    Bool propMissing,
    LOG_INFO *siteLogs,
    LOG_INFO *mainLogInfo
) {
#if !defined(SWNETCDF)
    char *probFile = SW_Domain->SW_PathInputs.txtInFiles[eMarkovProb];
    char *covFile = SW_Domain->SW_PathInputs.txtInFiles[eMarkovCov];

    char *fileNames[] = {probFile, covFile};
#endif

    SW_MKV_est_weath_gen_coeff(
        SW_Domain,
        sw_template,
        SW_Runs,
        tempVals,
        nActiveSites,
        wetLimitCM,
        typeCFTemp,
        imputeType,
        imputeSpan,
        propMissing,
        siteLogs,
        mainLogInfo
    );
    checkReturn(mainLogInfo->stopRun);

    SW_MKV_check_wgen_coeffs(SW_Runs, nActiveSites, siteLogs);

#if defined(SWNETCDF)
    SW_F_check_site_logs(swFALSE, SW_Domain, siteLogs, mainLogInfo);
    checkReturn(mainLogInfo->stopRun);

    if (SW_Domain->rank == ROOT_PROC) {
        SW_NCIN_create_mkv_wgen_coeff_files(SW_Domain, mainLogInfo);
    }
    checkReturn(mainLogInfo->stopRun);

    SW_NCIN_store_est_wgen_coeffs(SW_Domain, SW_Runs, siteLogs, mainLogInfo);
#else
    if (nActiveSites > 0 && !siteLogs[0].stopRun) {
        create_mkv_text_files(&SW_Runs[0].MarkovIn, fileNames, mainLogInfo);
    }
#endif
}

/**
@brief Check the user-provided setup to make sure it is valid, error
if not

@param[in] SW_Domain SW_Domain Domain and simulation state used to access
weather inputs; netCDF weather-input state may be updated during reading.
@param[out] mainLogInfo Main log state used to record allocation and input
    errors.
*/
void SW_MKV_check_wgen_setup(SW_DOMAIN *SW_Domain, LOG_INFO *mainLogInfo) {
    Bool estWeathGenCoeff = SW_Domain->SW_ConstInfo.WeatherIn.estWeathGenCoeff;

    if (SW_Domain->SW_ConstInfo.WeatherIn.generateWeatherMethod != wgMKV) {
        return;
    }

#if defined(SWNETCDF)
    Bool readMkvInputs = SW_Domain->netCDFInput.readInVars[eSW_InMarkov][0];
    Bool anyFileExists = swFALSE;
    Bool allFilesExist = swTRUE;
    char *mkvFile;
    Bool fileExists;
#else
    char *probFile = SW_Domain->SW_PathInputs.txtInFiles[eMarkovProb];
    char *covFile = SW_Domain->SW_PathInputs.txtInFiles[eMarkovCov];
    char *mode = (char *) "text";

    Bool anyFileExists = (Bool) (FileExists(probFile) || FileExists(covFile));
    Bool allFilesExist = (Bool) (FileExists(probFile) && FileExists(covFile));
#endif

#if defined(SWNETCDF)
    if (!readMkvInputs) {
        if (estWeathGenCoeff) {
            LogError(
                mainLogInfo,
                LOGERROR,
                "Cannot estimate/write weather generator coefficients because "
                "all `inMarkov` inputs are disabled."
            );
        }

        return;
    }

    for (int var = 1; var < numVarsInKey[eSW_InMarkov]; var++) {
        mkvFile = SW_Domain->SW_PathInputs.ncInFiles[eSW_InMarkov][var];
        fileExists = FileExists(mkvFile);
        anyFileExists = (Bool) (anyFileExists || fileExists);
        allFilesExist = (Bool) (allFilesExist && fileExists);
    }

    if (SW_Domain->startSimDay > 1) {
        if (!allFilesExist) {
            LogError(
                mainLogInfo,
                LOGERROR,
                "Cannot restart since not all netCDF weather generator "
                "coefficient files exist."
            );
            return;
        }

        SW_NCIN_check_mkv_time_coverage(SW_Domain, mainLogInfo);
        checkReturn(mainLogInfo->stopRun);

        LogError(
            mainLogInfo,
            LOGWARN,
            "Restarting with existing weather generator coefficient files. "
            "Estimation will be disabled."
        );
        SW_Domain->SW_ConstInfo.WeatherIn.estWeathGenCoeff = swFALSE;
        return;
    }

    if (estWeathGenCoeff && anyFileExists) {
        LogError(
            mainLogInfo,
            LOGERROR,
            "At least one netCDF coefficient file exists. We cannot do "
            "weather generator coefficient estimation."
        );
    } else if (!estWeathGenCoeff && !allFilesExist) {
        LogError(
            mainLogInfo,
            LOGERROR,
            "Weather generator coefficient estimation is turned off "
            "but not all netCDF input files were provided."
        );
    } else if (!estWeathGenCoeff) {
        SW_NCIN_check_mkv_time_coverage(SW_Domain, mainLogInfo);
    }
#else
    if (estWeathGenCoeff && anyFileExists) {
        if (allFilesExist) {
            LogError(
                mainLogInfo,
                LOGWARN,
                "All weather generator coefficient files exist and "
                "estimation is enabled. The requested estimation will not "
                "occur."
            );
            SW_Domain->SW_ConstInfo.WeatherIn.estWeathGenCoeff = swFALSE;
        } else {
            LogError(
                mainLogInfo,
                LOGERROR,
                "Weather generator coefficient estimation is enabled, but "
                "not all files are provided."
            );
        }
    } else if (!estWeathGenCoeff && !allFilesExist) {
        LogError(
            mainLogInfo,
            LOGERROR,
            "Weather generator coefficient estimation is turned off "
            "but not all %s input files were provided.",
            mode
        );
    }
#endif
}

/**
@brief Estimate weather-generator coefficients from observed weather.

Processes precipitation and daily maximum/minimum temperatures for each
simulation year to estimate wet/dry transition probabilities, precipitation
statistics, weekly temperature means and covariance, and wet/dry temperature
correction offsets. Writes estimates to each active site's `MarkovIn`
structure, then checks the estimates for missing values. When `imputeType` is
`"mean"`, missing values are imputed from neighboring values in the circular
daily or weekly series when all required neighbors are present. Other
`imputeType` values disable imputation and cause an error if estimates are
missing. In netCDF mode, weather is read one year at a time and the domain's
weather-input state may be updated.

@param[in,out] SW_Domain Domain and simulation state used to access weather
    inputs; netCDF weather-input state may be updated during reading.
@param[in] sw_template Template SW_RUN for the function to use as a
reference for local versions of SW_RUN.
@param[in,out] SW_Runs Per-site weather histories read by the estimator and
    Markov coefficients populated with the estimates.
@param[in] tempVals Temporary buffer passed to the netCDF weather reader;
    unused in text-input mode.
@param[in] nActiveSites Number of active sites to process.
@param[in] wetLimitCM Precipitation threshold (cm) for classifying a day as wet.
    (default to 0.0, see SW2_WET_LIMIT_CM in SOILWAT2, rSOILWAT2 will have
     it's own user-provided value)
@param[in] typeCFTemp Temperature correction selection: `none`, `all`, `wet`,
    or `dry`. (default to "all" in SOILWAT2, rSOILWAT2 will have it's own
    user-provided value)
@param[in] imputeType Imputation method; `"mean"` enables neighboring-mean
    imputation, while other values disable imputation.
@param[in] imputeSpan Number of neighboring values on each side used for mean
    imputation. No values are imputed when the span is zero or at least the
    series length.
@param[in] propMissing Whether missing weather observations propagate to the
    estimated coefficients; if false, missing observations are excluded.
    (swFALSE for SOILWAT2, rSOILWAT2 will have it's own user-provided value)
@param[in,out] siteLogs Per-site log states used to skip sites with errors and
    record site-specific read errors.
@param[in,out] mainLogInfo Main log state used to record allocation and input
    errors.
*/
void SW_MKV_est_weath_gen_coeff(
    SW_DOMAIN *SW_Domain,
    SW_RUN *sw_template,
    SW_RUN *SW_Runs,
    // NOLINTNEXTLINE(readability-non-const-parameter)
    double *tempVals,
    size_t nActiveSites,
    double wetLimitCM,
    char *typeCFTemp,
    char *imputeType,
    IntU imputeSpan,
    Bool propMissing,
    LOG_INFO *siteLogs,
    LOG_INFO *mainLogInfo
) {
    const Bool removeMissing = (Bool) !propMissing;
    const Bool alloc = swTRUE;
    const Bool dealloc = swFALSE;

    const TimeInt nEstYears = SW_Domain->SW_ConstInfo.WeatherIn.estYrEnd -
                              SW_Domain->SW_ConstInfo.WeatherIn.estYrStart + 1;

    const TimeInt n_years = nEstYears;
    const TimeInt estStartYr = SW_Domain->SW_ConstInfo.WeatherIn.estYrStart;
    const Bool readEstWeather =
        (Bool) (SW_Domain->SW_ConstInfo.WeatherIn.use_weathergenerator_only ||
                SW_Domain->SW_ConstInfo.WeatherIn.estYrStart !=
                    SW_Domain->startyr ||
                SW_Domain->SW_ConstInfo.WeatherIn.estYrEnd != SW_Domain->endyr);

#if defined(SWNETCDF)
    Bool readText = (Bool) !SW_Domain->netCDFInput.readInVars[eSW_InWeather][0];
#else
    Bool readText = swTRUE;
#endif

    size_t site;

    TimeInt nDaysInYear;
    TimeInt doy;
    TimeInt yearIndex = 0;

    SW_WEATHER_HIST *yearWeath;
    SW_WEATHER_HIST *tempAllHist = NULL;

#if defined(SWNETCDF)
    const Bool callForEstWeathCoeff = swTRUE;
    const IntU prevWeathFileIndex =
        SW_Domain->SW_PathInputs.weathStartFileIndex;
    const Bool readTempPPTOnly = swTRUE;
    const Bool readConstInfo = swFALSE;

    TimeInt year;

    SW_SOIL_RUN_INPUTS *nullSoils = NULL;
#endif

    SW_WGEN_COEFF_INFO *coeffInfo = NULL;

    handle_SW_WGEN_COEFF_INFO(alloc, nActiveSites, &coeffInfo, mainLogInfo);
    checkReturn(mainLogInfo->stopRun);

#if defined(SWNETCDF)
    if (readEstWeather) {
        SW_Domain->SW_PathInputs.weathStartFileIndex = 0;
    }
#endif

    if (readEstWeather && readText) {
        SW_WTH_allocateAllWeather(&tempAllHist, nEstYears, mainLogInfo);
        if (mainLogInfo->stopRun) {
            goto freeMem;
        }

        readAllWeather(
            tempAllHist,
            SW_Domain->SW_ConstInfo.WeatherIn.estYrStart,
            nEstYears,
            SW_Domain->SW_ConstInfo.WeatherIn.use_weathergenerator_only,
            SW_Domain->SW_ConstInfo.WeatherIn.estWeathGenCoeff,
            SW_Domain->SW_ConstInfo.WeatherIn.name_prefix,
            SW_Domain->SW_ConstInfo.WeatherIn.use_cloudCoverMonthly,
            SW_Domain->SW_ConstInfo.WeatherIn.use_humidityMonthly,
            SW_Domain->SW_ConstInfo.WeatherIn.use_windSpeedMonthly,
            SW_Domain->SW_ConstInfo.WeatherIn.n_input_forcings,
            SW_Domain->SW_ConstInfo.WeatherIn.dailyInputIndices,
            SW_Domain->SW_ConstInfo.WeatherIn.dailyInputFlags,
            SW_Domain->SW_ConstInfo.WeatherIn.fixWeatherData,
            SW_Domain->SW_ConstInfo.WeatherIn.isRelHumidInputOverIce,

            // SW_Runs info is the same as the template SW_RUN in text-mode
            SW_Runs[0].RunIn.SkyRunIn.cloudcov,
            SW_Runs[0].RunIn.SkyRunIn.windspeed,
            SW_Runs[0].RunIn.SkyRunIn.r_humidity,
            SW_Runs[0].RunIn.ModelRunIn.elevation,
            SW_Runs[0].ModelSim->cum_monthdays,
            SW_Runs[0].ModelSim->days_in_month,
            mainLogInfo
        );
        if (mainLogInfo->stopRun) {
            goto freeMem;
        }
    }

    for (TimeInt nthYear = 0; nthYear < n_years; nthYear++) {
#if defined(SWNETCDF)
        if (!readText) {
            year = readEstWeather ?
                       SW_Domain->SW_ConstInfo.WeatherIn.estYrStart :
                       SW_Domain->SW_ConstInfo.ModelIn.startyr;
            year += nthYear;

            SW_NCIN_read_inputs(
                SW_Runs,
                SW_Domain,
                readConstInfo,
                callForEstWeathCoeff,
                year,
                nthYear,
                tempVals,
                readTempPPTOnly,
                nActiveSites,
                nullSoils,
                siteLogs,
                mainLogInfo
            );
            checkJumpToLabel(mainLogInfo->stopRun, freeMem);
        } else if (!readEstWeather) {
            for (site = 0; site < nActiveSites; site++) {
                memcpy(
                    &SW_Runs[site].RunIn.weathRunAllHist[yearIndex],
                    &sw_template->RunIn.weathRunAllHist[nthYear],
                    sizeof(SW_WEATHER_HIST)
                );
            }
        }
#else
        yearIndex = nthYear;

        (void) sw_template;
        (void) tempVals;
#endif

        for (site = 0; site < nActiveSites; site++) {
            if (siteLogs[site].stopRun) {
                continue; // Skip this site due to error
            }

            yearWeath = &SW_Runs[site].RunIn.weathRunAllHist[yearIndex];

#if defined(SWNETCDF)
            if (readText && readEstWeather) {
#else
            if (readEstWeather) {
#endif
                yearWeath = &tempAllHist[nthYear];
            }

            TimeInt week = 0;

            nDaysInYear = Time_get_lastdoy_y(nthYear + estStartYr);
            for (doy = 0; doy < nDaysInYear; doy++) {

                // NOLINTBEGIN(clang-analyzer-core.NullDereference)
                get_markov_prob_info(
                    yearWeath->ppt[doy],
                    wetLimitCM,
                    doy,
                    (Bool) (nthYear == 0 && doy == 0),
                    &coeffInfo[site]
                );
                // NOLINTEND(clang-analyzer-core.NullDereference)

                get_markov_covar_info(
                    doy,
                    nDaysInYear,
                    yearWeath->temp_max[doy],
                    yearWeath->temp_min[doy],
                    wetLimitCM,
                    yearWeath->ppt[doy],
                    &week,
                    &coeffInfo[site]
                );
            }
        }
    }

    for (site = 0; site < nActiveSites; site++) {
        calc_markov_prob_info(
            removeMissing,
            &coeffInfo[site],
            SW_Runs[site].MarkovIn.wetprob,
            SW_Runs[site].MarkovIn.dryprob,
            SW_Runs[site].MarkovIn.avg_ppt,
            SW_Runs[site].MarkovIn.std_ppt
        );

        calc_markov_covar_info(
            typeCFTemp,
            removeMissing,
            &coeffInfo[site],
            SW_Runs[site].MarkovIn.cfxw,
            SW_Runs[site].MarkovIn.cfxd,
            SW_Runs[site].MarkovIn.cfnw,
            SW_Runs[site].MarkovIn.cfnd,
            SW_Runs[site].MarkovIn.wTempMax,
            SW_Runs[site].MarkovIn.wTempMin,
            SW_Runs[site].MarkovIn.tMaxVar,
            SW_Runs[site].MarkovIn.tMaxMinCovar,
            SW_Runs[site].MarkovIn.tMinVar
        );

        check_valid_markov_prob_info(&SW_Runs[site].MarkovIn, &siteLogs[site]);

        check_valid_markov_impute(
            imputeType, imputeSpan, &SW_Runs[site].MarkovIn, &siteLogs[site]
        );
    }

#if defined(SWNETCDF)
    SW_Domain->SW_PathInputs.weathStartFileIndex = prevWeathFileIndex;
    SW_NCIN_close_in_files(SW_Domain->SW_PathInputs.openInWeathFileID);
#endif

freeMem:
    handle_SW_WGEN_COEFF_INFO(dealloc, nActiveSites, &coeffInfo, mainLogInfo);

    if (!isnull(tempAllHist)) {
        deallocateAllWeather(&tempAllHist);
    }
}
