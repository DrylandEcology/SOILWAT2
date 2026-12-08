/********************************************************/
/********************************************************/
/*	Source file: Sky.c
 Type: module - used by Weather.c
 Application: SOILWAT - soilwater dynamics simulator
 Purpose: Read / write and otherwise manage the
 information about the sky.
 History:

 (8/28/01) -- INITIAL CODING - cwb

 (10/12/2009) - (drs) added pressure

 01/12/2010	(drs) removed pressure (used for snow sublimation) in
 SW_SKY_read(void) as case 4

 06/16/2010	(drs) all cloud.in input files contain on line 1 cloud cover,
 line 2 wind speed, line 3 rel. humidity, and line 4 transmissivity, but
 SW_SKY_read() was reading rel. humidity from line 1 and cloud cover from line 3
 instead -> SW_SKY_read() is now reading as the input files are formatted

 08/22/2011	(drs) new 5th line in cloud.in containing snow densities
 (kg/m3): read  in SW_SKY_read(void) as case 4

 09/26/2011	(drs) added calls to Times.c:interpolate_monthlyValues() to
 SW_SKY_init() for each monthly input variable

 06/27/2013	(drs)	closed open files if LogError() with LOGERROR is called
 in SW_SKY_read()
 */
/********************************************************/
/********************************************************/


/* =================================================== */
/*                INCLUDES / DEFINES                   */
/* --------------------------------------------------- */
#include "include/SW_Sky.h"          // for SW_SKY_new_year, SW_SKY_read
#include "include/filefuncs.h"       // for CloseFile, GetALine, LogError
#include "include/generic.h"         // for Bool, LOGERROR, swTRUE
#include "include/SW_datastructs.h"  // for LOG_INFO, SW_MODEL, SW_SKY_INPUTS
#include "include/SW_Defines.h"      // for MAX_FILENAMESIZE, MAX_MONTHS
#include "include/SW_Files.h"        // for eSky
#include "include/SW_Flow_lib_PET.h" // for clearnessindex_monthly
#include "include/Times.h"           // for isleapyear, Time_new_year, ...
#include <math.h>                    // for isfinite, fmax
#include <stdio.h>                   // for sscanf, FILE

/* =================================================== */
/*             Local Function Definitions              */
/* --------------------------------------------------- */

/**
@brief Mean monthly clearness index from scaled mean monthly shortwave
radiation inputs

Mean monthly shortwave radiation inputs are multiplied by the monthly
scaling parameters #SW_WEATHER_INPUTS.scale_shortWaveRad
before the clearness index is calculated (and checked),
see clearnessindex_monthly().

@param[in] SkyRunIn Struct of type SW_SKY_INPUTS which describes sky
    conditions of the simulated site
@param[in] WeatherIn Struct of type SW_WEATHER_INPUTS holding
    meteorological input settings
@param[in] ModelRunIn Struct of type SW_MODEL_RUN_INPUTS holding
    site location (latitude, elevation, slope, aspect)
@param[in] reportWarnings Report warnings (errors are always reported)
@param[in] cum_monthdays Monthly cumulative number of days for "current"
    year
@param[in,out] SW_AtmDem Memoized variables pertaining to atmospheric demand
@param[out] clearnessIndex Array of size #MAX_MONTHS with mean monthly
    clearness index [0-1]
@param[out] LogInfo Holds information on warnings and errors
*/
static void clearnessIndex_from_monthlyInputs(
    const SW_SKY_INPUTS *SkyRunIn,
    const SW_WEATHER_INPUTS *WeatherIn,
    const SW_MODEL_RUN_INPUTS *ModelRunIn,
    Bool reportWarnings,
    const TimeInt cum_monthdays[],
    SW_ATMD_SIM *SW_AtmDem,
    double clearnessIndex[],
    LOG_INFO *LogInfo
) {
    unsigned int month;
    double shortWaveRadScaled[MAX_MONTHS];

    // Scale mean monthly inputs (multiplicative, as for daily
    // shortwave radiation inputs)
    for (month = 0; month < MAX_MONTHS; month++) {
        shortWaveRadScaled[month] = fmax(
            0.,
            WeatherIn->scale_shortWaveRad[month] * SkyRunIn->shortWaveRad[month]
        );
    }

    clearnessindex_monthly(
        SW_AtmDem,
        ModelRunIn->latitude,
        ModelRunIn->elevation,
        ModelRunIn->slope,
        ModelRunIn->aspect,
        shortWaveRadScaled,
        WeatherIn->desc_rsds,
        WeatherIn->fixWeatherData[idFixMAXRSDS],
        reportWarnings,
        cum_monthdays,
        clearnessIndex,
        LogInfo
    );
}

/* =================================================== */
/*             Global Function Definitions             */
/* --------------------------------------------------- */

/**
@brief Reads in file for sky.

The file contains six required rows of mean monthly values
(cloud cover, wind speed, relative humidity, snow density,
number of precipitation events per day, downward surface shortwave radiation).

@param[in] txtInFiles Array of program in/output files
@param[out] SW_SkyIn Struct of type SW_SKY_INPUTS which describes sky conditions
    over the simulated site
@param[out] LogInfo Holds information on warnings and errors
*/
void SW_SKY_read(
    char *txtInFiles[], SW_SKY_INPUTS *SW_SkyIn, LOG_INFO *LogInfo
) {
    /* =================================================== */
    /* 6-Oct-03 (cwb) - all this time I had lines 1 & 3
     *                  switched!
     * 06/16/2010	(drs) all cloud.in input files contain on line 1 cloud
     * cover, line 2 wind speed, line 3 rel. humidity, and line 4
     * transmissivity, but SW_SKY_read() was reading rel. humidity from line 1
     * and cloud cover from line 3 instead -> SW_SKY_read() is now reading as
     * the input files are formatted
     */

    FILE *f;
    int lineno = 0;
    int x = 0;
    int k;
    int index;
    double tmp[MAX_MONTHS];
    char *MyFileName;
    char inbuf[MAX_FILENAMESIZE];
    char tmpStrs[MAX_MONTHS][20] = {{'\0'}};
    const int nRowsRequired = 6;

    MyFileName = txtInFiles[eSky];
    f = OpenFile(MyFileName, "r", LogInfo);
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }

    while (GetALine(f, inbuf, MAX_FILENAMESIZE, LogInfo)) {
        x = sscanf(
            inbuf,
            "%19s %19s %19s %19s %19s %19s %19s %19s %19s %19s %19s %19s",
            tmpStrs[0],
            tmpStrs[1],
            tmpStrs[2],
            tmpStrs[3],
            tmpStrs[4],
            tmpStrs[5],
            tmpStrs[6],
            tmpStrs[7],
            tmpStrs[8],
            tmpStrs[9],
            tmpStrs[10],
            tmpStrs[11]
        );

        if (x != 12) {
            LogError(
                LogInfo,
                LOGERROR,
                "%s : invalid record %d.\n",
                MyFileName,
                lineno
            );
            goto closeFile;
        }

        for (index = 0; index < MAX_MONTHS; index++) {
            tmp[index] = sw_strtod(tmpStrs[index], MyFileName, LogInfo);
            if (LogInfo->stopRun) {
                goto closeFile;
            }
        }

        switch (lineno) {
        case 0:
            for (k = 0; k < MAX_MONTHS; k++) {
                SW_SkyIn->cloudcov[k] = tmp[k];
            }
            break;
        case 1:
            for (k = 0; k < MAX_MONTHS; k++) {
                SW_SkyIn->windspeed[k] = tmp[k];
            }
            break;
        case 2:
            for (k = 0; k < MAX_MONTHS; k++) {
                SW_SkyIn->r_humidity[k] = tmp[k];
            }
            break;
        case 3:
            for (k = 0; k < MAX_MONTHS; k++) {
                SW_SkyIn->snow_density[k] = tmp[k];
            }
            break;
        case 4:
            for (k = 0; k < MAX_MONTHS; k++) {
                SW_SkyIn->n_rain_per_day[k] = tmp[k];
            }
            break;
        case 5:
            for (k = 0; k < MAX_MONTHS; k++) {
                SW_SkyIn->shortWaveRad[k] = tmp[k];
            }
            break;

        default:
            LogError(
                LogInfo,
                LOGERROR,
                "%s : too many rows %d.\n",
                MyFileName,
                lineno
            );
            goto closeFile;

            break;
        }

        lineno++;
    }

    if (!LogInfo->stopRun && lineno < nRowsRequired) {
        LogError(
            LogInfo,
            LOGERROR,
            "%s : too few rows (%d instead of %d).",
            MyFileName,
            lineno,
            nRowsRequired
        );
    }

closeFile: { CloseFile(&f, LogInfo); }
}

/**
@brief Interpolate monthly input values to daily records
(depends on the calendar of the "current" year)

Mean monthly snow density is interpolated to daily values.

If mean monthly shortwave radiation is requested
(#SW_WEATHER_INPUTS.use_shortWaveRadMonthly), then the mean monthly
clearness index of the calendar of the current year
(see #SW_SKY_INPUTS.clearnessIndexByCalendar, calculated by
SW_SKY_init_run()) is interpolated to daily values,
see #SW_SKY_INPUTS.clearnessIndex_daily.

Daily values depend only on the calendar, i.e., leap or non-leap year;
they are interpolated only if the calendar of the current year differs from
the calendar of the current daily values (#SW_SKY_INPUTS.calendarIsLeap),
e.g., in the first simulated year of a run (including a restarted run),
or if the current year and the year simulated before differ in their
leap status (simulated years are not consecutive during spinup).

@param[in] SW_ModelSim Struct of type SW_MODEL_SIM holding basic intermediate
    time information about the simulation run
@param[in,out] SkyRunIn Struct of type SW_SKY_INPUTS which describes sky
    conditions of the simulated site
@param[in] use_shortWaveRadMonthly Flag indicating that mean monthly
    shortwave radiation is used,
    see #SW_WEATHER_INPUTS.use_shortWaveRadMonthly
@param[out] LogInfo Holds information on warnings and errors

Note: time must be set with SW_MDL_new_year() or Time_new_year()
prior to this function; SW_SKY_init_run() must be called before the
first call of this function of a run.
*/
void SW_SKY_new_year(
    SW_MODEL_SIM *SW_ModelSim,
    SW_SKY_INPUTS *SkyRunIn,
    Bool use_shortWaveRadMonthly,
    LOG_INFO *LogInfo
) {

    Bool interpAsBase1 = swTRUE;
    int isLeap = isleapyear(SW_ModelSim->year) ? 1 : 0;
    TimeInt doy;

    if (isLeap == SkyRunIn->calendarIsLeap) {
        return; // Daily values are those of the current calendar
    }

    interpolate_monthlyValues(
        SkyRunIn->snow_density,
        interpAsBase1,
        SW_ModelSim->cum_monthdays,
        SW_ModelSim->days_in_month,
        SkyRunIn->snow_density_daily
    );

    if (use_shortWaveRadMonthly) {
        // Guard against call-order errors: SW_SKY_init_run() calculates
        // the mean monthly clearness index if it is used
        if (missing(SkyRunIn->clearnessIndexByCalendar[isLeap][0])) {
            LogError(
                LogInfo,
                LOGERROR,
                "Mean monthly clearness index (from mean monthly "
                "shortwave radiation) is missing; "
                "the run was not initialized with SW_SKY_init_run()."
            );
            return; // Exit function prematurely due to error
        }

        interpolate_monthlyValues(
            SkyRunIn->clearnessIndexByCalendar[isLeap],
            interpAsBase1,
            SW_ModelSim->cum_monthdays,
            SW_ModelSim->days_in_month,
            SkyRunIn->clearnessIndex_daily
        );

        // Linear interpolation of values in [0, 1] stays in [0, 1];
        // this check guards against unexpected values
        for (doy = 1; doy <= MAX_DAYS; doy++) {
            if (!isfinite(SkyRunIn->clearnessIndex_daily[doy]) ||
                SkyRunIn->clearnessIndex_daily[doy] < 0. ||
                GT(SkyRunIn->clearnessIndex_daily[doy], 1.)) {
                LogError(
                    LogInfo,
                    LOGERROR,
                    "Daily clearness index (%f) from mean monthly "
                    "shortwave radiation is not in [0, 1] on day %u.",
                    SkyRunIn->clearnessIndex_daily[doy],
                    doy
                );
                return; // Exit function prematurely due to error
            }
        }
    }

    SkyRunIn->calendarIsLeap = isLeap;
}

/**
@brief Validate mean monthly climate values

Note: This function does not check r_humidity, cloudcov, and windspeed;
these variables are checked by checkYearlyWeather() at a daily time step.

@param[in] SkyRunIn Struct of type SW_SKY_INPUTS which describes sky conditions
    of the simulated site
@param[in] use_shortWaveRadMonthly Flag indicating that mean monthly
    shortwave radiation is used (and thus checked)
@param[out] LogInfo Holds information on warnings and errors
*/
void checkSky(
    SW_SKY_INPUTS *SkyRunIn, Bool use_shortWaveRadMonthly, LOG_INFO *LogInfo
) {
    unsigned int mon;

    for (mon = 0; mon < MAX_MONTHS; mon++) {
        if (!isfinite(SkyRunIn->snow_density[mon]) ||
            SkyRunIn->snow_density[mon] <= 0) {
            LogError(
                LogInfo,
                LOGERROR,
                "snowdensity (%.4f) is zero, negative or not finite in month "
                "%d.",
                SkyRunIn->snow_density[mon],
                mon + 1
            );
            return;
        }

        if (!isfinite(SkyRunIn->n_rain_per_day[mon]) ||
            SkyRunIn->n_rain_per_day[mon] <= 0) {
            LogError(
                LogInfo,
                LOGERROR,
                "n_rain_per_day (%.4f) is zero, negative or not finite in "
                "month %d.",
                SkyRunIn->n_rain_per_day[mon],
                mon + 1
            );
            return;
        }

        if (use_shortWaveRadMonthly &&
            (missing(SkyRunIn->shortWaveRad[mon]) ||
             !isfinite(SkyRunIn->shortWaveRad[mon]) ||
             SkyRunIn->shortWaveRad[mon] < 0.)) {
            LogError(
                LogInfo,
                LOGERROR,
                "Mean monthly shortwave radiation (%.4f) is missing, negative "
                "or not finite in month %d.",
                SkyRunIn->shortWaveRad[mon],
                mon + 1
            );
            return;
        }
    }
}

/**
@brief Initialize sky-related values for a simulation run

Mean monthly inputs are validated, see checkSky().
If mean monthly shortwave radiation is used
(#SW_WEATHER_INPUTS.use_shortWaveRadMonthly), then the mean monthly
clearness index is calculated and checked for the calendar of a non-leap
and of a leap year (see clearnessindex_monthly()) and stored
(#SW_SKY_INPUTS.clearnessIndexByCalendar);
SW_SKY_new_year() interpolates the values of the calendar of each
simulated year. Errors are reported for both calendars before a simulation
starts; warnings are reported once per run, for the calendar of the
first simulation year.

Daily values are reset to missing and marked as not yet interpolated
(#SW_SKY_INPUTS.calendarIsLeap).

@param[in,out] SkyRunIn Struct of type SW_SKY_INPUTS which describes sky
    conditions of the simulated site
@param[in] WeatherIn Struct of type SW_WEATHER_INPUTS holding
    meteorological input settings
@param[in] ModelRunIn Struct of type SW_MODEL_RUN_INPUTS holding
    site location (latitude, elevation, slope, aspect)
@param[in] startyr First calendar year of the simulation period
@param[in,out] SW_AtmDem Memoized variables pertaining to atmospheric demand
@param[out] LogInfo Holds information on warnings and errors
*/
void SW_SKY_init_run(
    SW_SKY_INPUTS *SkyRunIn,
    const SW_WEATHER_INPUTS *WeatherIn,
    const SW_MODEL_RUN_INPUTS *ModelRunIn,
    TimeInt startyr,
    SW_ATMD_SIM *SW_AtmDem,
    LOG_INFO *LogInfo
) {
    TimeInt day;
    TimeInt days_in_month[MAX_MONTHS];
    TimeInt cum_monthdays[MAX_MONTHS];
    TimeInt calendarYear = startyr;
    int isLeap;
    int k;
    unsigned int month;

    SkyRunIn->calendarIsLeap = -1;

    for (day = 0; day < MAX_DAYS + 1; day++) {
        SkyRunIn->snow_density_daily[day] = SW_MISSING;
        SkyRunIn->clearnessIndex_daily[day] = SW_MISSING;
    }

    for (k = 0; k < 2; k++) {
        for (month = 0; month < MAX_MONTHS; month++) {
            SkyRunIn->clearnessIndexByCalendar[k][month] = SW_MISSING;
        }
    }

    checkSky(SkyRunIn, WeatherIn->use_shortWaveRadMonthly, LogInfo);
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }

    if (WeatherIn->use_shortWaveRadMonthly) {
        Time_init_model(days_in_month);

        // Calendar of the first simulation year (reports warnings),
        // then the other calendar (reports errors only), represented by
        // the next year with the other leap status
        for (k = 0; k < 2; k++) {
            if (k == 1) {
                do {
                    calendarYear++;
                } while (isleapyear(calendarYear) == isleapyear(startyr));
            }

            isLeap = isleapyear(calendarYear) ? 1 : 0;
            Time_new_year(calendarYear, days_in_month, cum_monthdays);

            clearnessIndex_from_monthlyInputs(
                SkyRunIn,
                WeatherIn,
                ModelRunIn,
                (Bool) (k == 0),
                cum_monthdays,
                SW_AtmDem,
                SkyRunIn->clearnessIndexByCalendar[isLeap],
                LogInfo
            );
            if (LogInfo->stopRun) {
                return; // Exit function prematurely due to error
            }
        }
    }
}
