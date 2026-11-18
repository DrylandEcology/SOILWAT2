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
(depends on "current" year)

Mean monthly snow density is interpolated to daily values.

If mean monthly shortwave radiation is requested
(#SW_WEATHER_INPUTS.use_shortWaveRadMonthly), then it is converted to a
mean monthly clearness index (see clearnessindex_monthly())
after multiplication with the monthly scaling parameters
#SW_WEATHER_INPUTS.scale_shortWaveRad; the mean monthly clearness index
is then interpolated to daily values,
see #SW_SKY_INPUTS.clearnessIndex_daily.
Errors are reported, but warnings are not
(warnings are reported once per run by SW_SKY_init_run()).

@param[in] SW_ModelSim Struct of type SW_MODEL_SIM holding basic intermediate
    time information about the simulation run
@param[in] yearIdxSpinSim Index of current year across spinup and simulation
    period
@param[in,out] SkyRunIn Struct of type SW_SKY_INPUTS which describes sky
    conditions of the simulated site
@param[in] WeatherIn Struct of type SW_WEATHER_INPUTS holding
    meteorological input settings
@param[in] ModelRunIn Struct of type SW_MODEL_RUN_INPUTS holding
    site location (latitude, elevation, slope, aspect)
@param[in,out] SW_AtmDem Memoized variables pertaining to atmospheric demand
@param[out] LogInfo Holds information on warnings and errors

Note: time must be set with SW_MDL_new_year() or Time_new_year()
prior to this function.
*/
void SW_SKY_new_year(
    SW_MODEL_SIM *SW_ModelSim,
    int yearIdxSpinSim,
    SW_SKY_INPUTS *SkyRunIn,
    const SW_WEATHER_INPUTS *WeatherIn,
    const SW_MODEL_RUN_INPUTS *ModelRunIn,
    SW_ATMD_SIM *SW_AtmDem,
    LOG_INFO *LogInfo
) {

    Bool interpAsBase1 = swTRUE;
    TimeInt year = SW_ModelSim->year;
    TimeInt doy;
    Bool firstDayMissing =
        (Bool) (SkyRunIn->snow_density_daily[0] == SW_MISSING);
    Bool inSpinup = SW_ModelSim->inSpinup;
    double clearnessIndex[MAX_MONTHS];

    /* We only need to re-calculate values if this is first year or
       if previous year was different from current year in leap/noleap status
    */
    if (yearIdxSpinSim == 0 || (!inSpinup && SW_ModelSim->yearIdx == 0) ||
        isleapyear(year) != isleapyear(year - 1) ||
        (SW_ModelSim->progRestarted && firstDayMissing)) {

        interpolate_monthlyValues(
            SkyRunIn->snow_density,
            interpAsBase1,
            SW_ModelSim->cum_monthdays,
            SW_ModelSim->days_in_month,
            SkyRunIn->snow_density_daily
        );

        if (WeatherIn->use_shortWaveRadMonthly) {
            // Warnings were reported by SW_SKY_init_run()
            clearnessIndex_from_monthlyInputs(
                SkyRunIn,
                WeatherIn,
                ModelRunIn,
                swFALSE,
                SW_ModelSim->cum_monthdays,
                SW_AtmDem,
                clearnessIndex,
                LogInfo
            );
            if (LogInfo->stopRun) {
                return; // Exit function prematurely due to error
            }

            interpolate_monthlyValues(
                clearnessIndex,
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
    }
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
clearness index is calculated and checked for the calendar of the
first simulation year (see clearnessindex_monthly()); this reports
errors and warnings before a simulation starts and only once per run.
(SW_SKY_new_year() re-calculates the clearness index for each calendar
type, i.e., leap or non-leap year, without reporting warnings.)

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
    double clearnessIndex[MAX_MONTHS];

    checkSky(SkyRunIn, WeatherIn->use_shortWaveRadMonthly, LogInfo);
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }

    if (WeatherIn->use_shortWaveRadMonthly) {
        // Check only (report errors and warnings once before the simulation
        // starts); the values are discarded: SW_SKY_new_year() calculates
        // the clearness index for the calendar of each simulated year
        Time_init_model(days_in_month);
        Time_new_year(startyr, days_in_month, cum_monthdays);

        clearnessIndex_from_monthlyInputs(
            SkyRunIn,
            WeatherIn,
            ModelRunIn,
            swTRUE,
            cum_monthdays,
            SW_AtmDem,
            clearnessIndex,
            LogInfo
        );
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }
    }

    for (day = 0; day < MAX_DAYS + 1; day++) {
        SkyRunIn->snow_density_daily[day] = SW_MISSING;
        SkyRunIn->clearnessIndex_daily[day] = SW_MISSING;
    }
}
