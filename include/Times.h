/********************************************************/
/********************************************************/
/*  Source file: Times.h
 *  Type: header
 *
 *  Purpose: Provides a consistent definition for the
 *           time values that might be needed by various
 *           objects.
 *  History:
 *    9/11/01 -- INITIAL CODING - cwb  Originally coded to
 *          be used in SOILWAT.
 *
 *    12/02 -- IMPORTANT CHANGE -- cwb
 *          After modifying the code to integrate with STEPPE
 *          I found that the old system of starting most
 *          arrays from 1 (aka base1) was causing more problems
 *          than it was worth, so I modified all the arrays and
 *          times and other indices to start from 0 (aka base0).
 *          The basic logic is that the user will see base1
 *          numbers while the code will use base0.  Unfortunately
 *          this will require careful attention to the points
 *          at which the conversions must be made, eg, month
 *          indices read from a file will be base1 as will
 *          such times that appear in the output.
 *
 * 2/14/03 - cwb - the features of this code appear to be
 *          rather generally useful, so I took out the
 *          soilwat specific stuff and made a general
 *          codeset.
 *
 * 2/24/03 - cwb - Moved Doy2Month to a function in Times.c
 *
 *    19-Sep-03 (cwb) Imported a bunch of new routines
 *       and added the facility for model time.
 *	  09/26/2011	(drs)	added function interpolate_monthlyValues()
 */
/********************************************************/
/********************************************************/

#ifndef TIMES_H
#define TIMES_H

#include "include/generic.h"        // for Bool
#include "include/SW_datastructs.h" // for SW_WALLTIME, LOG_INFO
#include "include/SW_Defines.h"     // for TimeInt, WallTimeSpec

#ifdef __cplusplus
extern "C" {
#endif


/* =================================================== */
/*                    Local Defines                    */
/* --------------------------------------------------- */

/* constants for each month; this was previously a typedef enum.
 * Note: this has to be base0 and continuous. */
#define Jan 0
#define Feb 1
#define Mar 2
#define Apr 3
#define May 4
#define Jun 5
#define Jul 6
#define Aug 7
#define Sep 8
#define Oct 9
#define Nov 10
#define Dec 11
#define NoMonth 12

#define NoDay 999

#if defined(SW_WEEKDAYS) && SW_WEEKDAYS == PENTAD
#define WKDAYS 5
#else
#define WKDAYS 7
#endif

extern const TimeInt monthdays[];

/* Constants for timing specific sections (compute, I/O, or waiting for other
   processes) of the program run */
#define TIME_COMPUTE 0
#define TIME_IO_IN 1
#define TIME_IO_OUT 2
#define TIME_WAIT 3 // SWMPI only

/* =================================================== */
/*             Global Function Declarations            */
/* --------------------------------------------------- */
void Time_init_model(TimeInt days_in_month[]);

void Time_new_year(
    TimeInt year, TimeInt days_in_month[], TimeInt cum_monthdays[]
);

TimeInt Time_days_in_month(TimeInt month, TimeInt days_in_month[]);

TimeInt Time_get_lastdoy_y(TimeInt year);

TimeInt doy2month(const TimeInt doy, const TimeInt cum_monthdays[]);

TimeInt doy2mday(
    const TimeInt doy, TimeInt cum_monthdays[], const TimeInt days_in_month[]
);

TimeInt doy2week(TimeInt doy);

TimeInt yearto4digit(TimeInt yr);

Bool isleapyear(const TimeInt year);

void interpolate_monthlyValues(
    const double monthlyValues[],
    Bool interpAsBase1,
    TimeInt cum_monthdays[],
    TimeInt days_in_month[],
    double dailyValues[]
);

void set_walltime(WallTimeSpec *ts, Bool *ok);

double diff_walltime(WallTimeSpec start, Bool ok_start);

void SW_WT_StartTime(SW_WALLTIME *wt);

void SW_WT_TimeRun(WallTimeSpec ts, Bool ok_ts, int timeSec, SW_WALLTIME *wt);

void SW_WT_ReportTime(SW_WALLTIME wt, LOG_INFO *LogInfo);

void timeStringISO8601(char *timeString, unsigned int stringLength);

void Time_get_sim_doys(
    TimeInt year,
    TimeInt startYr,
    TimeInt endYr,
    TimeInt startstart,
    TimeInt endend,
    TimeInt *firstdoy,
    TimeInt *lastdoy
);

TimeInt Time_years_to_days(
    TimeInt startYr, TimeInt endYr, TimeInt startstart, TimeInt endend
);

TimeInt Time_sim_day_to_year(TimeInt year, TimeInt *numDays);

TimeInt Time_get_complete_years(
    TimeInt startYr,
    TimeInt endYr,
    TimeInt startstart,
    TimeInt endend,
    TimeInt *firstYr,
    TimeInt *lastYr
);

void Time_sim_day_to_date(
    TimeInt startYr,
    TimeInt firstSimDoy,
    TimeInt simDay,
    TimeInt *year,
    TimeInt *doy
);

TimeInt Time_get_days_in_season(TimeInt season, TimeInt year);

#ifdef __cplusplus
}
#endif

#endif
