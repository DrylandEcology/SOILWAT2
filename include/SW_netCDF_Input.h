#ifndef SWNETCDF_IN_H
#define SWNETCDF_IN_H

#include "include/generic.h"        // for Bool, IntUS
#include "include/SW_datastructs.h" // for SW_DOMAIN, SW_NETCDF_OUT, S...
#include "include/SW_Defines.h"     // for OutPeriod, SW_OUTNPERIODS, SW_OUTN...
#include <netcdf.h>                 // for NC_NOERR, nc_close, NC_DOUBLE
#include <stdio.h>                  // for size_t

#ifdef __cplusplus
extern "C" {
#endif

/* =================================================== */
/*                  Local Definitions                  */
/* --------------------------------------------------- */

#define DOMAIN_TEMP "Input_nc/domain_template.nc"
#define CACHE_DAY "start_day"

/** Number of input variables per input key a user can provide.

This represent the size of the second dimension of `inVarInfo`.

Except for 'inDomain', a value of 1 is added to numVarsInKey[] to account
for the the spatial index file (indexSpatial) that each input key contains.

Note: `numVarsInKey` and `possVarNames` must be consistent with each other. */
static const int numVarsInKey[SW_NINKEYSNC] = {
    2,                                /* inDomain */
    3,                                /* inSpatial */
    4,                                /* inTopo */
    12 + SWRC_PARAM_NMAX + NVEGTYPES, /* inSoil */
    5,                                /* inSite */
    2 + 5 * NVEGTYPES,                /* inVeg */
    15,                               /* inWeather */
    7,                                /* inClimate */
    14                                /* inMarkov */
};

#define ForEachNCInKey(k) for ((k) = 0; (k) < eSW_LastInKey; (k)++)

/* Indices within `inVarInfo` for specific information of a variable
(must match up with NUM_INPUT_INFO). */
#define INUNIT 0
#define INNCVARNAME 1
#define INVARUNITS 2
#define INDOMTYPE 3
#define INSITENAME 4
#define INCRSNAME 5
#define INGRIDMAPPING 6
#define INXAXIS 7
#define INXDIM 8
#define INYAXIS 9
#define INYDIM 10
#define INZAXIS 11
#define INTAXIS 12
#define INSTPATRN 13
#define INVAXIS 14

/* The size of the third dimension of `inVarInfo`.
Columns of interest, and excludes:
    - Input key and input name
    - "do input" flags in value
    - Input file name/pattern
    - Stride years, stride start, and stride end
    - Calendar override
    - User comment */
#define NUM_INPUT_INFO 15

#define MAX_NDIMS 5
#define SIM_INFO_NFLAGS 6

/** Progress status: SUID is ready for simulation */
#define PRGRSS_READY ((signed char) 0)

/** Progress status: SUID has successfully been simulated */
#define PRGRSS_DONE ((signed char) 1)

/** Progress status: SUID failed to simulate */
#define PRGRSS_FAIL ((signed char) -1)

/* =================================================== */
/*             Global Function Declarations            */
/* --------------------------------------------------- */

void SW_NCIN_alloc_temp_instorage(
    Bool allocSoil,
    double **tempVals,
    SW_SOIL_RUN_INPUTS **tempSoils,
    LOG_INFO *LogInfo
);

void SW_NCIN_dealloc_temp_instorage(
    double **tempVals, SW_SOIL_RUN_INPUTS **tempSoils
);

void SW_NCIN_soilProfile(
    SW_NETCDF_IN *SW_netCDFIn,
    Bool hasConsistentSoilLayerDepths,
    LyrIndex *nMaxSoilLayers,
    double depthsAllSoilLayers[],
    const size_t numSoilVarLyrs[],
    LyrIndex default_n_layers,
    const double default_depths[],
    LOG_INFO *LogInfo
);

void SW_NCIN_check_domain_dims(SW_DOMAIN *SW_Domain, LOG_INFO *LogInfo);

void SW_NCIN_create_domain_template(
    SW_DOMAIN *SW_Domain, char *fileName, LOG_INFO *LogInfo
);

void SW_NCIN_validate_cache_version(
    const char *cacheFileName, LOG_INFO *LogInfo
);

void SW_NCIN_get_start_sim_day(
    char *cacheFileName, IntU *startDay, LOG_INFO *LogInfo
);

void SW_NCIN_get_prev_settings(
    char *cacheFileName,
    TimeInt *prevStartYr,
    TimeInt *prevEndYr,
    TimeInt *prevStartDoy,
    TimeInt *prevEndDoy,
    TimeInt *prevFirstSimDoy,
    TimeInt *prevSpinupLastYr,
    LOG_INFO *LogInfo
);

void SW_NCIN_create_progress(SW_DOMAIN *SW_Domain, LOG_INFO *LogInfo);

void SW_NCIN_set_progress(
    int progFileID,
    int progVarID,
    size_t start[],
    size_t count[],
    const signed char *mark,
    LOG_INFO *LogInfo
);

Bool SW_NCIN_check_progress(
    int progFileID, int progVarID, size_t ncSUID[], LOG_INFO *LogInfo
);

void SW_NCIN_alloc_weather_indices_years(
    unsigned int **ncWeathYrStartIndex,
    unsigned int numStartEndIndices,
    unsigned int **numDaysInYear,
    unsigned int numYears,
    LOG_INFO *LogInfo
);

void SW_NCIN_read_inputs(
    SW_RUN *SW_Runs,
    SW_DOMAIN *SW_Domain,
    Bool readConstInfo,
    Bool callForEstWeathCoeff,
    TimeInt year,
    size_t yearIdx,
    double *tempVals,
    Bool readTempPPTOnly,
    size_t nActiveSites,
    SW_SOIL_RUN_INPUTS *newSoils,
    LOG_INFO *siteLogs,
    LOG_INFO *mainLogInfo
);

void SW_NCIN_check_input_config(
    SW_NETCDF_IN *SW_netCDFIn,
    Bool hasConsistentSoilLayerDepths,
    Bool inputsProvideSWRCp,
    Bool inputsProvideEvCo,
    Bool inputsProvideTrCo,
    LOG_INFO *LogInfo
);

void SW_NCIN_check_input_files(SW_DOMAIN *SW_Domain, LOG_INFO *LogInfo);

void SW_NCIN_open_dom_prog_files(
    int rank,
    SW_NETCDF_IN *SW_netCDFIn,
    SW_PATH_INPUTS *SW_PathInputs,
    LOG_INFO *LogInfo
);

void SW_NCIN_close_in_files(int *openInWeathFileIDs);

void SW_NCIN_close_files(SW_PATH_INPUTS *SW_PathInputs);

void SW_NCIN_init_ptrs(SW_NETCDF_IN *SW_netCDFIn);

void SW_NCIN_deconstruct(SW_NETCDF_IN *SW_netCDFIn);

void SW_NCIN_dealloc_inputkey_var_info(SW_NETCDF_IN *SW_netCDFIn, int key);

void SW_NCIN_deepCopy(
    size_t nSites,
    SW_NETCDF_IN *source_input,
    SW_NETCDF_IN *dest_input,
    LOG_INFO *LogInfo
);

void SW_NCIN_alloc_input_var_info(SW_NETCDF_IN *SW_netCDFIn, LOG_INFO *LogInfo);

void SW_NCIN_alloc_inputkey_var_info(
    SW_NETCDF_IN *SW_netCDFIn, int key, LOG_INFO *LogInfo
);

void SW_NCIN_read_input_vars(
    SW_NETCDF_IN *SW_netCDFIn,
    SW_NETCDF_OUT *SW_netCDFOut,
    SW_PATH_INPUTS *SW_PathInputs,
    LOG_INFO *LogInfo
);

void SW_NCIN_alloc_file_information(
    int numInVars,
    int key,
    char ***inputFiles,
    char ****ncWeatherInFiles,
    LOG_INFO *LogInfo
);

void SW_NCIN_create_units_converters(
    SW_NETCDF_IN *SW_netCDFIn, LOG_INFO *LogInfo
);

void SW_NCIN_alloc_weath_input_info(
    char ****outWeathFileNames,
    unsigned int ***ncWeatherInStartEndYrs,
    unsigned int numWeathIn,
    int weathVar,
    LOG_INFO *LogInfo
);

void SW_NCIN_allocate_startEndYrs(
    unsigned int ***ncWeatherInStartEndYrs,
    unsigned int numWeathIn,
    LOG_INFO *LogInfo
);

void SW_NCIN_precalc_lookups(
    SW_DOMAIN *SW_Domain, SW_WEATHER_INPUTS *SW_WeatherIn, LOG_INFO *LogInfo
);

void SW_NCIN_create_indices(SW_DOMAIN *SW_Domain, LOG_INFO *LogInfo);

void SW_NCIN_alloc_miss_vals(
    int numVars, double ***doubleMissVals, LOG_INFO *LogInfo
);

void SW_NCIN_alloc_sim_var_information(
    int numVars,
    int currKey,
    Bool allocDimVars,
    int **inVarIDs,
    nc_type **inVarType,
    double ***scaleAndAddFactVals,
    Bool ***missValFlags,
    int ***dimOrderInVar,
    size_t **numSoilVarLyrs,
    LOG_INFO *LogInfo
);

void SW_NCIN_allocDimVar(int numVars, int ***dimOrderInVar, LOG_INFO *LogInfo);

void SW_NCIN_handle_temp_inputs(
    Bool allocate,
    SW_DOMAIN *SW_Domain,
    double **tempVals,
    SW_SOIL_RUN_INPUTS **newSoils,
    LOG_INFO *LogInfo
);

void SW_NCIN_create_cache_file(
    SW_DOMAIN *SW_Domain, SW_RUN *sw_template, LOG_INFO *main_LogInfo
);

void SW_NCIN_handle_cache_vals(
    Bool read,
    SW_DOMAIN *SW_Domain,
    SW_RUN *sw_template,
    SW_RUN *SW_Runs,
    LOG_INFO *siteLogs,
    LOG_INFO *main_LogInfo
);

void SW_NCIN_write_cache(
    SW_DOMAIN *SW_Domain,
    SW_RUN *sw_template,
    SW_RUN *SW_Runs,
    LOG_INFO *siteLogs,
    Bool cacheAtEnd,
    Bool failedBeforeSim,
    Bool simulatedDays,
    LOG_INFO *main_LogInfo
);

void SW_NCIN_update_progress_status(
    SW_DOMAIN *SW_Domain, Bool setComp, LOG_INFO *main_LogInfo
);

void SW_NCIN_open_dom_temp(SW_DOMAIN *SW_Domain, LOG_INFO *LogInfo);

size_t SW_NCIN_calc_dyn_mem(
    SW_NETCDF_IN *netCDFInputs,
    SW_PATH_INPUTS *SW_PathInputs,
    size_t nSites,
    TimeInt startDoy
);

void SW_NCIN_check_mkv_time_coverage(SW_DOMAIN *SW_Domain, LOG_INFO *LogInfo);

void SW_NCIN_create_mkv_wgen_coeff_files(
    SW_DOMAIN *SW_Domain, LOG_INFO *LogInfo
);

void SW_NCIN_store_est_wgen_coeffs(
    SW_DOMAIN *SW_Domain,
    SW_RUN *SW_Runs,
    const LOG_INFO *siteLogs,
    LOG_INFO *LogInfo
);

#ifdef SWDEBUG
// Test hooks: function pointers to static functions, defined in the source
// file (declared here so that the compiler checks the signatures)
// NOLINTBEGIN(cppcoreguidelines-avoid-non-const-global-variables)
extern void (*test_generate_weather_filenames)(char **, const int[], char ***, TimeInt, TimeInt, const Bool[], char ****, unsigned int ***, unsigned int *, unsigned int *, LOG_INFO *);
extern void (*test_get_unpack_atts)(int, int, const char *, const char *, double[], LOG_INFO *);
// NOLINTEND(cppcoreguidelines-avoid-non-const-global-variables)
#endif

#ifdef __cplusplus
}
#endif

#endif // SWNETCDF_IN_H
