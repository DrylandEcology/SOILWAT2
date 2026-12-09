/********************************************************/
/********************************************************/
/*	Source file: Model.c
 Type: module
 Application: SOILWAT - soilwater dynamics simulator
 Purpose: Read / write and otherwise manage the model's
 parameter file information.  The SOILWAT model
 parameter design makes good objects, and STEPPE
 is almost object-ready and has a similar Model
 component.  So this is where the model-level things
 are kept, such as time (so far that's all).

 History:

 (8/28/01) -- INITIAL CODING - cwb

 12/02 - IMPORTANT CHANGE - cwb
 refer to comments in Times.h regarding base0

 2/14/03 - cwb - created the common/Times.[ch] code
 and modified this code to reflect that.
 20090826 (drs) stricmp -> strcmp

 03/12/2010	(drs) "DAYLAST_NORTH [==366]  : DAYLAST_SOUTH;" --> "m->endend =
 (m->isnorth) ? Time_get_lastdoy_y(m->endyr)  : DAYLAST_SOUTH;"

 2011/01/27	(drs) when 'ending day of last year' in years.in was set to 366
 and 'last year' was not a leap year, SoilWat would still calculate 366 days for
 the last (non-leap) year improved code to calculate SW_Model.endend in
 SW_MDL_read() in case strcmp(enddyval, "end")!=0 with d = atoi(enddyval);
 m->endend = (d < 365) ? d : Time_get_lastdoy_y(m->endyr);

 06/27/2013	(drs)	closed open files if LogError() with LOGFATAL is called
 in SW_MDL_read()
 */
/********************************************************/
/********************************************************/

/* =================================================== */
/*                INCLUDES / DEFINES                   */
/* --------------------------------------------------- */
#include "include/SW_Model.h"       // for SW_MDL_construct, SW_MDL_deconst...
#include "include/filefuncs.h"      // for CloseFile, GetALine, LogError
#include "include/generic.h"        // for swFALSE, swTRUE, GT, LOGERROR
#include "include/SW_datastructs.h" // for SW_MODEL, LOG_INFO, SW_DOMAIN
#include "include/SW_Defines.h"     // for deg_to_rad, ForEachOutPeriod
#include "include/SW_Files.h"       // for eModel
#include "include/Times.h"          // for Time_get_lastdoy_y, doy2week, ...
#include <stdio.h>                  // for FILE
#include <string.h>                 // for memcpy


/* =================================================== */
/*                   Local Variable                    */
/* --------------------------------------------------- */

const TimeInt notime = 0xffff; /* init value for _prev* */

/* =================================================== */
/*             Global Function Definitions             */
/* --------------------------------------------------- */

/**
@brief MDL constructor for global variables.

@param[in,out] SW_ModelSim Struct of type SW_MODEL_SIM holding basic
intermediate time information about the simulation run
*/
void SW_MDL_construct(SW_MODEL_SIM *SW_ModelSim) {
    /* =================================================== */
    /* note that an initializer that is called during
     * execution (better called clean() or something)
     * will need to free all allocated memory first
     * before clearing structure.
     */
    OutPeriod pd;

    // values of time are correct only after Time_new_year()
    Time_init_model(SW_ModelSim->days_in_month);

    ForEachOutPeriod(pd) { SW_ModelSim->endperiod[pd] = swFALSE; }
    SW_ModelSim->endperiod[eSW_Day] = swTRUE; // every day is a new day

    SW_ModelSim->yearIdx = 0;         /* calculate at start of new year */
    SW_ModelSim->yearIdxSpinSim = -1; /* incremented at start of new year */
    SW_ModelSim->doOutput = swTRUE;
    SW_ModelSim->inSpinup = swFALSE;
    SW_ModelSim->season = eSW_Winter;

    SW_ModelSim->inputYearIdx = 0;

#if !defined(SOILWAT)
    SW_ModelSim->doy = 1;
#endif
}

/**
@brief Initialize the information for the model

@param[in] SW_ModelSim Struct of type SW_MODEL_SIM holding basic
intermediate time information about the simulation run
@param[in] startYr Start year of the simulation
*/
void SW_MDL_init_run(SW_MODEL_SIM *SW_ModelSim, TimeInt startYr) {
#if !defined(SWNETCDF)
    SW_ModelSim->year = startYr;
#else
    (void) SW_ModelSim;
    (void) startYr;
#endif
}

/**
@brief This is a blank function.
*/
void SW_MDL_deconstruct(void) {}

/**
@brief Validate latitude, elevation, slope and aspect, error if they do not
fall within range

Ranges are inclusive, i.e., latitude in [-90, 90] degrees,
elevation in [-500, 9000] m, slope in [0, 90] degrees, and
aspect in [-180, 180] degrees.

@param[in] latitude Latitude of the site [radians].
@param[in] elevation Elevation of the site [m a.s.l.].
@param[in] slope Slope of a site
    between 0 (horizontal) and pi / 2 (vertical) [radians].
@param[in] aspect Surface aspect of the site [radians].
    A value of \ref SW_MISSING indicates no data,
    i.e., treat it as if slope = 0;
    South facing slope: aspect = 0, East = -pi / 2, West = pi / 2, North = ±pi.
@param[out] LogInfo Holds information on warnings and errors
*/
void SW_MDL_validate_spatial_info(
    double latitude,
    double elevation,
    double slope,
    double aspect,
    LOG_INFO *LogInfo
) {
    // Limits [degrees]
    const double maxLat = 90.0;
    const double minLat = -90.0;

    // Limits [m a.s.l.]
    const double maxElev = 9000.0;
    const double minElev = -500.0;

    const double maxSlope = 90.0;
    const double minSlope = 0.0;

    const double maxAspect = 180.0;
    const double minAspect = -180.0;

    if (!isfinite(latitude) || LT(latitude, minLat * deg_to_rad) ||
        GT(latitude, maxLat * deg_to_rad)) {
        LogError(
            LogInfo,
            LOGERROR,
            "Input for latitude is outside [%.1f, %.1f] degree range "
            "(%f).",
            minLat,
            maxLat,
            latitude * rad_to_deg
        );
    } else if (!isfinite(elevation) || LT(elevation, minElev) ||
               GT(elevation, maxElev)) {
        LogError(
            LogInfo,
            LOGERROR,
            "Input for elevation is outside [%.1f, %.1f] m range (%f).",
            minElev,
            maxElev,
            elevation
        );
    } else if (!isfinite(slope) || LT(slope, minSlope * deg_to_rad) ||
               GT(slope, maxSlope * deg_to_rad)) {
        LogError(
            LogInfo,
            LOGERROR,
            "Input for slope is outside [%.1f, %.1f] degree range "
            "(%f).",
            minSlope,
            maxSlope,
            slope * rad_to_deg
        );
    } else if (!missing(aspect) && (LT(aspect, minAspect * deg_to_rad) ||
                                    GT(aspect, maxAspect * deg_to_rad))) {
        /* aspect is allowed to be missing (or NAN), but if it is not missing,
         it must be within the valid range */

        LogError(
            LogInfo,
            LOGERROR,
            "Input for aspect is outside [%.1f, %.1f] degree range "
            "(%f).",
            minAspect,
            maxAspect,
            aspect * rad_to_deg
        );
    }
}

/**
@brief Reads in `modelrun.in` and displays error message if file is incorrect.

@param[in,out] ModelRunIn Struct of type SW_MODEL_RUN_INPUTS holding basic
    input time information about the simulation
@param[in] txtInFiles Array of program in/output files
@param[out] LogInfo Holds information on warnings and errors
*/
void SW_MDL_read(
    SW_MODEL_RUN_INPUTS *ModelRunIn, char *txtInFiles[], LOG_INFO *LogInfo
) {
    /* =================================================== */
    /*
     * 1/24/02 - added code for partial start and end years
     *
     * 28-Aug-03 (cwb) - N-S hemisphere flag logic changed.
     *    Can now specify first day of first year, last
     *    day of last year or hemisphere.  Code checks
     *    whether the first value is [NnSs] or number to
     *    make the decision.  If the value is numeric,
     *    the hemisphere is assumed to be N.  This method
     *    allows some degree of flexibility on the
     *    starting year
     */
    FILE *f;
    int lineno;
    char *MyFileName;
    char inbuf[MAX_FILENAMESIZE];
    double value;

    MyFileName = txtInFiles[eModel];
    f = OpenFile(MyFileName, "r", LogInfo);
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }

    /* ----- Start checking for model time parameters */
    /*   input should be in order of startdy, enddy, hemisphere,
     but if hemisphere occurs first, skip checking for the rest
     and assume they're not there.
     */
    lineno = 0;
    while (GetALine(f, inbuf, MAX_FILENAMESIZE, LogInfo)) {
        if (lineno <= 4) {
            value = sw_strtod(inbuf, MyFileName, LogInfo);
            if (LogInfo->stopRun) {
                goto closeFile;
            }
        }

        switch (lineno) {
        case 0: // Longitude
            // longitude is currently not used by the code, but may be used in
            // the future it is present in the `siteparam.in` input file to
            // completely document site location
            ModelRunIn->longitude = value * deg_to_rad;
            break;

        case 1: // Latitude
            ModelRunIn->latitude = value * deg_to_rad;
            // Calculate hemisphere based on latitude
            ModelRunIn->isnorth =
                (GT(ModelRunIn->latitude, 0.)) ? swTRUE : swFALSE;
            break;

        case 2: // Elevation
            ModelRunIn->elevation = value;
            break;

        case 3: // Slope
            ModelRunIn->slope = value * deg_to_rad;
            break;

        case 4: // Aspect
            ModelRunIn->aspect = missing(value) ? value : value * deg_to_rad;
            break;

        default: // More lines than expected
            LogError(
                LogInfo,
                LOGERROR,
                "More lines read than expected."
                "Please double check your `modelrun.in` file."
            );
            goto closeFile;

            break;
        }
        lineno++;
    }
    if (LogInfo->stopRun) {
        goto closeFile;
    }

    SW_MDL_validate_spatial_info(
        ModelRunIn->latitude,
        ModelRunIn->elevation,
        ModelRunIn->slope,
        ModelRunIn->aspect,
        LogInfo
    );

closeFile: { CloseFile(&f, LogInfo); }
}

/**
@brief Sets up time structures and calls modules that have yearly init routines.

@param[in,out] SW_ModelIn Struct of type SW_MODEL_INPUTS holding basic input
    time information about the simulation
@param[in,out] SW_ModelSim Struct of type SW_MODEL_SIM holding basic
intermediate time information about the simulation run
*/
void SW_MDL_new_year(SW_MODEL_INPUTS *SW_ModelIn, SW_MODEL_SIM *SW_ModelSim) {
    /* =================================================== */
    /* 1/24/02 - added code for partial start and end years
     */
    TimeInt year = SW_ModelSim->year;
    Bool inSpinup = SW_ModelSim->inSpinup;

    SW_ModelSim->yearIdx = year - SW_ModelIn->startyr;
    SW_ModelSim->yearIdxSpinSim++;

    Time_new_year(year, SW_ModelSim->days_in_month, SW_ModelSim->cum_monthdays);

    /* Use complete calendar years for spinup and simulations
       Exception: user requested partial first/last year during simulation
       Note: spinup requires complete years */
    if (inSpinup) {
        SW_ModelSim->firstdoy = 1;
        SW_ModelSim->lastdoy = Time_get_lastdoy_y(year);
    } else {
        Time_get_sim_doys(
            year,
            SW_ModelIn->startyr,
            SW_ModelIn->endyr,
            SW_ModelIn->firstSimDoy,
            SW_ModelIn->endend,
            &SW_ModelSim->firstdoy,
            &SW_ModelSim->lastdoy
        );
    }

#if defined(SOILWAT) && defined(SWNETCDF)
    /* Keep the day of a (re-)started simulation unless it is out of range */
    if (SW_ModelSim->doy < SW_ModelSim->firstdoy ||
        SW_ModelSim->doy > SW_ModelSim->lastdoy) {

        SW_ModelSim->doy = SW_ModelSim->firstdoy;
    }
#else
    SW_ModelSim->doy = SW_ModelSim->firstdoy;
#endif

    /* (Base0) week and month of the previous day; if the year starts today,
       use those of today (equivalent for SW_MDL_new_day(), which only tests
       whether today ends the week or month).
       Output of incomplete periods is prevented by SW_MDL_is_output_period().
       If the year starts today, set the season of today; otherwise
       (i.e., simulation restarts within the year), continue the season. */
    if (SW_ModelSim->doy > SW_ModelSim->firstdoy) {
        SW_ModelSim->week = doy2week(SW_ModelSim->doy - 1);
        SW_ModelSim->month =
            doy2month(SW_ModelSim->doy - 1, SW_ModelSim->cum_monthdays);
    } else {
        SW_ModelSim->week = doy2week(SW_ModelSim->doy);
        SW_ModelSim->month =
            doy2month(SW_ModelSim->doy, SW_ModelSim->cum_monthdays);
        SW_ModelSim->season = SW_MDL_season_of_month(SW_ModelSim->month);
    }
}

/**
@brief Season of a month

Seasons are March-May (spring), June-August (summer),
September-November (fall), and December-February (winter).

@param[in] month Month (base0)

@return Season, i.e., one of `eSW_Spring`, `eSW_Summer`, `eSW_Fall`,
    `eSW_Winter`
*/
TimeInt SW_MDL_season_of_month(TimeInt month) {
    TimeInt season = eSW_Winter;

    if (month >= Mar && month <= May) {
        season = eSW_Spring;
    } else if (month >= Jun && month <= Aug) {
        season = eSW_Summer;
    } else if (month >= Sep && month <= Nov) {
        season = eSW_Fall;
    }

    return season;
}

/**
@brief Does an output period start on or after the first output day?

Only complete periods are output: a period is complete at its start if it
starts on or after the first output day `(firstOutYr, firstOutDoy)`;
an incomplete last period does not end (see SW_MDL_new_day()).
The period is the one that contains today, i.e., the day (`eSW_Day`),
week, month, season (the December-February season starts on December 1 of
the previous year), or year (January 1).

@param[in] SW_ModelSim Struct of type SW_MODEL_SIM holding basic
    intermediate time information about the simulation run
@param[in] pd Output period
@param[in] firstOutYr Calendar year of the first output day
@param[in] firstOutDoy Day of year of the first output day (base1)

@return swTRUE if the period starts on or after the first output day
*/
Bool SW_MDL_is_output_period(
    const SW_MODEL_SIM *SW_ModelSim,
    OutPeriod pd,
    TimeInt firstOutYr,
    TimeInt firstOutDoy
) {
    const TimeInt *cum_monthdays = SW_ModelSim->cum_monthdays;
    const TimeInt doy = SW_ModelSim->doy;
    const TimeInt month = doy2month(doy, cum_monthdays);
    const TimeInt nMonthsPerSeason = 3;

    TimeInt startYr = SW_ModelSim->year;
    TimeInt startDoy = doy;
    TimeInt firstMonth;

    switch (pd) {
    case eSW_Week:
        startDoy = (doy2week(doy) * WKDAYS) + 1;
        break;

    case eSW_Month:
        startDoy = (month == Jan) ? 1 : cum_monthdays[month - 1] + 1;
        break;

    case eSW_Season:
        if (month <= Feb) {
            // December 1 of the previous year
            startYr--;
            startDoy = Time_get_lastdoy_y(startYr) - 30;
        } else {
            // first month of the season: Mar, Jun, Sep, or Dec
            firstMonth = month - ((month - Mar) % nMonthsPerSeason);
            startDoy = cum_monthdays[firstMonth - 1] + 1;
        }
        break;

    case eSW_Year:
        startDoy = 1;
        break;

    default: // eSW_Day
        break;
    }

    return (Bool) (startYr > firstOutYr ||
                   (startYr == firstOutYr && startDoy >= firstOutDoy));
}

/**
@brief Sets the output period elements of SW_Model based on current day.

@param[in,out] SW_ModelSim Struct of type SW_MODEL_SIM holding basic
intermediate time information about the simulation run
*/
void SW_MDL_new_day(SW_MODEL_SIM *SW_ModelSim) {

    TimeInt *cum_monthdays = SW_ModelSim->cum_monthdays;
    TimeInt doy = SW_ModelSim->doy;
    TimeInt week = SW_ModelSim->week;
    TimeInt month = SW_ModelSim->month;
    TimeInt prevSeason = SW_ModelSim->season;
    Bool *endperiod = SW_ModelSim->endperiod;
    TimeInt lastCalDoy = Time_get_lastdoy_y(SW_ModelSim->year);
    Bool endPrevSeason = endperiod[eSW_Season];
    Bool endMonSeason =
        (Bool) (month == Feb || month == May || month == Aug || month == Nov);

    /* Determine endperiods before incrementing (base0) week and month counters.
       Today ends a period if it is its last day; an incomplete last period
       (early end) does not end. Accumulators are averaged and reset at every
       period end, but only complete periods are output, i.e., not those that
       started before the first output day (see SW_MDL_is_output_period()).
       Note: a partial week at the end of a complete year counts as complete. */
    endperiod[eSW_Year] = (Bool) (doy == lastCalDoy);
    endperiod[eSW_Month] =
        (Bool) (month != notime && doy == cum_monthdays[month]);
    endperiod[eSW_Season] = (Bool) (endperiod[eSW_Month] && endMonSeason);
    endperiod[eSW_Week] =
        (Bool) (endperiod[eSW_Year] || (week != notime && doy % WKDAYS == 0));

    /* Update (base0) week and month counters */
    SW_ModelSim->month = doy2month(SW_ModelSim->doy, cum_monthdays);
    SW_ModelSim->week = doy2week(SW_ModelSim->doy);

    // The season advances on the day after a season ended
    if (endPrevSeason) {

        switch (prevSeason) {
        case eSW_Spring:
            SW_ModelSim->season = eSW_Summer;
            break;
        case eSW_Summer:
            SW_ModelSim->season = eSW_Fall;
            break;
        case eSW_Fall:
            SW_ModelSim->season = eSW_Winter;
            break;
        default: // Winter
            SW_ModelSim->season = eSW_Spring;
            break;
        }
    }
}

/**
@brief Obtain information from domain for one model run based on
user inputted suid

@param[in,out] SW_ModelIn Struct of type SW_MODEL_INPUTS holding basic input
    time information about the simulation
@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
    temporal/spatial information for a set of simulation runs
@param[in] fileNames Input netCDF files
@param[out] LogInfo Holds information on warnings and errors
*/
void SW_MDL_get_ModelRun(
    SW_MODEL_INPUTS *SW_ModelIn,
    SW_DOMAIN *SW_Domain,
    char *fileNames[],
    LOG_INFO *LogInfo
) {

    SW_ModelIn->startyr = SW_Domain->startyr;       // Copy start year
    SW_ModelIn->endyr = SW_Domain->endyr;           // Copy end year
    SW_ModelIn->startstart = SW_Domain->startstart; // Copy start doy
    SW_ModelIn->endend = SW_Domain->endend;         // Copy end doy
    SW_ModelIn->firstSimDoy = SW_Domain->firstSimDoy;

    memcpy(
        &SW_ModelIn->SW_SpinUp,
        &SW_Domain->SW_SpinUp,
        sizeof(SW_ModelIn->SW_SpinUp)
    );
    // Sampled spin-up years are owned by SW_Domain (not copied)
    SW_ModelIn->SW_SpinUp.years = NULL;
    SW_ModelIn->SW_SpinUp.nYears = 0;

    (void) LogInfo;
    (void) fileNames;
}
