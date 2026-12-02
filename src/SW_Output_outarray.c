/********************************************************/
/********************************************************/
/**
@file
@brief Output functionality for in-memory processing of outputs

See the \ref out_algo "output algorithm documentation" for details.

History:
2018 June 15 (drs) moved functions from `SW_Output.c` and `rSW_Output.c`
*/
/********************************************************/
/********************************************************/


/* =================================================== */
/*                INCLUDES / DEFINES                   */
/* --------------------------------------------------- */

#include "include/SW_Output_outarray.h" // for SW_OUT_calc_iOUToffset, SW_O...
#include "include/generic.h"            // for IntUS, IntU, Bool
#include "include/SW_datastructs.h"     // for LOG_INFO, SW_MODEL
#include "include/SW_Defines.h"         // for eSW_Day, SW_OUTNMAXVARS, SW_...
#include "include/SW_Output.h"          // for ForEachOutKey

#if !defined(SWNETCDF)
#include "include/SW_Model.h" // for SW_MDL_season_of_month
#include "include/Times.h" // for Time_years_to_days, doy2week, doy2month, ...
#else
#include <netcdf.h>
#endif

#if defined(SW_OUTARRAY)
#include "include/myMemory.h" // for Mem_Calloc
#include <stdlib.h>           // for free
#endif


/* =================================================== */
/*                  Global Variables                   */
/* --------------------------------------------------- */

/**
@brief A 2-dim array of pointers to output arrays of standard deviations.

@note This should be initialized to NULL because they are defined globally
and thus have `static storage duration`.

The variable p_OUTsd is used by STEPWAT2 for standard-deviation during
aggregation. See also `SW_OUT_RUN.p_OUT`
*/
#define p_OUTsd
#undef p_OUTsd

#if defined(SWNETCDF)
// time header not used for netCDFs -> set to 0s
const IntUS ncol_TimeOUT[SW_OUTNPERIODS] = {0};
#else
/** number of time header columns for each output period, i.e.,
Year and Week/Month/Day */
const IntUS ncol_TimeOUT[SW_OUTNPERIODS] = {2, 2, 2, 2, 1};
#endif


/* =================================================== */
/*             Local Function Definitions              */
/* --------------------------------------------------- */

#if !defined(SWNETCDF)
/**
@brief Number of output weeks in a calendar year

Weeks restart on January 1; a partial week at the end of a year is a week
of its own.

@param[in] year Calendar year

@return Number of output weeks in `year`
*/
static TimeInt weeks_in_year(TimeInt year) {
    return doy2week(Time_get_lastdoy_y(year)) + 1;
}
#endif


/* =================================================== */
/*             Global Function Definitions             */
/* --------------------------------------------------- */

/**
@brief Determine number of rows (years/seasons/months/weeks/days) of
array-based output

Rows are aligned to the calendar (see SW_OUT_calendar_row()): there is one
row for every day, week, month, season, and year of the simulated calendar
years, including periods that are not output (incomplete periods before
the first output day or after the last simulated day; their values remain
as initialized, see SW_OUT_init_outarray()). The December-February season
of the last year is omitted (it ends after the last year).

@param[in] SW_ModelIn Struct of type SW_MODEL_INPUTS holding basic input
    time information about the simulation
@param[in] use_OutPeriod Describes which time period is currently active
@param[out] nrow_OUT Number of output rows for each output period
*/
void SW_OUT_set_nrow(
    SW_MODEL_INPUTS *SW_ModelIn,
    const Bool use_OutPeriod[],
    size_t nrow_OUT[][SW_OUTNPERIODS]
) {
#ifdef SWDEBUG
    int debug = 0;
#endif

    int outKey;

#if defined(SWNETCDF)
    OutPeriod outPd;

    ForEachOutKey(outKey) {
        // clang-format does not correctly format nested loop macros.
        // Avoid by replacing ForEachOutPeriod(outPd) with a regular loop
        for (outPd = 0; outPd < SW_OUTNPERIODS; outPd++) {
            nrow_OUT[outKey][outPd] = (size_t) use_OutPeriod[outPd];
        }
    }

    (void) SW_ModelIn;

#else
    TimeInt lastYr;
    TimeInt year;
    size_t n_yrs;
    size_t nWeeks = 0;

#if defined(STEPWAT)
    // STEPWAT2 simulates years `startyr` to `startyr + runModelYears - 1`
    n_yrs = SW_ModelIn->runModelYears;
#else
    n_yrs = SW_ModelIn->endyr - SW_ModelIn->startyr + 1;
#endif
    lastYr = SW_ModelIn->startyr + (TimeInt) n_yrs - 1;

    for (year = SW_ModelIn->startyr; year <= lastYr; year++) {
        nWeeks += weeks_in_year(year);
    }

    ForEachOutKey(outKey) {
        nrow_OUT[outKey][eSW_Year] = n_yrs * use_OutPeriod[eSW_Year];
        nrow_OUT[outKey][eSW_Month] =
            n_yrs * MAX_MONTHS * use_OutPeriod[eSW_Month];

        // December-February of the last year is omitted (ends after it)
        nrow_OUT[outKey][eSW_Season] =
            (use_OutPeriod[eSW_Season]) ? n_yrs * MAX_SEASONS - 1 : 0;
        nrow_OUT[outKey][eSW_Week] = nWeeks * use_OutPeriod[eSW_Week];
        nrow_OUT[outKey][eSW_Day] = 0;

        if (use_OutPeriod[eSW_Day]) {
#if defined(STEPWAT)
            // STEPWAT2 sets `endyr = startyr + n_yrs` (one extra year of rows)
            nrow_OUT[outKey][eSW_Day] = Time_years_to_days(
                SW_ModelIn->startyr,
                SW_ModelIn->endyr,
                1,
                Time_get_lastdoy_y(SW_ModelIn->endyr)
            );
#else
            nrow_OUT[outKey][eSW_Day] = Time_years_to_days(
                SW_ModelIn->startyr, lastYr, 1, Time_get_lastdoy_y(lastYr)
            );
#endif
        }
    }


#endif

#ifdef SWDEBUG
    if (debug) {
        sw_printf(
            "n(year) = %zu, n(month) = %zu, n(week) = %zu, n(day) = %zu\n",
            nrow_OUT[eSW_Temp][eSW_Year],
            nrow_OUT[eSW_Temp][eSW_Month],
            nrow_OUT[eSW_Temp][eSW_Week],
            nrow_OUT[eSW_Temp][eSW_Day]
        );
    }
#endif
}

#if !defined(SWNETCDF)
/**
@brief Row of an output period in array-based output (calendar-aligned)

Rows are aligned to the calendar of the simulated years, i.e., row 0 is
January 1 (days), the first week, January (months), the March-May season
(seasons), or the first year of the simulation, whether or not that
period is output (see SW_OUT_set_nrow(), SW_OUT_init_outarray()).

@param[in] pd Output period
@param[in] startYr First calendar year of the simulation
@param[in] year Calendar year of the current day
@param[in] doy Current day of year (base1)

@return Row (base0) of the period of `pd` that contains the current day;
    the December-February season belongs to the year of its December
    (undefined for January-February of `startYr`, which is never a
    complete season)
*/
size_t SW_OUT_calendar_row(
    OutPeriod pd, TimeInt startYr, TimeInt year, TimeInt doy
) {
    TimeInt days_in_month[MAX_MONTHS];
    TimeInt cum_monthdays[MAX_MONTHS];
    TimeInt month;
    TimeInt y;
    const size_t yearIdx = (size_t) (year - startYr);
    size_t row = 0;

    switch (pd) {
    case eSW_Day:
        row = doy - 1;
        if (year > startYr) {
            row += Time_years_to_days(
                startYr, year - 1, 1, Time_get_lastdoy_y(year - 1)
            );
        }
        break;

    case eSW_Week:
        for (y = startYr; y < year; y++) {
            row += weeks_in_year(y);
        }
        row += doy2week(doy);
        break;

    case eSW_Month:
    case eSW_Season:
        Time_init_model(days_in_month);
        Time_new_year(year, days_in_month, cum_monthdays);
        month = doy2month(doy, cum_monthdays);

        if (pd == eSW_Month) {
            row = (MAX_MONTHS * yearIdx) + month;
        } else {
            row = (MAX_SEASONS * yearIdx) + SW_MDL_season_of_month(month);
            if (month <= Feb) {
                // season started in December of the previous year
                row = (row >= MAX_SEASONS) ? row - MAX_SEASONS : 0;
            }
        }
        break;

    default: // eSW_Year
        row = yearIdx;
        break;
    }

    return row;
}

/**
@brief Initialize an array of array-based output (one output key and period)

Fills the time columns (see \ref ncol_TimeOUT) of every row with the period
of the row (see SW_OUT_calendar_row()), i.e., also of rows of periods that
are not output, and every value column with `fillValue`. The year of a
December-February season is the year of its December.

@param[out] p Output array (column-major) with `nrow` rows and `ncol`
    columns (time columns followed by value columns)
@param[in] nrow Number of rows (see SW_OUT_set_nrow())
@param[in] ncol Number of columns (time and value columns)
@param[in] pd Output period
@param[in] startYr First calendar year of the simulation
@param[in] fillValue Value of value columns, e.g., `NA_REAL` (rSOILWAT2)
*/
void SW_OUT_init_outarray(
    double *p,
    size_t nrow,
    size_t ncol,
    OutPeriod pd,
    TimeInt startYr,
    double fillValue
) {
    size_t row = 0;
    size_t col;
    TimeInt year = startYr;
    TimeInt k;
    TimeInt nPerYear;

    // Time columns: year and (except for years) period within the year
    while (row < nrow) {
        switch (pd) {
        case eSW_Day:
            nPerYear = Time_get_lastdoy_y(year);
            break;
        case eSW_Week:
            nPerYear = weeks_in_year(year);
            break;
        case eSW_Month:
            nPerYear = MAX_MONTHS;
            break;
        case eSW_Season:
            nPerYear = MAX_SEASONS;
            break;
        default: // eSW_Year
            nPerYear = 1;
            break;
        }

        for (k = 0; k < nPerYear && row < nrow; k++) {
            p[row] = year;
            if (ncol_TimeOUT[pd] > 1) {
                p[row + nrow] = k + 1; // doy, week, month, season (base1)
            }
            row++;
        }
        year++;
    }

    // Value columns
    for (col = ncol_TimeOUT[pd]; col < ncol; col++) {
        for (row = 0; row < nrow; row++) {
            p[row + nrow * col] = fillValue;
        }
    }
}
#endif

/**
@brief For each out key, the p_OUT array is set to NULL.

@param[in,out] OutRun Struct of type SW_OUT_RUN that holds output
    information that may change throughout simulation runs
*/
void SW_OUT_deconstruct_outarray(SW_OUT_RUN *OutRun) {
    int i;
    int k;

    ForEachOutKey(k) {
        for (i = 0; i < SW_OUTNPERIODS; i++) {
#if defined(SW_OUTARRAY)
            if (!isnull(OutRun->p_OUT[k][i])) {
                free(OutRun->p_OUT[k][i]);
                OutRun->p_OUT[k][i] = NULL;
            }
#endif

#ifdef STEPWAT
            if (!isnull(OutRun->p_OUTsd[k][i])) {
                free(OutRun->p_OUTsd[k][i]);
                OutRun->p_OUTsd[k][i] = NULL;
            }
#endif
        }
    }

#if !defined(SW_OUTARRAY) && !defined(STEPWAT)
    (void) *OutRun;
#endif
}


#ifdef RSOILWAT
/**
@brief Corresponds to function `get_outstrleader()` of `SOILWAT2-standalone`

@param[in] SW_ModelSim Struct of type SW_MODEL_SIM holding basic
    intermediate time information about the simulation run
@param[in] pd Time period in simulation output (day/week/month/year)
@param[in] irow_OUT Current time step
@param[in] nrow_OUT Number of output rows for each output period
@param[out] p Allocated array to hold output periods for every output key
*/
void get_outvalleader(
    SW_MODEL_SIM *SW_ModelSim,
    OutPeriod pd,
    const size_t irow_OUT[],
    const size_t nrow_OUT[],
    double *p
) {

    p[irow_OUT[pd] + nrow_OUT[pd] * 0] = SW_ModelSim->year;

    switch (pd) {
    case eSW_Day:
        p[irow_OUT[eSW_Day] + nrow_OUT[eSW_Day] * 1] =
            SW_ModelSim->doy; // base1
        break;

    case eSW_Week:
        p[irow_OUT[eSW_Week] + nrow_OUT[eSW_Week] * 1] =
            SW_ModelSim->week + 1; // base0
        break;

    case eSW_Month:
        p[irow_OUT[eSW_Month] + nrow_OUT[eSW_Month] * 1] =
            SW_ModelSim->month + 1; // base0
        break;

    case eSW_Season:
        // We log season DJF at end of February, but the associated year
        // represents the calendar year at the start of DJF
        if (SW_ModelSim->season == eSW_Winter) {
            p[irow_OUT[pd] + nrow_OUT[pd] * 0] = SW_ModelSim->year - 1;
        }

        p[irow_OUT[eSW_Season] + nrow_OUT[eSW_Season] * 1] =
            SW_ModelSim->season + 1; // base0
        break;

    case eSW_Year:
    default:
        break;
    }
}
#endif


#if defined(STEPWAT)
/**
@brief Handle the cumulative running mean and standard deviation

@param[in,out] p Running mean
@param[in,out] psd Running standard deviation
@param[in] k The index (base0) for subsetting `p` and `psd`,
    e.g., as calculated by macro `iOUT` or `iOUT2`.
@param[in] n The current iteration/repetition number (base1).
@param[in] x The new value to add to the running mean and
    running standard deviation
*/
void do_running_agg(double *p, double *psd, size_t k, IntU n, double x) {
    double prev_val = p[k];

    p[k] = get_running_mean(n, prev_val, x);
    psd[k] =
        psd[k] + get_running_sqr(prev_val, p[k], x); // += didn't work with *psd
}
#endif


/** Allocate p_OUT and p_OUTsd

@param[in] OutDom Struct of type SW_OUT_DOM that holds output
    information that do not change throughout simulation runs
@param[in] nActiveSites Number of active sites in process' subdomain
@param[out] OutRun Struct of type SW_OUT_RUN that holds output
    information that may change throughout simulation runs
@param[out] LogInfo Holds information on warnings and errors

Note: Compare with function `setGlobalrSOILWAT2_OutputVariables` in
`rSW_Output.c`

@sideeffect: `OutRun->p_OUT` and `OutRun->p_OUTsd` pointing to
    allocated arrays for each output period and output key.
*/
void SW_OUT_construct_outarray(
    SW_OUT_DOM *OutDom,
    size_t nActiveSites,
    SW_OUT_RUN *OutRun,
    LOG_INFO *LogInfo
) {
    int i;
    int k;
    size_t size;
    size_t s = sizeof(double);
    OutPeriod timeStepOutPeriod;

#if defined(SWNETCDF)
    size_t val;
#endif

    ForEachOutKey(k) {
        for (i = 0; i < OutDom->used_OUTNPERIODS; i++) {
            timeStepOutPeriod = OutDom->timeSteps[k][i];

            if (OutDom->use[k] && timeStepOutPeriod != eSW_NoTime) {

#if defined(SW_OUTARRAY)
                size = OutRun->nP_OUT[k][timeStepOutPeriod];

#if defined(SWNETCDF)
                size *= OutDom->nrow_OUT[k][timeStepOutPeriod];

                /* Size must be + 1 to hold a space for disabled variables to
                   write junk values */
                size++;
#endif
                if (nActiveSites == 0 || size == 0) {
                    /* No allocation if a process has no active sites (only
                       useful for SWMPI) or if an output array is empty */
                    continue;
                }

                OutRun->p_OUT[k][timeStepOutPeriod] = (double *) Mem_Calloc(
                    size, s, "SW_OUT_construct_outarray()", LogInfo
                );
                if (LogInfo->stopRun) {
                    return; // Exit function prematurely due to error
                }

#if defined(SWNETCDF)
                for (val = 0; val < size; val++) {
                    OutRun->p_OUT[k][timeStepOutPeriod][val] = NC_FILL_DOUBLE;
                }
#endif
#endif

#if defined(STEPWAT)
                OutRun->p_OUTsd[k][timeStepOutPeriod] = (double *) Mem_Calloc(
                    size, s, "SW_OUT_construct_outarray()", LogInfo
                );
                if (LogInfo->stopRun) {
                    return; // Exit function prematurely due to error
                }
#endif
            }
        }
    }


#if !defined(SW_OUTARRAY) && !defined(STEPWAT)
    (void) *LogInfo;
    (void) nActiveSites;
    (void) s;
    (void) size;
    (void) OutRun;
#endif
}

/** Calculate offset positions of output variables for indexing p_OUT

@param[in] nrow_OUT Number of output time steps
    (double array of length SW_OUTNKEYS x SW_OUTNPERIODS).
@param[in] nvar_OUT Number of output variables
    (array of length SW_OUTNPERIODS).
@param[in] totNSites Total number of sites in the process' subdomain
@param[in] useKey A list of size SW_OUTNKEYS specifying if an output key
    should be output at all
@param[in] useOutPd A list of size SW_OUTNKEYS holding lists of
    flags for each output variable that specifies if an output period
    will be written
@param[in] nsl_OUT Number of output soil layer per variable
    (array of size SW_OUTNKEYS by SW_OUTNMAXVARS).
@param[in] npft_OUT Number of output vegtypes per variable
    (array of size SW_OUTNKEYS by SW_OUTNMAXVARS).
@param[in] reqOutVars Do/don't output a variable in the netCDF output
    files (dynamically allocated array over output variables)
@param[out] iOUToffset Offset positions of output variables for indexing
    p_OUT (array of size SW_OUTNKEYS by SW_OUTNPERIODS by SW_OUTNMAXVARS).
*/
void SW_OUT_calc_iOUToffset(
    size_t nrow_OUT[][SW_OUTNPERIODS],
    const IntUS nvar_OUT[],
    const size_t totNSites,
    const Bool useKey[],
    Bool **useOutPd[],
    IntUS nsl_OUT[][SW_OUTNMAXVARS],
    IntUS npft_OUT[][SW_OUTNMAXVARS],
    Bool *reqOutVars[],
    size_t iOUToffset[][SW_OUTNPERIODS][SW_OUTNMAXVARS]
) {
    int key;
    int ivar;
    int pd;

    int iprev = 0;
    size_t tmp;
    size_t prev_nsl;
    size_t prev_npft;

    ForEachOutPeriod(pd) {
        ForEachOutKey(key) {
            for (ivar = 0; ivar < SW_OUTNMAXVARS; ivar++) {
                iOUToffset[key][pd][ivar] = 0;
            }

            if (!useKey[key]) {
                continue;
            }

            iprev = -1;
            tmp = 0;
            for (ivar = 0; ivar < nvar_OUT[key]; ivar++) {
                if (!reqOutVars[key][ivar] || !useOutPd[key][ivar][pd]) {
                    continue;
                }

                if (iprev >= 0) {
                    iOUToffset[key][pd][ivar] =
                        iOUToffset[key][pd][iprev] + tmp + 1;
                }

                iprev = ivar;

                prev_nsl = (nsl_OUT[key][iprev] > 0) ? nsl_OUT[key][iprev] : 1;
                prev_npft =
                    (npft_OUT[key][iprev] > 0) ? npft_OUT[key][iprev] : 1;

                tmp = iOUTnc(
                    nrow_OUT[key][pd] - 1,
                    prev_nsl - 1,
                    totNSites - 1,
                    prev_npft - 1,
                    prev_nsl,
                    totNSites,
                    prev_npft
                );
            }

            for (ivar = 0; ivar < nvar_OUT[key]; ivar++) {
                if (!reqOutVars[key][ivar] || !useOutPd[key][ivar][pd]) {
                    iOUToffset[key][pd][ivar] =
                        (iprev > -1) ? iOUToffset[key][pd][iprev] + tmp + 1 : 0;
                }
            }
        }
    }
}
