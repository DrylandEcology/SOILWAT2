/********************************************************/
/********************************************************/
/*  Source file: SW_Defines.h
 *  Type: header
 *  Application: SOILWAT - soilwater dynamics simulator
 *  Purpose: Define all the commonly used constants,
 *           looping constructs, and enumeration types
 *           that are used by most of the model code.
 *  History:
 *     (8/28/01) -- INITIAL CODING - cwb
 * 09/09/2011	(drs) added #define ForEachXXXTranspLayer() for each
 *    vegetation type (XXX = tree, shrub, grass)
 * 05/31/2012  (DLM) added MAX_ST_RGR definition for the maximum amount of
 *    soil temperature regressions allowed...
 * 07/09/2013	(clk) added the ForEachForbTranspLayer(i) function
 * 01/02/2015	(drs) changed MAX_ST_RGR from 30 to 100
 *    (to allow a depth of 10 m and 10 cm intervals)
 */
/********************************************************/
/********************************************************/

#ifndef SOILW_DEF_H
#define SOILW_DEF_H

#include <time.h> // for time_t, timespec

#if !defined(RSOILWAT)              /* rSOILWAT2 uses R's RNGs */
#include "external/pcg/pcg_basic.h" // for pcg32_random_t
#endif

#if defined(SWNETCDF) && defined(SWUDUNITS)
#include <udunits2.h> // for cv_converter
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* SOILWAT2 version and compile time metadata */
#ifndef SW2_VERSION
#define SW2_VERSION "unset"
#endif

#ifndef USERNAME
#define USERNAME "unset"
#endif

#ifndef HOSTNAME
#define HOSTNAME "unset"
#endif

#define BUILD_DATE __DATE__
#define BUILD_TIME __TIME__


/* Time in seconds to wrap up the SOILWAT2 program before wall time is
 * completely exhausted */
#define SW_WRAPUPTIME 2

/* Not sure if this parameter is variable or a consequence of algebra,
 * but it's different in the FORTRAN version than in the ELM doc.
 * If deemed to need changing, might as well recompile rather than
 * confuse users with an unchanging parameter.
 */
#define SLOW_DRAIN_DEPTH 15. /* numerator over depth in slow drain equation */

/* some basic constants */
#define MAX_LAYERS 25        /**< Maximum number of soil layers */
#define MAX_TRANSP_REGIONS 4 /**< Maximum number of transpiration regions */
#define MAX_ST_RGR 100       /**< Maximum number of soil temperature nodes */
#define MAX_NSPECIES 20      /**< Maximum number of vegetation species */

#define SW_MISSING 999. /**< Value to use as MISSING */

// Euler's constant
#ifdef M_E
#define swE M_E
#else
#define swE 2.71828182845904523536028747135266249
#endif


/* M_PI and M_PI_2 from <math.h> if implementation conforms to POSIX extension
   but may not be defined for any implementation that conforms to the C standard
*/
#if defined(M_PI) && defined(M_PI_2)
#define swPI M_PI
#define swPI_half M_PI_2
#else
#define swPI 3.141592653589793238462643383279502884197169399375
#define swPI_half 1.57079632679489661923132169163975144
#endif

#define swPI2 6.28318530717958647692528676655900577


/** Convert arc-degrees to radians, i.e., x * deg_to_rad with deg_to_rad = pi /
 * 180 (17 significant digits, i.e., the double closest to pi / 180) */
#define deg_to_rad 0.017453292519943295
/** Convert radians to arc-degrees, i.e., x * rad_to_deg with rad_to_deg = 180 /
 * pi (the double closest to 180 / pi) */
#define rad_to_deg 57.29577951308232

/** the # of seconds in a day... (24 hrs * 60 mins/hr * 60 sec/min = 86400
 * seconds) */
#define SEC_PER_DAY 86400.

/** max output string length: in get_transp: 4*every soil layer with 14 chars */
#define OUTSTRLEN 3000

/** number of floating point decimal digits written to output files */
#define OUT_DIGITS 6

/** Separator used when generating text-based output files (csv-format) */
#define OUTSEP ','

// was 256 & 1024...
#define MAX_FILENAMESIZE 512
#define MAX_PATHSIZE 2048

/* Large storage for a value when reading in key-value pairs from an input file
 */
#define LARGE_VALUE 1024

/* Maximum number of messages to store in LOG_INFO */
#define MAX_MSGS 10

/* Maximum number of characters for a single message in LOG_INFO */
#define MAX_LOG_SIZE 300

/* this could be defined by STEPWAT */
#ifndef DFLT_FIRSTFILE
#define DFLT_FIRSTFILE "files.in"
#endif

#define MAX_SPECIESNAMELEN 4 /* for vegestab */

/* Constant for a key not found when reading in a key-value style input file */
#define KEY_NOT_FOUND -1

/* convenience indices to arrays in the model */
#define TWO_DAYS 2
#define SW_TOP 0
#define SW_BOT 1
#define SW_MIN 0
#define SW_MAX 1

/* indices to vegetation types */
#define NVEGTYPES 6 /**< Number of vegetation types implemented */
#define SW_TREENL 0 /**< Index for needle-leaved tree type */
#define SW_TREEBL 1 /**< Index for broad-leaved tree type */
#define SW_SHRUB 2  /**< Index for shrub type */
#define SW_FORBS 3  /**< Index for forb type */
#define SW_GRASS3 4 /**< Index for C3-grass type */
#define SW_GRASS4 5 /**< Index for C4-grass type */

/** Value of SW_WEEKDAYS that defines output weeks as 7-day periods (heptads).
Compilation: `make CPPFLAGS="-DSW_WEEKDAYS=\'H\'"` or simply `make` */
#define HEPTAD 'H'

/** Value of SW_WEEKDAYS that defines output weeks as 5-day periods (pentads).
Compilation: `make CPPFLAGS="-DSW_WEEKDAYS=\'P\'"` */
#define PENTAD 'P'

/* Constants for number of seasons, months, weeks, and days in a year */
#define MAX_SEASONS 4
#define MAX_MONTHS 12
#define MAX_DAYS 366

#if !defined(SW_WEEKDAYS) || SW_WEEKDAYS == HEPTAD
#define MAX_WEEKS 53
#elif SW_WEEKDAYS == PENTAD
#define MAX_WEEKS 74
#else
#error "SW_WEEKDAYS must be 'H' (heptad) or 'P' (pentad)"
#endif


// Constants for the number of days within a season
// February is defaulted to 28 and must be adjusted for when this
// is used if a leap year
#define SW_NDAYSINSPRING 92
#define SW_NDAYSINSUMMER 92
#define SW_NDAYSINFALL 91
#define SW_NDAYSINWINTER 90

/** Maximal number of SWRC parameters implemented */
#define SWRC_PARAM_NMAX 6

/*
   Indices to daily input flags/indices (dailyInputFlags & dailyInputIndices in
   SW_WEATHER) The order of these indices must match the order of weather input
   flags within `weathsetup.in`
*/

/** Maximum number of columns that can be input in a weath.YYYY file */
#define MAX_INPUT_COLUMNS 14
#define TEMP_MAX 0
#define TEMP_MIN 1
#define PPT 2
#define CLOUD_COV 3
#define WIND_SPEED 4
#define WIND_EAST 5
#define WIND_NORTH 6
#define REL_HUMID 7
#define REL_HUMID_MAX 8
#define REL_HUMID_MIN 9
#define SPEC_HUMID 10
#define TEMP_DEWPOINT 11
#define ACTUAL_VP 12
#define SHORT_WR 13

/** Number of user options that describe shortwave radiation inputs
(values 0, 1, 2), see #SW_WEATHER_INPUTS.desc_rsds and solar_radiation() */
#define N_DESC_RSDS 3

/** Description of shortwave radiation values that represent the
clearness index (internal use only; not a user option),
see solar_radiation() */
#define DESC_RSDS_CLEARNESSINDEX 3

/** Minimum mean daily extraterrestrial horizontal irradiation of a month
[MJ m-2 d-1] for which a mean monthly clearness index is calculated from
mean monthly shortwave radiation, see clearnessindex_monthly() */
#define MIN_HOH_CLEARNESSINDEX 1.


/** Count of options that fix daily weather inputs, see #FixWeatherType */
#define NFIXWEATHER 3

/** Options to fix daily weather inputs */
typedef enum {
    idFixMINMAX,  /**< Index of fix if min > max */
    idFixPERCENT, /**< Index of fix if percentage > 100% */
    idFixMAXRSDS  /**< Index of fix if observed radiation > extraterrestrial */
} FixWeatherType;

/** Options for albedo methods */
typedef enum {
    /** Albedo method 'albedoFixed': cover-weighted sum over PFTs and
     * bare ground with fixed values (default prior to v8.4.0) */
    albedoFixed,
    /** Albedo method 'albedoDynamic1': composite albedo from snow, soil and
     * vegetation (recommended since v8.4.0) */
    albedoDynamic1
} AlbedoMethod;

/* output period specifiers */
#define SW_DAY "DY"
#define SW_WEEK "WK"
#define SW_MONTH "MO"
#define SW_SEASON "SN"
#define SW_YEAR "YR"

#define SW_DAY_LONG "Day"
#define SW_WEEK_LONG "Week"
#define SW_MONTH_LONG "Month"
#define SW_SEASON_LONG "Season"
#define SW_YEAR_LONG "Year"

#define SW_OUTNPERIODS 5 // must match with defines below except `eSW_NoTime`
#define eSW_Day 0
#define eSW_Week 1
#define eSW_Month 2
#define eSW_Season 3
#define eSW_Year 4
#define eSW_NoTime 999 // no time period

#define SW_OUTNSEASONS MAX_SEASONS

#define eSW_Spring 0
#define eSW_Summer 1
#define eSW_Fall 2
#define eSW_Winter 3

// c++ doesn't support (pd)++ for pd as a typedef enum OutPeriod in
// macro `ForEachOutPeriod` --> instead, define as type unsigned int
typedef unsigned short OutPeriod;

/** Number of output keys

    Update the following if \ref SW_OUTNKEYS is changed
        - tests/example/Input/outsetup.in
        - tests/example/Input_nc/SW2_netCDF_output_variables.tsv
        - SWVarUnits
        - possKeys
        - key2obj
        - key2str
        - SW_OUT_set_out_counts()
        - SW_OUT_set_colnames()
        - average_for()
        - sumof_XXX()

    See also the (outdated) \ref out_algo "output algorithm documentation"
*/
#define SW_OUTNKEYS 35

// maximum number of output variables per OutKey
#define SW_OUTNMAXVARS MAX_NSPECIES

/** Number of keys that will be read-in for input netCDFs */
#define SW_NINKEYSNC 8

/** NetCDF domain constants */
#define NC_DIMS 2

/*------------ DON'T CHANGE ANYTHING BELOW THIS LINE ------------*/
/* Macros to simplify and add consistency to common tasks */
/* Note the loop var must be declared as LyrIndex */
#define ForEachSoilLayer(i, n_layers) for ((i) = 0; (i) < (n_layers); (i)++)

#define ForEachEvapLayer(i, n_evap_lyrs) \
    for ((i) = 0; (i) < (n_evap_lyrs); (i)++)

#ifdef STEPWAT
#define ForEachTranspLayer(i, n_transp_lyrs, veg_index) \
    for ((i) = 0; (i) < (n_transp_lyrs)[(veg_index)]; (i)++)
#endif

#define ForEachTranspRegion(r, n_transp_rgn) \
    for ((r) = 0; (r) < ((unsigned int) n_transp_rgn); (r)++)

#define ForEachVegType(k) for ((k) = 0; (k) < NVEGTYPES; (k)++)

/* reverse for-loop with k in [NVEGTYPES - 1, 0] */
#define ForEachVegTypeBottomUp(k) for ((k) = NVEGTYPES; (k)-- > 0;)

/* define m as Months */
#define ForEachMonth(m) for ((m) = Jan; (m) <= Dec; (m)++)

#define ForEachOutPeriod(k) for ((k) = eSW_Day; (k) <= eSW_Year; (k)++)


/* The ARCTANGENT function req'd by the original fortran produces
 * a highly configurable logistic curve. It was unfortunately
 * named tanfunc() in the original model, so I'm keeping it to
 * reduce confusion.  This is a very important function used in
 * lots of places.  It is described in detail in
 *    Parton, W.J., Innis, G.S.  1972 (July).  Some Graphs and Their
 *      Functional Forms.  U.S. International Biological Program,
 *      Grassland Biome, Tech. Rpt. No. 153.
 * The req'd parameters are (from Parton & Innis):
 *   z - the X variable
 *   a - X value of inflection point
 *   b - Y value of inflection point
 *   c - step size (diff of max point to min point)
 *   d - slope of line at inflection point
 */
#define tanfunc(z, a, b, c, d) \
    ((b) + ((c) / swPI) * atan(swPI * (d) * ((z) - (a))))

/* To facilitate providing parameters to tanfunc() from the model,
 * this typedef can be used.  The parameters are analagous to a-d
 * above.  Some older C versions (of mine) name these differently
 * based on my own experiments with the behavior of the function
 * before I got the documentation.
 */
typedef struct {
    double xinflec, yinflec, range, slope;
} tanfunc_t;

/* standardize the test for missing */
/* isfinite is C99 and std::isfinite is C++11 */
#define missing(x) (EQ(fabs((x)), SW_MISSING) || !isfinite((x)))

/* types to identify the various modules/objects */
typedef enum {
    eF,   /* file management */
    eMDL, /* model */
    eWTH, /* weather */
    eSIT, /* site */
    eSWC, /* soil water */
    eVES, /* vegetation establishement */
    eVPD, /* vegetation production */
    eOUT  /* output */
} ObjType;

/* Types to use for time and layer-related values and make a custom flag */
typedef unsigned int TimeInt;
typedef unsigned int LyrIndex;
typedef signed char flag;


/* Wall time functionality */
#if (defined(__STDC__) && defined(__STDC_VERSION__) && \
     __STDC_VERSION__ >= 201112L)
/* C11 or later */
#define SW_TIMESPEC 1
typedef struct timespec WallTimeSpec;
#else
#define SW_TIMESPEC 0
typedef time_t WallTimeSpec;
#endif

/* =================================================== */
/*                   RNG structs                    */
/* --------------------------------------------------- */
#if defined(RSOILWAT)
typedef int sw_random_t; /* not used by rSOILWAT2; it uses instead R's RNG */
#else
typedef pcg32_random_t sw_random_t;
#endif

/* =================================================== */
/*                   unit conversion structs           */
/* --------------------------------------------------- */
#if defined(SWNETCDF) && defined(SWUDUNITS)
typedef cv_converter sw_converter_t; /* udunits unit converter */
#else
typedef int sw_converter_t;
#endif

/**
 * @brief Exit status of SOILWAT2 if a stop request (signal) ended the run
 * before the end of the requested simulation
 *
 * A complete run ends with `EXIT_SUCCESS` (0) and a run that stops because
 * of an error with `EXIT_FAILURE` (1). In nc and mpi mode, the next run
 * continues the simulation from the cache file.
 */
#define SW_EXIT_STOPPED 3

/* =================================================== */
/*                   Parallel Support                  */
/* --------------------------------------------------- */

/**
 * @brief General constant to define what value a root process will hold.
 * This is mainly only useful when SWMPI mode is enabled, however is good
 * to have to not have the line "rank == 0" in places that are not guaranteed
 * to have SWMPI functionality
 */
#define ROOT_PROC 0

/**
 * @brief Helper macro to clean up repetative goto's within the code,
 * mainly when having parallel support, i.e., the use of
 *  `SW_MPI_setup_fail()`
 *
 * @param[in] stopRun A flag specifying if a run should be stopped due
 * to a fatal error
 * @param[in] label Name of the label to jump to
 */
#if defined(SWMPI)
#define checkJumpToLabel(stopRun, label)                            \
    do {                                                            \
        if (SW_MPI_setup_fail(stopRun, MPI_COMM_WORLD) != NC_NOERR) \
            goto label;                                             \
    } while (0)
#else
#define checkJumpToLabel(stopRun, label) \
    do {                                 \
        if (stopRun)                     \
            goto label;                  \
    } while (0)
#endif

/**
 * @brief Similar to that of `checkJumpToLabel` but returns from a function
 * rather than jumping to a label
 *
 * @param[in] stopRun A flag specifying if a run should be stopped due
 * to a fatal error
 */
#if defined(SWMPI)
#define checkReturn(stopRun)                                        \
    do {                                                            \
        if (SW_MPI_setup_fail(stopRun, MPI_COMM_WORLD) != NC_NOERR) \
            return;                                                 \
    } while (0)
#else
#define checkReturn(stopRun) \
    do {                     \
        if (stopRun)         \
            return;          \
    } while (0)
#endif

#if defined(SWMPI)
#define SW_MAX_PROCESSOR_NAME MPI_MAX_PROCESSOR_NAME
#else
#define SW_MAX_PROCESSOR_NAME 1
#endif

/* Memory/storage definitions */
#define KB_TO_BYTES (size_t)(1024)
#define GB_TO_BYTES (size_t)(KB_TO_BYTES * KB_TO_BYTES * KB_TO_BYTES)

#ifdef __cplusplus
}
#endif

#endif
