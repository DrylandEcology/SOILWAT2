/* =================================================== */
/*                INCLUDES / DEFINES                   */
/* --------------------------------------------------- */
#include "include/SW_netCDF_Input.h"   // for SW_NCIN_soilProfile, ...
#include "include/filefuncs.h"         // for LogError, FileExists, sw_message
#include "include/generic.h"           // for Bool, LOGERROR, swFALSE, isnull
#include "include/myMemory.h"          // for Mem_Malloc, Str_Dup, sw_memcc...
#include "include/SW_Control.h"        // for SW_CTL_stop_requested
#include "include/SW_datastructs.h"    // for LOG_INFO, eSW_InWeather, eSW_...
#include "include/SW_Defines.h"        // for MAX_FILENAMESIZE, NVEGTYPES
#include "include/SW_Domain.h"         // for SW_DOM_calc_ncSuid
#include "include/SW_Files.h"          // for eNCIn
#include "include/SW_Markov.h"         // for SW2_WET_LIMIT_CM
#include "include/SW_Model.h"          // for SW_MDL_validate_spatial_info, ...
#include "include/SW_netCDF_General.h" // for SW_NC_open, SW_NC_get_var_ide...
#include "include/SW_netCDF_Output.h"  // for SW_NCOUT_calc_weeks
#include "include/SW_Output.h"         // for SW_OUT_new_year
#include "include/SW_Site.h"           // for SW_SOIL_construct
#include "include/SW_Times.h"          // for Yesterday
#include "include/SW_VegProd.h"        // for key2veg
#include "include/SW_Weather.h"        // for clear_hist_weather, SW_WTH_al...
#include "include/Times.h"             // for Time_get_lastdoy_y, timeStrin...
#include <float.h>                     // for DBL_MAX
#include <math.h>                      // for NAN, ceil, isnan
#include <stdio.h>                     // for size_t, NULL, snprintf, sscanf
#include <stdlib.h>                    // for free, strtod
#include <string.h>                    // for strcmp, strlen, strstr, memcpy

#if defined(SWUDUNITS)
#include <udunits2.h> // for cv_free, cv_convert_double
#endif

#if defined(SWMPI)
#include "include/SW_MPI.h"
#include <netcdf_par.h> // for NC_NOERR, nc_close, NC_DOUBLE
#else
#include <netcdf.h> // for NC_NOERR, nc_close, NC_DOUBLE
#endif


/* =================================================== */
/*                   Local Defines                     */
/* --------------------------------------------------- */

#define NIN_VAR_INPUTS 24

/* Maximum number of variables per input key */
#define SW_INNMAXVARS 32

/* Indices within `weathStrideInfo` for stride years, stride start, and
   stride end (last year of the weather data set) */
#define SW_INSTRIDEYR 0
#define SW_INSTRIDESTART 1
#define SW_INSTRIDEEND 2
#define SW_NSTRIDEINFO 3

/* Start of the attribute "comment" of the index variables of an index file
   that SOILWAT2 created */
#define INDEX_COMMENT_PREFIX \
    "Spatial index (base 0) between simulation domain and inputs"

/* Text attribute of the index variables of an index file that a user
   provided: the value "yes" declares a mapping that intentionally differs from
   the one that SOILWAT2 creates (a mismatch is then a warning, not an error) */
#define INDEX_CUSTOM_MAPPING_ATT "custom_mapping"

#define CACHE_VERSION_NAME "cache_version"
#define CACHE_VERSION 4

/** The tsv nc-input file must contain the following column names */
// clang-format off
static const char *const expectedColNames[] = {
    "SW2 input group",
    "SW2 variable",
    "SW2 units",
    "Do nc-input?",
    "ncFileName",
    "ncVarName",
    "ncVarUnits",
    "ncDomainType",
    "ncSiteName",
    "ncCRSName",
    "ncCRSGridMappingName",
    "ncXAxisName",
    "ncXDimName",
    "ncYAxisName",
    "ncYDimName",
    "ncZAxisName",
    "ncTAxisName",
    "ncStrideYears",
    "ncStrideStart",
    "ncStrideEnd",
    "ncStridePattern",
    "ncCalendarOverride",
    "ncVAxisName",
    "Comment"
};
// clang-format on

/** Values of the column "SW2 units" of the tsv nc-input file */
static const char *const swInVarUnits[SW_NINKEYSNC][SW_INNMAXVARS] = {
    /* inDomain */
    {"1",  // domain
     "1"}, // progress_status

    /* inSpatial */
    {"1",       // indexSpatial
     "radian",  // latitude
     "radian"}, // longitude

    /* inTopo */
    {"1",       // indexSpatial
     "m",       // elevation
     "radian",  // slope
     "radian"}, // aspect

    /* inSoil */
    {"1",        // indexSpatial
     "cm",       // layerDepth
     "cm",       // layerWidth
     "g cm-3",   // soilDensityInput
     "cm3 cm-3", // fractionVolBulk_gravel
     "g g-1",    // fractionWeightMatric_sand
     "g g-1",    // fractionWeightMatric_clay
     "g g-1",    // fractionWeightMatric_silt
     "cm3 cm-3", // fractionWeight_om
     "1",        // impermeability
     "degC",     // avgLyrTempInit
     "1",        // evap_coeff
     /* NVEGTYPES x trco: */
     "1", // transp_coeff (vegetation type 1)
     "1", // transp_coeff (vegetation type 2)
     "1", // transp_coeff (vegetation type 3)
     "1", // transp_coeff (vegetation type 4)
     "1", // transp_coeff (vegetation type 5)
     "1", // transp_coeff (vegetation type 6)
     /* SWRC_PARAM_NMAX x parameter: */
     "NA",  // swrcpMineralSoil[1]
     "NA",  // swrcpMineralSoil[2]
     "NA",  // swrcpMineralSoil[3]
     "NA",  // swrcpMineralSoil[4]
     "NA",  // swrcpMineralSoil[5]
     "NA"}, // swrcpMineralSoil[6]

    /* inSite */
    {"1",    // indexSpatial
     "degC", // Tsoil_constant
     "1",    // alpha_soil_dry
     "1",    // alpha_soil_sat
     "1"},   // paramSoilAlbedoDarkening

    /*inVeg*/
    {"1",      // indexSpatial
     "m2 m-2", // bareGround.fCover
     /* NVEGTYPES x fcover: */
     "m2 m-2", // fCover (vegetation type 1)
     "m2 m-2", // fCover (vegetation type 2)
     "m2 m-2", // fCover (vegetation type 3)
     "m2 m-2", // fCover (vegetation type 4)
     "m2 m-2", // fCover (vegetation type 5)
     "m2 m-2", // fCover (vegetation type 6)
     /* NVEGTYPES x litter: */
     "g m-2", // litter (vegetation type 1)
     "g m-2", // litter (vegetation type 2)
     "g m-2", // litter (vegetation type 3)
     "g m-2", // litter (vegetation type 4)
     "g m-2", // litter (vegetation type 5)
     "g m-2", // litter (vegetation type 6)
     /* NVEGTYPES x biomass: */
     "g m-2", // biomass (vegetation type 1)
     "g m-2", // biomass (vegetation type 2)
     "g m-2", // biomass (vegetation type 3)
     "g m-2", // biomass (vegetation type 4)
     "g m-2", // biomass (vegetation type 5)
     "g m-2", // biomass (vegetation type 6)
     /* NVEGTYPES x pct_live: */
     "1", // pct_live (vegetation type 1)
     "1", // pct_live (vegetation type 2)
     "1", // pct_live (vegetation type 3)
     "1", // pct_live (vegetation type 4)
     "1", // pct_live (vegetation type 5)
     "1", // pct_live (vegetation type 6)
     /* NVEGTYPES x LAI_conv: */
     "g m-2",  // lai_conv (vegetation type 1)
     "g m-2",  // lai_conv (vegetation type 2)
     "g m-2",  // lai_conv (vegetation type 3)
     "g m-2",  // lai_conv (vegetation type 4)
     "g m-2",  // lai_conv (vegetation type 5)
     "g m-2"}, // lai_conv (vegetation type 6)

    /* inWeather */
    {"1",      // indexSpatial
     "degC",   // temp_max
     "degC",   // temp_min
     "cm",     // ppt
     "%",      // cloudcov
     "m s-1",  // windspeed
     "m s-1",  // windspeed_east
     "m s-1",  // windspeed_north
     "%",      // r_humidity
     "%",      // rmax_humidity
     "%",      // rmin_humidity
     "g kg-1", // spec_humidity
     "degC",   // temp_dewpoint
     "kPa",    // actualVaporPressure
     "NA"},    // shortWaveRad

    /* inClimate */
    {"1",      // indexSpatial
     "%",      // cloudcov
     "m s-1",  // windspeed
     "%",      // r_humidity
     "kg m-3", // snow_density
     "1",      // n_rain_per_day
     "NA"},    // shortWaveRad

    /* inMarkov */
    {"1",      // indexSpatial
     "1",      // probWetFollowWet
     "1",      // probWetFollowDry
     "cm",     // pptAvg
     "cm",     // pptSD
     "degC",   // tmaxAvg
     "degC",   // tminAvg
     "degC^2", // tmaxVar
     "degC^2", // tmaxTminCov
     "degC^2", // tminVar
     "degC",   // CFTMaxWet
     "degC",   // CFTMaxDry
     "degC",   // CFTMinWet
     "degC"}   // CFTMinDry
};

/** Values of the column "SW2 variable" of the tsv nc-input file.
    A pattern of '<vegType>.*' (which must be repeated for each NVEGTYPES) is
    replaced with of the values of key2veg[] when used. */
static const char *const possVarNames[SW_NINKEYSNC][SW_INNMAXVARS] = {
    /* inDomain */
    {"domain", "progress_status"},

    /* inSpatial */
    {"indexSpatial", "latitude", "longitude"},

    /* inTopo */
    {"indexSpatial", "elevation", "slope", "aspect"},

    /* inSoil */
    {"indexSpatial",
     "layerDepth",
     "layerWidth",
     "soilDensityInput",
     "fractionVolBulk_gravel",
     "fractionWeightMatric_sand",
     "fractionWeightMatric_clay",
     "fractionWeightMatric_silt",
     "fractionWeight_om",
     "impermeability",
     "avgLyrTempInit",
     "evap_coeff",

     /* full name will be formed as "key2veg[NVEGTYPES].variable" */
     ".transp_coeff",
     ".transp_coeff",
     ".transp_coeff",
     ".transp_coeff",
     ".transp_coeff",
     ".transp_coeff",

     "swrcpMineralSoil[1]",
     "swrcpMineralSoil[2]",
     "swrcpMineralSoil[3]",
     "swrcpMineralSoil[4]",
     "swrcpMineralSoil[5]",
     "swrcpMineralSoil[6]"},

    /* inSite */
    {"indexSpatial",
     "Tsoil_constant",
     "alpha_soil_dry",
     "alpha_soil_sat",
     "paramSoilAlbedoDarkening"},

    /* inVeg */
    {"indexSpatial",
     "bareGround.fCover",

     /* full name will be formed as "key2veg[NVEGTYPES].variable" */
     ".fCover",
     ".fCover",
     ".fCover",
     ".fCover",
     ".fCover",
     ".fCover",
     ".litter",
     ".litter",
     ".litter",
     ".litter",
     ".litter",
     ".litter",
     ".biomass",
     ".biomass",
     ".biomass",
     ".biomass",
     ".biomass",
     ".biomass",
     ".pct_live",
     ".pct_live",
     ".pct_live",
     ".pct_live",
     ".pct_live",
     ".pct_live",
     ".lai_conv",
     ".lai_conv",
     ".lai_conv",
     ".lai_conv",
     ".lai_conv",
     ".lai_conv"},

    /* inWeather */
    {"indexSpatial",
     "temp_max",
     "temp_min",
     "ppt",
     "cloudcov",
     "windspeed",
     "windspeed_east",
     "windspeed_north",
     "r_humidity",
     "rmax_humidity",
     "rmin_humidity",
     "spec_humidity",
     "temp_dewpoint",
     "actualVaporPressure",
     "shortWaveRad"},

    /* inClimate */
    {"indexSpatial",
     "cloudcov",
     "windspeed",
     "r_humidity",
     "snow_density",
     "n_rain_per_day",
     "shortWaveRad"},

    /* inMarkov */
    {"indexSpatial",
     "probWetFollowWet",
     "probWetFollowDry",
     "pptAvg",
     "pptSD",
     "tmaxAvg",
     "tminAvg",
     "tmaxVar",
     "tmaxTminCov",
     "tminVar",
     "CFTMaxWet",
     "CFTMaxDry",
     "CFTMinWet",
     "CFTMinDry"}
};


/** @defgroup eiv Indices to netCDF input variables
The `eiv_*` provide the index to variable positions in possVarNames,
#SW_NETCDF_IN.inVarInfo and others, e.g.,
    `possVarNames[eSW_InDomain][eiv_domain]`.
However, we need to add one to correctly index #SW_NETCDF_IN.readInVars, e.g.,
    `readInVars[eSW_InDomain][eiv_domain + 1]`.
*  @{
*/
/** The index to the variable to the spatial index is 0 for each `inkey`
(exception is #eSW_InDomain which does not have an spatial index)
*/
static const int eiv_indexSpatial = 0;
/* inDomain (no indexSpatial) */
static const int eiv_domain = 0;
static const int eiv_progressStatus = 1;
/* inSpatial */
static const int eiv_latitude = 1;
static const int eiv_longitude = 2;
/* inTopo */
// static const int eiv_elevation = 1;
// static const int eiv_slope = 2;
// static const int eiv_aspect = 3;
/* inSoil */
static const int eiv_soilLayerDepth = 1;
static const int eiv_soilLayerWidth = 2;
static const int eiv_soilDensity = 3;
static const int eiv_gravel = 4;
static const int eiv_sand = 5;
static const int eiv_clay = 6;
static const int eiv_silt = 7;
static const int eiv_som = 8;
static const int eiv_impermeability = 9;
static const int eiv_avgLyrTempInit = 10;
static const int eiv_evapCoeff = 11;
static const int eiv_transpCoeff[NVEGTYPES] = {12, 13, 14, 15, 16, 17};
static const int eiv_swrcpMS[SWRC_PARAM_NMAX] = {18, 19, 20, 21, 22, 23};
/* inVeg */
static const int eiv_bareGroundfCover = 1;
static const int eiv_vegfCover[NVEGTYPES] = {2, 3, 4, 5, 6, 7};
static const int eiv_vegLitter[NVEGTYPES] = {8, 9, 10, 11, 12, 13};
static const int eiv_vegBiomass[NVEGTYPES] = {14, 15, 16, 17, 18, 19};
static const int eiv_vegPctlive[NVEGTYPES] = {20, 21, 22, 23, 24, 25};
static const int eiv_vegLAIconv[NVEGTYPES] = {26, 27, 28, 29, 30, 31};
/* inWeather */
// static const int eiv_temp_max = 1 + TEMP_MAX;
// static const int eiv_temp_min = 1 + TEMP_MIN;
static const int eiv_ppt = 1 + PPT;
// static const int eiv_cloudcov = 1 + CLOUD_COV;
// static const int eiv_windspeed = 1 + WIND_SPEED;
// static const int eiv_windspeed_east = 1 + WIND_EAST;
// static const int eiv_windspeed_north = 1 + WIND_NORTH;
// static const int eiv_r_humidity = 1 + REL_HUMID;
// static const int eiv_rmax_humidity = 1 + REL_HUMID_MAX;
// static const int eiv_rmin_humidity = 1 + REL_HUMID_MIN;
// static const int eiv_spec_humidity = 1 + SPEC_HUMID;
// static const int eiv_temp_dewpoint = 1 + TEMP_DEWPOINT;
// static const int eiv_actualVaporPressure = 1 + ACTUAL_VP;
static const int eiv_shortWaveRad = 1 + SHORT_WR;
/* inClimate */
// static const int eiv_monthlyCloudcov = 1;
// static const int eiv_monthlyWindspeed = 2;
// static const int eiv_monthlyRHumidity = 3;
// static const int eiv_monthlySnowDensity = 4;
// static const int eiv_monthlyNRainPerDay = 5;
static const int eiv_monthlyShortWaveRad = 6;
/* inSite */
// static const int eiv_tsoilConst = 1;
// static const int eiv_AlphaSoilDry = 2;
// static const int eiv_AlphaSoilSat = 3;
// static const int eiv_paramSoilAlbedoDarkening = 4;

/* inMarkov */
// static const int eiv_probWetFollowWet = 1;
// static const int eiv_probWetFollowDry = 2;
// static const int eiv_pptAvg = 3;
// static const int eiv_pptSD = 4;
// static const int eiv_weeklyTMax = 5;
// static const int eiv_weeklyTMin = 6;
// static const int eiv_dailyVarTMax = 7;
// static const int eiv_dailyCovarTMaxMin = 8;
// static const int eiv_dailyVarTMin = 9;
// static const int eiv_CFTMaxWet = 10;
// static const int eiv_CFTMaxDry = 11;
// static const int eiv_CFTMinWet = 12;
// static const int eiv_CFTMinDry = 13;
/** @} */ // end of documentation of eiv

static const int numPossVarNamesVegWithPFTAxis = 5;
static const char *const possVarNamesVegWithPFTAxis[5] = {
    "<veg>.fCover",
    "<veg>.litter",
    "<veg>.biomass",
    "<veg>.pct_live",
    "<veg>.lai_conv"
};

static const char *const possVarNamesSoilWithPFTAxis[] = {"<veg>.transp_coeff"};

/** Possible values of the column "SW2 input group" of the tsv nc-input file */
static const char *const possInKeys[] = {
    "inDomain",
    "inSpatial",
    "inTopo",
    "inSoil",
    "inSite",
    "inVeg",
    "inWeather",
    "inClimate",
    "inMarkov"
};

/** Cache file information */
static const int nCacheDims = 7;
static const int nCacheCategories = 17;
static const int eiv_max_layers = 0;
static const int eiv_max_species = 1;
static const int eiv_pft = 2;
static const int eiv_periods = 3;
static const int eiv_max_rgr = 4;
static const int eiv_vegestab_count = 5;
static const int eiv_long_dyn = 6;

static const int nCacheVarsInCats[] = {
    1,  /* SW_DOMAIN */
    1,  /* SW_MARKOV_INPUTS */
    13, /* SW_WEATHER_SIM */
    2,  /* SW_ST_SIM */
    7,  /* SW_VEGESTAB_SIM */
    44, /* SW_VEGPROD_SIM */
    9,  /* SW_SOILWAT_SIM */
    18, /* SW_WEATHER_OUTPUTS - accu */
    18, /* SW_WEATHER_OUTPUTS - oagg */
    4,  /* SW_VEGPROD_OUTPUTS - accu */
    4,  /* SW_VEGPROD_OUTPUTS - oagg */
    3,  /* SW_VEGPROD_OUTPUTS via VegTypeOut - accu */
    3,  /* SW_VEGPROD_OUTPUTS via VegTypeOut - oagg */
    53, /* SW_SOILWAT_OUTPUTS - accu */
    53, /* SW_SOILWAT_OUTPUTS - oagg */
    1,  /* SW_VEGESTAB_OUTPUTS - accu */
    1   /* SW_VEGESTAB_OUTPUTS - oagg */
};

/** Number of settings of a previous run we will write into
    the cache file */
static const int nSetCacheVars = 6;

/** Index of the last sampled spin-up year in cacheSetVarNames[] (known only
    after spin-up, i.e., written again with the cached values) */
static const int cacheSetVarSpinupLastYr = 5;

static const char *const cacheVarNames[][53] = {
    /* SW_DOMAIN */
    {CACHE_DAY},

    /* SW_MARKOV_INPUTS */
    {"eoy_rng_state"},

    /* SW_WEATHER_SIM */
    {"eoy_temp_max",
     "eoy_temp_min",
     "eoy_ppt",
     "eoy_cloudCover",
     "eoy_windSpeed",
     "eoy_relHumidity",
     "eoy_shortWaveRad",
     "eoy_actualVaporPressure",
     "surfaceAvg",
     "surfaceMax",
     "surfaceMin",
     "temp_snow",
     "snow_age"},

    /* SW_ST_SIM */
    {"oldavgLyrTempR", "delta_time"},

    /* SW_VEGESTAB_SIM */
    {"estab_doy",
     "germ_days",
     "drydays_postgerm",
     "wetdays_for_germ",
     "wetdays_for_estab",
     "germd",
     "no_estab"},

    /* SW_VEGPROD_SIM */
    {"annTemp",
     "annTempPrecipCorr",
     "annIsotherm",
     "annWaterDef",
     "annPrecip",
     "annSeasonPrecip",
     "annPrecipDriestMon",
     "annWetDegDays",
     "annTempWarmestMon",
     "annTempColdestMon",
     "annPrecipWettestMon",
     "annTempLongAvg",
     "annTempPrecipLongAvg",
     "annIsothermLongAvg",
     "annWaterDefLongAvg",
     "annSeasonPrecipLongAvg",
     "annPrecipDriestMonLongAvg",
     "annWetDegDaysLongAvg",
     "annTempWarmestMonLongAvg",
     "annTempColdestMonLongAvg",
     "annPrecipWettestMonLongAvg",
     "annPrecipLongAvg",
     "annIsothermShortAvg",
     "annTempPrecipShortAvg",
     "annSeasonPrecipShortAvg",
     "annPrecipShortAvg",
     "annWetDegDaysShortAvg",
     "annWaterDefShortAvg",
     "annPrecipDriestMonShortAvg",
     "anomIsotherm",
     "anomTempPrecipCorr",
     "anomWaterDef",
     "rateAnomSeasonPrecip",
     "rateAnomPrecip",
     "rateAnomWetDegDays",
     "rateAnomWaterDef",
     "rateAnomPrecipDriestMon",
     "treenl_fcover",
     "treebl_fcover",
     "shrub_fcover",
     "forbs_fcover",
     "grass3_fcover",
     "grass4_fcover",
     "bare_fcover"},

    /* SW_SOILWAT_SIM */
    {"swcBulkYest",  /* "Yesterday" value */
     "snowpackYest", /* "Yesterday" value */
     "drain",
     "avgLyrTemp",
     "lyrFrozen",
     "veg_int_storage",
     "litter_int_storage",
     "standingWaterYest", /* standingWater's "Yesterday" value */
     "soiltempError"},

    /* SW_WEATHER_OUTPUTS - accu */
    {"temp_max_accu",
     "temp_min_accu",
     "temp_avg_accu",
     "ppt_accu",
     "rain_accu",
     "snow_accu",
     "snowmelt_accu",
     "snowloss_accu",
     "snowRunoff_accu",
     "surfaceRunoff_accu",
     "surfaceRunon_accu",
     "soil_inf_accu",
     "et_accu_weath",
     "aet_accu_weath",
     "pet_accu_weath",
     "surfaceAvg_accu",
     "surfaceMax_accu",
     "surfaceMin_accu"},

    /* SW_WEATHER_OUTPUTS - oagg */
    {"temp_max_oagg",
     "temp_min_oagg",
     "temp_avg_oagg",
     "ppt_oagg",
     "rain_oagg",
     "snow_oagg",
     "snowmelt_oagg",
     "snowloss_oagg",
     "snowRunoff_oagg",
     "surfaceRunoff_oagg",
     "surfaceRunon_oagg",
     "soil_inf_oagg",
     "et_oagg_weath",
     "aet_oagg_weath",
     "pet_oagg_weath",
     "surfaceAvg_oagg",
     "surfaceMax_oagg",
     "surfaceMin_oagg"},

    /* SW_VEGPROD_OUTPUTS - accu */
    {"biomass_total_accu", "biolive_total_accu", "litter_total_accu", "LAI_accu"
    },

    /* SW_VEGPROD_OUTPUTS - oagg */
    {"biomass_total_oagg", "biolive_total_oagg", "litter_total_oagg", "LAI_oagg"
    },

    /* SW_VEGPROD_OUTPUTS via VegTypeOut - accu */
    {"biomass_inveg_accu", "biolive_inveg_accu", "litter_inveg_accu"},

    /* SW_VEGPROD_OUTPUTS via VegTypeOut - oagg */
    {"biomass_inveg_oagg", "biolive_inveg_oagg", "litter_inveg_oagg"},

    /* SW_SOILWAT_OUTPUTS - accu */
    {"wetdays_accu",
     "vwcBulk_accu",
     "vwcMatric_accu",
     "swcBulk_accu",
     "swpMatric_accu",
     "swaBulk_accu",
     "SWA_VegType_accu",
     "swaMatric_accu",
     "transp_total_accu",
     "transp_accu",
     "evap_baresoil_accu",
     "lyrdrain_accu",
     "hydred_total_accu",
     "hydred_accu",
     "surfaceWater_accu",
     "surfaceWater_evap_accu",
     "total_evap_accu",
     "evap_veg_accu",
     "litter_evap_accu",
     "total_int_accu",
     "int_veg_accu",
     "litter_int_accu",
     "snowpack_accu",
     "snowdepth_accu",
     "et_accu_sw",
     "aet_accu_sw",
     "tran_accu",
     "esoil_accu",
     "ecnw_accu",
     "esurf_accu",
     "esnow_accu",
     "pet_accu_sw",
     "H_oh_accu",
     "H_ot_accu",
     "H_gh_accu",
     "H_gt_accu",
     "deep_accu",
     "avgLyrTemp_accu",
     "lyrFrozen_accu",
     "minLyrTemperature_accu",
     "maxLyrTemperature_accu",
     "cwd_accu",
     "ddd5C0SWE30bar000to100cm_accu",
     "wdd5C0SWE15bar000to100cm_accu",
     "ddd5C30bar000to100cm_accu",
     "wdd5C15bar000to100cm_accu",
     "wet15bar000to100cm_accu",
     "swa30bar000to020cm_accu",
     "swa30bar020to060cm_accu",
     "swa30bar060toMAXcm_accu",
     "swa30bar000to100cm_accu",
     "swa39bar000to100cm_accu",
     "surfaceAlbedo_accu"},

    /* SW_SOILWAT_OUTPUTS - oagg */
    {"wetdays_oagg",
     "vwcBulk_oagg",
     "vwcMatric_oagg",
     "swcBulk_oagg",
     "swpMatric_oagg",
     "swaBulk_oagg",
     "SWA_VegType_oagg",
     "swaMatric_oagg",
     "transp_total_oagg",
     "transp_oagg",
     "evap_baresoil_oagg",
     "lyrdrain_oagg",
     "hydred_total_oagg",
     "hydred_oagg",
     "surfaceWater_oagg",
     "surfaceWater_evap_oagg",
     "total_evap_oagg",
     "evap_veg_oagg",
     "litter_evap_oagg",
     "total_int_oagg",
     "int_veg_oagg",
     "litter_int_oagg",
     "snowpack_oagg",
     "snowdepth_oagg",
     "et_oagg_sw",
     "aet_oagg_sw",
     "tran_oagg",
     "esoil_oagg",
     "ecnw_oagg",
     "esurf_oagg",
     "esnow_oagg",
     "pet_oagg_sw",
     "H_oh_oagg",
     "H_ot_oagg",
     "H_gh_oagg",
     "H_gt_oagg",
     "deep_oagg",
     "avgLyrTemp_oagg",
     "lyrFrozen_oagg",
     "minLyrTemperature_oagg",
     "maxLyrTemperature_oagg",
     "cwd_oagg",
     "ddd5C0SWE30bar000to100cm_oagg",
     "wdd5C0SWE15bar000to100cm_oagg",
     "ddd5C30bar000to100cm_oagg",
     "wdd5C15bar000to100cm_oagg",
     "wet15bar000to100cm_oagg",
     "swa30bar000to020cm_oagg",
     "swa30bar020to060cm_oagg",
     "swa30bar060toMAXcm_oagg",
     "swa30bar000to100cm_oagg",
     "swa39bar000to100cm_oagg",
     "surfaceAlbedo_oagg"},

    /* SW_VEGESTAB_OUTPUTS - accu */
    {"days_accu"},

    /* SW_VEGESTAB_OUTPUTS - oagg */
    {"days_oagg"}
};

static const char *const cacheSetVarNames[] = {
    "prevStartYear",
    "prevEndYear",
    "prevStartDay",
    "prevEndDay",
    "prevFirstSimDay",
    "prevSpinupLastYear"
};

static const int cacheVarTypes[][53] = {
    /* SW_DOMAIN */
    {NC_UINT},

    /* SW_MARKOV_INPUTS */
    {NC_UINT64},

    /* SW_WEATHER_SIM */
    {NC_DOUBLE,
     NC_DOUBLE,
     NC_DOUBLE,
     NC_DOUBLE,
     NC_DOUBLE,
     NC_DOUBLE,
     NC_DOUBLE,
     NC_DOUBLE,
     NC_DOUBLE,
     NC_DOUBLE,
     NC_DOUBLE,
     NC_DOUBLE,
     NC_DOUBLE},

    /* SW_ST_SIM */
    {NC_DOUBLE, NC_DOUBLE},

    /* SW_VEGESTAB_SIM via SW_VEGESTAB_INFO_SIM */
    {NC_UINT, NC_UINT, NC_UINT, NC_UINT, NC_UINT, NC_INT, NC_INT},

    /* SW_VEGPROD_SIM */
    {NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE,
     NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE,
     NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE,
     NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE,
     NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE,
     NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE,
     NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE,
     NC_DOUBLE, NC_DOUBLE},

    /* SW_SOILWAT_SIM */
    {NC_DOUBLE,
     NC_DOUBLE,
     NC_DOUBLE,
     NC_DOUBLE,
     NC_DOUBLE,
     NC_DOUBLE,
     NC_DOUBLE,
     NC_DOUBLE,
     NC_INT},

    /* SW_WEATHER_OUTPUTS - accu */
    {NC_DOUBLE,
     NC_DOUBLE,
     NC_DOUBLE,
     NC_DOUBLE,
     NC_DOUBLE,
     NC_DOUBLE,
     NC_DOUBLE,
     NC_DOUBLE,
     NC_DOUBLE,
     NC_DOUBLE,
     NC_DOUBLE,
     NC_DOUBLE,
     NC_DOUBLE,
     NC_DOUBLE,
     NC_DOUBLE,
     NC_DOUBLE,
     NC_DOUBLE,
     NC_DOUBLE},

    /* SW_WEATHER_OUTPUTS - oagg */
    {NC_DOUBLE,
     NC_DOUBLE,
     NC_DOUBLE,
     NC_DOUBLE,
     NC_DOUBLE,
     NC_DOUBLE,
     NC_DOUBLE,
     NC_DOUBLE,
     NC_DOUBLE,
     NC_DOUBLE,
     NC_DOUBLE,
     NC_DOUBLE,
     NC_DOUBLE,
     NC_DOUBLE,
     NC_DOUBLE,
     NC_DOUBLE,
     NC_DOUBLE,
     NC_DOUBLE},

    /* SW_VEGPROD_OUTPUTS - accu */
    {NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE},

    /* SW_VEGPROD_OUTPUTS - oagg */
    {NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE},

    /* SW_VEGPROD_OUTPUTS via VegTypeOut - accu */
    {NC_DOUBLE, NC_DOUBLE, NC_DOUBLE},

    /* SW_VEGPROD_OUTPUTS via VegTypeOut - oagg */
    {NC_DOUBLE, NC_DOUBLE, NC_DOUBLE},

    /* SW_SOILWAT_OUTPUTS - accu */
    {NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE,
     NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE,
     NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE,
     NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE,
     NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE,
     NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE,
     NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE,
     NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE,
     NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE},

    /* SW_SOILWAT_OUTPUTS - oagg */
    {NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE,
     NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE,
     NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE,
     NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE,
     NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE,
     NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE,
     NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE,
     NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE,
     NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE, NC_DOUBLE},

    /* SW_VEGESTAB_OUTPUTS - accu */
    {NC_UINT},

    /* SW_VEGESTAB_OUTPUTS - oagg */
    {NC_UINT}
};

static const int cacheSetVarTypes[] = {
    NC_UINT, NC_UINT, NC_UINT, NC_UINT, NC_UINT, NC_UINT
};

static const char *const cacheDimNames[] = {
    "max_layers",
    "max_species",
    "pft",
    "out_periods",
    "max_st_rgr",
    "vegestab_count",
    "long_dyn"
};

/* A list of dimensions for cache variables -
   -1 signifies the end of the list for the variable,
   if the only index is -1, it's a single value per
   site; SW_DOMAIN is a single value for the entire
   simulation domain, not per site */
static const int cacheVarDims[][53][4] = {
    /* SW_DOMAIN */
    {{-1}},

    /* SW_MARKOV_INPUTS */
    {{-1}},

    /* SW_WEATHER_SIM */
    {{-1},
     {-1},
     {-1},
     {-1},
     {-1},
     {-1},
     {-1},
     {-1},
     {-1},
     {-1},
     {-1},
     {-1},
     {-1}},

    /* SW_ST_SIM */
    {{eiv_max_rgr, -1}, {-1}},

    /* SW_VEGESTAB_SIM */
    {{eiv_max_species, -1},
     {eiv_max_species, -1},
     {eiv_max_species, -1},
     {eiv_max_species, -1},
     {eiv_max_species, -1},
     {eiv_max_species, -1},
     {eiv_max_species, -1}},

    /* SW_VEGPROD_SIM */
    {{eiv_long_dyn, -1},
     {eiv_long_dyn, -1},
     {eiv_long_dyn, -1},
     {eiv_long_dyn, -1},
     {eiv_long_dyn, -1},
     {eiv_long_dyn, -1},
     {eiv_long_dyn, -1},
     {eiv_long_dyn, -1},
     {eiv_long_dyn, -1},
     {eiv_long_dyn, -1},
     {eiv_long_dyn, -1},
     {-1},
     {-1},
     {-1},
     {-1},
     {-1},
     {-1},
     {-1},
     {-1},
     {-1},
     {-1},
     {-1},
     {-1},
     {-1},
     {-1},
     {-1},
     {-1},
     {-1},
     {-1},
     {-1},
     {-1},
     {-1},
     {-1},
     {-1},
     {-1},
     {-1},
     {-1},
     {-1},
     {-1},
     {-1},
     {-1},
     {-1},
     {-1},
     {-1}},

    /* SW_SOILWAT_SIM */
    {{eiv_max_layers, -1},
     {-1},
     {eiv_max_layers, -1},
     {eiv_max_layers, -1},
     {eiv_max_layers, -1},
     {eiv_pft, -1},
     {-1},
     {-1},
     {-1}},

    /* SW_WEATHER_OUTPUTS - accu */
    {{eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1}},

    /* SW_WEATHER_OUTPUTS - oagg */
    {{eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1}},

    /* SW_VEGPROD_OUTPUTS - accu */
    {{eiv_periods, -1}, {eiv_periods, -1}, {eiv_periods, -1}, {eiv_periods, -1}
    },

    /* SW_VEGPROD_OUTPUTS - oagg */
    {{eiv_periods, -1}, {eiv_periods, -1}, {eiv_periods, -1}, {eiv_periods, -1}
    },

    /* SW_VEGPROD_OUTPUTS via VegTypeOut - accu */
    {{eiv_periods, eiv_pft, -1},
     {eiv_periods, eiv_pft, -1},
     {eiv_periods, eiv_pft, -1}},

    /* SW_VEGPROD_OUTPUTS via VegTypeOut - oagg */
    {{eiv_periods, eiv_pft, -1},
     {eiv_periods, eiv_pft, -1},
     {eiv_periods, eiv_pft, -1}},

    /* SW_SOILWAT_OUTPUTS - accu */
    {{eiv_periods, eiv_max_layers, -1},
     {eiv_periods, eiv_max_layers, -1},
     {eiv_periods, eiv_max_layers, -1},
     {eiv_periods, eiv_max_layers, -1},
     {eiv_periods, eiv_max_layers, -1},
     {eiv_periods, eiv_max_layers, -1},
     {eiv_periods, eiv_max_layers, eiv_pft, -1},
     {eiv_periods, eiv_max_layers, -1},
     {eiv_periods, eiv_max_layers, -1},
     {eiv_periods, eiv_max_layers, eiv_pft, -1},
     {eiv_periods, eiv_max_layers, -1},
     {eiv_periods, eiv_max_layers, -1},
     {eiv_periods, eiv_max_layers, -1},
     {eiv_periods, eiv_pft, eiv_max_layers, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, eiv_pft, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, eiv_pft, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, eiv_max_layers, -1},
     {eiv_periods, eiv_max_layers, -1},
     {eiv_periods, eiv_max_layers, -1},
     {eiv_periods, eiv_max_layers, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1}},

    /* SW_SOILWAT_OUTPUTS - oagg */
    {{eiv_periods, eiv_max_layers, -1},
     {eiv_periods, eiv_max_layers, -1},
     {eiv_periods, eiv_max_layers, -1},
     {eiv_periods, eiv_max_layers, -1},
     {eiv_periods, eiv_max_layers, -1},
     {eiv_periods, eiv_max_layers, -1},
     {eiv_periods, eiv_max_layers, eiv_pft, -1},
     {eiv_periods, eiv_max_layers, -1},
     {eiv_periods, eiv_max_layers, -1},
     {eiv_periods, eiv_max_layers, eiv_pft, -1},
     {eiv_periods, eiv_max_layers, -1},
     {eiv_periods, eiv_max_layers, -1},
     {eiv_periods, eiv_max_layers, -1},
     {eiv_periods, eiv_pft, eiv_max_layers, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, eiv_pft, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, eiv_pft, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, eiv_max_layers, -1},
     {eiv_periods, eiv_max_layers, -1},
     {eiv_periods, eiv_max_layers, -1},
     {eiv_periods, eiv_max_layers, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1},
     {eiv_periods, -1}},

    /* SW_VEGESTAB_OUTPUTS - accu */
    {{eiv_periods, eiv_vegestab_count, -1}},

    /* SW_VEGESTAB_OUTPUTS - oagg */
    {{eiv_periods, eiv_vegestab_count, -1}}
};

static const size_t cacheDimSizes[] = {
    (size_t) MAX_LAYERS,
    (size_t) MAX_NSPECIES,
    (size_t) NVEGTYPES,
    (size_t) SW_OUTNPERIODS,
    (size_t) MAX_ST_RGR,
    (size_t) 0, /* Fill at runtime - vegetation establishment count */
    (size_t) 0  /* Fill at runtime - long dynamic years */
};

/* =================================================== */
/*             Local Function Definitions              */
/* --------------------------------------------------- */

/**
@brief Number of years of the annual vegetation history that are
stored in the cache file (size of the cache dimension "long_dyn")

The cache holds the annual history from the oldest year of the long-term
moving window (`longIndex`) up to and including the most recent year
with calculated values; this requires one year more than the length of
the long-term moving window.

@param[in] nYearsDynamicLong Number of years over which long-term vegetation
predictors are summarized

@return Number of years of the annual vegetation history in the cache
*/
static size_t n_cache_dyn_years(TimeInt nYearsDynamicLong) {
    return (size_t) nYearsDynamicLong + 1;
}

/**
@brief Check if a variable of category `SW_VEGPROD_SIM` is stored in the
cache file

All variables of the category are cached with dynamic vegetation
(`veg_method` 2); with only a dynamic lower boundary of soil temperature
(`methodMaxDepthSoilTemperature` 1), the annual mean air temperature history
(`annTemp`) and its long-term mean (`annTempLongAvg`) are cached, i.e., the
values that `update_veg_yearly()` uses and updates in that case.

The variables are identified by their names in `cacheVarNames[][]`
(not by their positions), so that the selection does not depend on the
order of the variables within the category.

@param[in] varName Name of the cache variable (see `cacheVarNames[][]`)
@param[in] dynVegProd Flag if vegetation is estimated dynamically
@param[in] maxDepthTemp Flag if the lower boundary of soil temperature is
    the long-term mean air temperature

@return swTRUE if the variable is cached, swFALSE otherwise
*/
static Bool cache_vegprodsim_var_selected(
    const char *varName, Bool dynVegProd, Bool maxDepthTemp
) {
    if (dynVegProd) {
        return swTRUE;
    }

    return (Bool) (maxDepthTemp && (strcmp(varName, "annTemp") == 0 ||
                                    strcmp(varName, "annTempLongAvg") == 0));
}

/**
@brief Reset values of inactive sites in an array before use to fill
values of the same type for netCDFs, i.e., NC_FILL_DOUBLE, NC_FILL_UINT,
NC_FILL_INT

@param[in] nTotalSites Total number of sites in the subdomain
@param[in] nActiveSites Total number of active sites in subdomain
@param[in] nElem Maximum number of elements to reset in a site
@param[in] varType Type of the value that is being filled
@param[in] actSiteIdx Active site index within the subdomain
@param[out] values Array to be filled with the determined values
*/
static void reset_temp_vals(
    size_t nTotalSites,
    size_t nActiveSites,
    size_t nElem,
    int varType,
    const size_t *actSiteIdx,
    void *values
) {
    int *intVals = NULL;
    double *doubleVals = NULL;
    IntU *intUVals = NULL;
    size_t elem;
    size_t site = 0;
    size_t siteIndex = 0;
    size_t elemIndex;

    switch (varType) {
    case NC_INT:
        intVals = (int *) values;
        break;
    case NC_DOUBLE:
        doubleVals = (double *) values;
        break;
    default: /* NC_UINT */
        intUVals = (IntU *) values;
        break;
    }

    while (site < nTotalSites) {
        if (siteIndex >= nActiveSites || site != actSiteIdx[siteIndex]) {
            for (elem = 0; elem < nElem; elem++) {
                elemIndex = nElem * site + elem;

                switch (varType) {
                case NC_INT:
                    intVals[elemIndex] = NC_FILL_INT;
                    break;
                case NC_DOUBLE:
                    // NOLINTNEXTLINE(clang-analyzer-core.NullDereference)
                    doubleVals[elemIndex] = NC_FILL_DOUBLE;
                    break;
                case NC_UINT64:
                    // NOLINTNEXTLINE(clang-analyzer-core.NullDereference)
                    ((uint64_t *) values)[elemIndex] = NC_FILL_UINT64;
                    break;
                default: /* NC_UINT */
                    intUVals[elemIndex] = NC_FILL_UINT;
                    break;
                }
            }
        } else {
            siteIndex++;
        }

        site++;
    }
}

/**
@brief Allocate or deallocate temporary storage for rearranging
cache values

@param[in] allocate A flag specifying if the arrays should be allocated
(swTRUE) or deallocated (swFALSE)
@param[in] nIntElem Number of integer elements to allocate for
@param[in] nDoubleElem Number of double elements to allocate for
@param[in] nIntUElem Number of unsigned integer elements to allocate for
@param[in] intU64Elem Number of unsigned 64-bit integer elements to allocate for
@param[out] tempInt Resulting allocated array to store integer values
@param[out] tempDouble Resulting allocated array to store double values
@param[out] tempIntU Resulting allocated array to store unsigned integer values
@param[out] tempIntU64 Resulting allocated array to store unsigned 64-bit
integer values
@param[out] LogInfoHolds information on warnings and errors
*/
static void handle_temp_cache_mem(
    Bool allocate,
    size_t nIntElem,
    size_t nDoubleElem,
    size_t nIntUElem,
    size_t intU64Elem,
    int **tempInt,
    double **tempDouble,
    IntU **tempIntU,
    uint64_t **tempIntU64,
    LOG_INFO *LogInfo
) {
    if (allocate) {
        *tempInt = (int *) Mem_Calloc(
            nIntElem, sizeof(int), "handle_temp_cache_mem", LogInfo
        );
        checkReturn(LogInfo->stopRun);

        *tempDouble = (double *) Mem_Calloc(
            nDoubleElem, sizeof(double), "handle_temp_cache_mem", LogInfo
        );
        checkReturn(LogInfo->stopRun);

        *tempIntU = (IntU *) Mem_Calloc(
            nIntUElem, sizeof(IntU), "handle_temp_cache_mem", LogInfo
        );
        checkReturn(LogInfo->stopRun);

        *tempIntU64 = (uint64_t *) Mem_Calloc(
            intU64Elem, sizeof(uint64_t), "handle_temp_cache_mem", LogInfo
        );
    } else {
        if (!isnull(*tempInt)) {
            free((void *) *tempInt);
        }

        if (!isnull(*tempDouble)) {
            free((void *) *tempDouble);
        }

        if (!isnull(*tempIntU)) {
            free((void *) *tempIntU);
        }

        if (!isnull(*tempIntU64)) {
            free((void *) *tempIntU64);
        }
    }
}

/**
@brief Find the biggest cache variable size we may need to write out
for each possible type - double, unsigned integer, and integer

@param[in] vegEstabCount Number of vegetation establishment species
@param[in] nYearsDynamicLong Number of years over which long-term vegetation
predictors are summarized
@param[in] nSitesInSubDom Number of sites with the process' domain, both
active and inactive
@param[out] largestIntSize Largest cache variable size (element-wise) of
type integer
@param[out] largestDoubleSize Largest cache variable size (element-wise) of
type double
@param[out] largestIntUSize Largest cache variable size (element-wise) of
type unsigned integer
@param[out] largestIntU64Size Largest cache variable size (element-wise) of
type unsigned 64-bit integer
*/
static void find_largest_type_size(
    IntU vegEstabCount,
    TimeInt nYearsDynamicLong,
    size_t nSitesInSubDom,
    size_t *largestIntSize,
    size_t *largestDoubleSize,
    size_t *largestIntUSize,
    size_t *largestIntU64Size
) {
    int cacheCat;
    int nCacheVars;
    int cacheVar;
    int cacheDim;
    int varType;
    int dimIndex;

    size_t currentSize;
    size_t *destSize;
    size_t dimSize;

    for (cacheCat = 0; cacheCat < nCacheCategories; cacheCat++) {
        nCacheVars = nCacheVarsInCats[cacheCat];
        for (cacheVar = 0; cacheVar < nCacheVars; cacheVar++) {
            currentSize = 1;
            cacheDim = 0;
            varType = cacheVarTypes[cacheCat][cacheVar];

            while (cacheVarDims[cacheCat][cacheVar][cacheDim] > -1) {
                dimIndex = cacheVarDims[cacheCat][cacheVar][cacheDim];
                dimSize = cacheDimSizes[dimIndex];

                if (dimSize == 0) {
                    // Set at runtime: eiv_vegestab_count or eiv_long_dyn
                    dimSize = (dimIndex == eiv_vegestab_count) ?
                                  vegEstabCount :
                                  n_cache_dyn_years(nYearsDynamicLong);
                }

                currentSize *= dimSize;

                cacheDim++;
            }

            switch (varType) {
            case NC_INT:
                destSize = largestIntSize;
                break;
            case NC_DOUBLE:
                destSize = largestDoubleSize;
                break;
            case NC_UINT64:
                destSize = largestIntU64Size;
                break;
            default: /* NC_UINT */
                destSize = largestIntUSize;
                break;
            }
            if (currentSize > *destSize) {
                *destSize = currentSize;
            }
        }
    }

    *largestIntSize *= nSitesInSubDom;
    *largestDoubleSize *= nSitesInSubDom;
    *largestIntUSize *= nSitesInSubDom;
    *largestIntU64Size *= nSitesInSubDom;
}

/**
@brief Helper function to `SW_NCIN_handle_cache_vals()` to set each variable
dimension size to read or write to file

@param[in] startNumDims The starting index of dimensions for the variable
@param[in] cacheCat Cache variable category index getting rearranged
@param[in] cacheVar Cache variable index getting rearranged
@param[in] nYearsDynamicLong Number of years over which long-term vegetation
predictors are summarized
@param[in] vegEstabCount Number of vegetation establishment species in
simulation
@param[out] hasPd A flag to indicate if the variable has the output periods
dimension
@param[out] numElem The total number of elements for the variable
@param[out] count An array to be filled with the size of each dimension for the
variable
*/
static void set_cache_count(
    int startNumDims,
    int cacheCat,
    int cacheVar,
    IntU vegEstabCount,
    TimeInt nYearsDynamicLong,
    Bool *hasPd,
    size_t *numElem,
    size_t count[]
) {
    int globalIndex = 0;
    int dimIndex;
    size_t dimSize;

    while (cacheVarDims[cacheCat][cacheVar][globalIndex] > -1) {
        dimIndex = cacheVarDims[cacheCat][cacheVar][globalIndex];

        dimSize = cacheDimSizes[dimIndex];
        if (dimSize == 0) {
            // Set at runtime: eiv_vegestab_count or eiv_long_dyn
            dimSize = (dimIndex == eiv_vegestab_count) ?
                          vegEstabCount :
                          n_cache_dyn_years(nYearsDynamicLong);
        }

        *numElem *= (dimIndex != eiv_periods) ? dimSize : 1;
        *hasPd = (Bool) (*hasPd || dimIndex == eiv_periods);

        count[startNumDims] = dimSize;

        globalIndex++;
        startNumDims++;
    }
}

/**
@brief Arrange cache values such that we can write out all
values at once, rather than one site at a time

Organize the data in the format of
[site 0, val 0], [site 0, val 1], ..., [site 1, val 0]

@param[in] storeInput A flag that specifies if the values we are
reorganizing is arrays to SW_RUN (read values, swFALSE) or SW_RUN to arrays
(outputting values, swTRUE)
@param[in] SW_Runs A list of n active sites of comprehensive structs
of type SW_RUN containing all information in the simulation
@param[in] siteLogs A list of LOG_INFO of size [n active sites] that will
be returned with any site-specific errors/warnings
@param[in] cacheCat Cache variable category index getting rearranged
@param[in] cacheVar Cache variable index getting rearranged
@param[in] finishedYear A flag to indicate if the year has finished in it's
entirety, meaning we can use the last year's rng state rather than "two" years
ago
@param[in] vegReadWrite Index of the first element of the annual vegetation
history that is written to/read from the cache file
(see `n_cache_dyn_years()` for the number of elements)
@param[in] nYearsDynHist Number of elements of the annual vegetation
history arrays, i.e., number of spinup and simulation years
@param[in] nActiveSites Number of active sites the process controls
and the side of "SW_Runs"
@param[in] nTotalSites Total number of sites in the assigned subdomain
@param[in] actSiteIdx Active site index within the subdomain
@param[out] tempDoubles Temporary storage for doubles to be arranged in
@param[out] tempUInts Temporary storage for unsigned integers to be arranged in
@param[out] tempInts Temporary storage for integers to be arranged in
@param[out] tempIntU64 Temporary storage for unsigned 64-bit integers to be
arranged in
*/
static void rearrange_cache_values(
    Bool storeOutput,
    SW_RUN *SW_Runs,
    LOG_INFO *siteLogs,
    int cacheCat,
    int cacheVar,
    Bool finishedYear,
    TimeInt vegReadWrite,
    size_t nYearsDynHist,
    size_t nActiveSites,
    size_t nTotalSites,
    size_t *actSiteIdx,
    OutPeriod nPds,
    size_t numElem,
    double *tempDoubles,
    IntU *tempUInts,
    int *tempInts,
    uint64_t *tempIntU64
) {
    const int varType = cacheVarTypes[cacheCat][cacheVar];
    const Bool vegEstabCat = (Bool) (cacheCat == nCacheCategories - 2 ||
                                     cacheCat == nCacheCategories - 1);
    const int mkvRngState = (finishedYear || !storeOutput) ? 1 : 0;
    const Bool isDynHist =
        (Bool) (cacheVarDims[cacheCat][cacheVar][0] == eiv_long_dyn);

    size_t startIndex;
    size_t site;
    OutPeriod pd;
    size_t elem;
    size_t resIdx;
    void *writePtr = NULL;
    Bool indLargerThanNLongDyn;
    Bool elemFilled;

    if (storeOutput) {
        switch (varType) {
        case NC_INT:
            writePtr = (void *) tempInts;
            break;
        case NC_DOUBLE:
            writePtr = (void *) tempDoubles;
            break;
        case NC_UINT64:
            writePtr = (void *) tempIntU64;
            break;
        default: /* NC_UINT */
            writePtr = (void *) tempUInts;
            break;
        }
        reset_temp_vals(
            nTotalSites, nActiveSites, numElem, varType, actSiteIdx, writePtr
        );
    }

    for (site = 0; site < nActiveSites; site++) {
        if (siteLogs[site].stopRun) {
            continue;
        }

        for (pd = eSW_Day; pd < nPds; pd++) {
            if (vegEstabCat && pd == eSW_Day) {
                pd = eSW_Year;
            }

            void *vars[][53] = {
                /* SW_DOMAIN */
                {NULL}, /* Handled outside of the function */

                /* SW_MARKOV_INPUTS */
                {(void *) &SW_Runs[site].MarkovIn.eoy_rng_state[mkvRngState]},

                /* SW_WEATHER_SIM */
                {(void *) &SW_Runs[site].WeatherSim.eoy_temp_max,
                 (void *) &SW_Runs[site].WeatherSim.eoy_temp_min,
                 (void *) &SW_Runs[site].WeatherSim.eoy_ppt,
                 (void *) &SW_Runs[site].WeatherSim.eoy_cloudCover,
                 (void *) &SW_Runs[site].WeatherSim.eoy_windSpeed,
                 (void *) &SW_Runs[site].WeatherSim.eoy_relHumidity,
                 (void *) &SW_Runs[site].WeatherSim.eoy_shortWaveRad,
                 (void *) &SW_Runs[site].WeatherSim.eoy_actualVaporPressure,
                 (void *) &SW_Runs[site].WeatherSim.surfaceAvg,
                 (void *) &SW_Runs[site].WeatherSim.surfaceMax,
                 (void *) &SW_Runs[site].WeatherSim.surfaceMin,
                 (void *) &SW_Runs[site].WeatherSim.temp_snow,
                 (void *) &SW_Runs[site].WeatherSim.snow_age},

                /* SW_ST_SIM */
                {(void *) &SW_Runs[site].StRegSimVals.oldavgLyrTempR,
                 (void *) &SW_Runs[site].StRegSimVals.delta_time},

                /* SW_VEGESTAB_SIM */
                {(void *) SW_Runs[site].VegEstabSim.parms.estab_doy,
                 (void *) SW_Runs[site].VegEstabSim.parms.germ_days,
                 (void *) SW_Runs[site].VegEstabSim.parms.drydays_postgerm,
                 (void *) SW_Runs[site].VegEstabSim.parms.wetdays_for_germ,
                 (void *) SW_Runs[site].VegEstabSim.parms.wetdays_for_estab,
                 (void *) SW_Runs[site].VegEstabSim.parms.germd,
                 (void *) SW_Runs[site].VegEstabSim.parms.no_estab},

                /* SW_VEGPROD_SIM */
                {(void *) &SW_Runs[site].VegProdSim.annTemp[vegReadWrite],
                 (void *) &SW_Runs[site]
                     .VegProdSim.annTempPrecipCorr[vegReadWrite],
                 (void *) &SW_Runs[site].VegProdSim.annIsotherm[vegReadWrite],
                 (void *) &SW_Runs[site].VegProdSim.annWaterDef[vegReadWrite],
                 (void *) &SW_Runs[site].VegProdSim.annPrecip[vegReadWrite],
                 (void *) &SW_Runs[site]
                     .VegProdSim.annSeasonPrecip[vegReadWrite],
                 (void *) &SW_Runs[site]
                     .VegProdSim.annPrecipDriestMon[vegReadWrite],
                 (void *) &SW_Runs[site].VegProdSim.annWetDegDays[vegReadWrite],
                 (void *) &SW_Runs[site]
                     .VegProdSim.annTempWarmestMon[vegReadWrite],
                 (void *) &SW_Runs[site]
                     .VegProdSim.annTempColdestMon[vegReadWrite],
                 (void *) &SW_Runs[site]
                     .VegProdSim.annPrecipWettestMon[vegReadWrite],
                 (void *) &SW_Runs[site].VegProdSim.annTempLongAvg,
                 (void *) &SW_Runs[site].VegProdSim.annTempPrecipLongAvg,
                 (void *) &SW_Runs[site].VegProdSim.annIsothermLongAvg,
                 (void *) &SW_Runs[site].VegProdSim.annWaterDefLongAvg,
                 (void *) &SW_Runs[site].VegProdSim.annSeasonPrecipLongAvg,
                 (void *) &SW_Runs[site].VegProdSim.annPrecipDriestMonLongAvg,
                 (void *) &SW_Runs[site].VegProdSim.annWetDegDaysLongAvg,
                 (void *) &SW_Runs[site].VegProdSim.annTempWarmestMonLongAvg,
                 (void *) &SW_Runs[site].VegProdSim.annTempColdestMonLongAvg,
                 (void *) &SW_Runs[site].VegProdSim.annPrecipWettestMonLongAvg,
                 (void *) &SW_Runs[site].VegProdSim.annPrecipLongAvg,
                 (void *) &SW_Runs[site].VegProdSim.annIsothermShortAvg,
                 (void *) &SW_Runs[site].VegProdSim.annTempPrecipShortAvg,
                 (void *) &SW_Runs[site].VegProdSim.annSeasonPrecipShortAvg,
                 (void *) &SW_Runs[site].VegProdSim.annPrecipShortAvg,
                 (void *) &SW_Runs[site].VegProdSim.annWetDegDaysShortAvg,
                 (void *) &SW_Runs[site].VegProdSim.annWaterDefShortAvg,
                 (void *) &SW_Runs[site].VegProdSim.annPrecipDriestMonShortAvg,
                 (void *) &SW_Runs[site].VegProdSim.anomIsotherm,
                 (void *) &SW_Runs[site].VegProdSim.anomTempPrecipCorr,
                 (void *) &SW_Runs[site].VegProdSim.anomWaterDef,
                 (void *) &SW_Runs[site].VegProdSim.rateAnomSeasonPrecip,
                 (void *) &SW_Runs[site].VegProdSim.rateAnomPrecip,
                 (void *) &SW_Runs[site].VegProdSim.rateAnomWetDegDays,
                 (void *) &SW_Runs[site].VegProdSim.rateAnomWaterDef,
                 (void *) &SW_Runs[site].VegProdSim.rateAnomPrecipDriestMon,
                 (void *) &SW_Runs[site]
                     .RunIn.VegProdRunIn.veg.cov[SW_TREENL]
                     .fCover,
                 (void *) &SW_Runs[site]
                     .RunIn.VegProdRunIn.veg.cov[SW_TREEBL]
                     .fCover,
                 (void *) &SW_Runs[site]
                     .RunIn.VegProdRunIn.veg.cov[SW_SHRUB]
                     .fCover,
                 (void *) &SW_Runs[site]
                     .RunIn.VegProdRunIn.veg.cov[SW_FORBS]
                     .fCover,
                 (void *) &SW_Runs[site]
                     .RunIn.VegProdRunIn.veg.cov[SW_GRASS3]
                     .fCover,
                 (void *) &SW_Runs[site]
                     .RunIn.VegProdRunIn.veg.cov[SW_GRASS4]
                     .fCover,
                 (void *) &SW_Runs[site].RunIn.VegProdRunIn.bare_cov.fCover},

                /* SW_SOILWAT_SIM */
                {(void *) &SW_Runs[site]
                     .SoilWatSim.swcBulk[Yesterday], /* "Yesterday" value */
                 (void *) &SW_Runs[site]
                     .SoilWatSim.snowpack[Yesterday], /* "Yesterday" value */
                 (void *) SW_Runs[site].SoilWatSim.drain,
                 (void *) SW_Runs[site].SoilWatSim.avgLyrTemp,
                 (void *) SW_Runs[site].SoilWatSim.lyrFrozen,
                 (void *) SW_Runs[site].SoilWatSim.veg_int_storage,
                 (void *) &SW_Runs[site].SoilWatSim.litter_int_storage,
                 (void *) &SW_Runs[site]
                     .SoilWatSim
                     .standingWater[Yesterday], /* standingWater's
                                                   "Yesterday" value */
                 (void *) &SW_Runs[site].SoilWatSim.soiltempError},

                /* SW_WEATHER_OUTPUTS - accu */
                {(void *) &SW_Runs[site].weath_p_accu[pd].temp_max,
                 (void *) &SW_Runs[site].weath_p_accu[pd].temp_min,
                 (void *) &SW_Runs[site].weath_p_accu[pd].temp_avg,
                 (void *) &SW_Runs[site].weath_p_accu[pd].ppt,
                 (void *) &SW_Runs[site].weath_p_accu[pd].rain,
                 (void *) &SW_Runs[site].weath_p_accu[pd].snow,
                 (void *) &SW_Runs[site].weath_p_accu[pd].snowmelt,
                 (void *) &SW_Runs[site].weath_p_accu[pd].snowloss,
                 (void *) &SW_Runs[site].weath_p_accu[pd].snowRunoff,
                 (void *) &SW_Runs[site].weath_p_accu[pd].surfaceRunoff,
                 (void *) &SW_Runs[site].weath_p_accu[pd].surfaceRunon,
                 (void *) &SW_Runs[site].weath_p_accu[pd].soil_inf,
                 (void *) &SW_Runs[site].weath_p_accu[pd].et,
                 (void *) &SW_Runs[site].weath_p_accu[pd].aet,
                 (void *) &SW_Runs[site].weath_p_accu[pd].pet,
                 (void *) &SW_Runs[site].weath_p_accu[pd].surfaceAvg,
                 (void *) &SW_Runs[site].weath_p_accu[pd].surfaceMax,
                 (void *) &SW_Runs[site].weath_p_accu[pd].surfaceMin},

                /* SW_WEATHER_OUTPUTS - oagg */
                {(void *) &SW_Runs[site].weath_p_oagg[pd].temp_max,
                 (void *) &SW_Runs[site].weath_p_oagg[pd].temp_min,
                 (void *) &SW_Runs[site].weath_p_oagg[pd].temp_avg,
                 (void *) &SW_Runs[site].weath_p_oagg[pd].ppt,
                 (void *) &SW_Runs[site].weath_p_oagg[pd].rain,
                 (void *) &SW_Runs[site].weath_p_oagg[pd].snow,
                 (void *) &SW_Runs[site].weath_p_oagg[pd].snowmelt,
                 (void *) &SW_Runs[site].weath_p_oagg[pd].snowloss,
                 (void *) &SW_Runs[site].weath_p_oagg[pd].snowRunoff,
                 (void *) &SW_Runs[site].weath_p_oagg[pd].surfaceRunoff,
                 (void *) &SW_Runs[site].weath_p_oagg[pd].surfaceRunon,
                 (void *) &SW_Runs[site].weath_p_oagg[pd].soil_inf,
                 (void *) &SW_Runs[site].weath_p_oagg[pd].et,
                 (void *) &SW_Runs[site].weath_p_oagg[pd].aet,
                 (void *) &SW_Runs[site].weath_p_oagg[pd].pet,
                 (void *) &SW_Runs[site].weath_p_oagg[pd].surfaceAvg,
                 (void *) &SW_Runs[site].weath_p_oagg[pd].surfaceMax,
                 (void *) &SW_Runs[site].weath_p_oagg[pd].surfaceMin},

                /* SW_VEGPROD_OUTPUTS - accu */
                {(void *) &SW_Runs[site].vp_p_accu[pd].biomass_total,
                 (void *) &SW_Runs[site].vp_p_accu[pd].biolive_total,
                 (void *) &SW_Runs[site].vp_p_accu[pd].litter_total,
                 (void *) &SW_Runs[site].vp_p_accu[pd].LAI},

                /* SW_VEGPROD_OUTPUTS - oagg */
                {(void *) &SW_Runs[site].vp_p_oagg[pd].biomass_total,
                 (void *) &SW_Runs[site].vp_p_oagg[pd].biolive_total,
                 (void *) &SW_Runs[site].vp_p_oagg[pd].litter_total,
                 (void *) &SW_Runs[site].vp_p_oagg[pd].LAI},

                /* SW_VEGPROD_OUTPUTS via VegTypeOut - accu */
                {(void *) SW_Runs[site].vp_p_accu[pd].veg.biomass_inveg,
                 (void *) SW_Runs[site].vp_p_accu[pd].veg.biolive_inveg,
                 (void *) SW_Runs[site].vp_p_accu[pd].veg.litter_inveg},

                /* SW_VEGPROD_OUTPUTS via VegTypeOut - oagg */
                {(void *) SW_Runs[site].vp_p_oagg[pd].veg.biomass_inveg,
                 (void *) SW_Runs[site].vp_p_oagg[pd].veg.biolive_inveg,
                 (void *) SW_Runs[site].vp_p_oagg[pd].veg.litter_inveg},

                /* SW_SOILWAT_OUTPUTS - accu */
                {(void *) &SW_Runs[site].sw_p_accu[pd].wetdays,
                 (void *) &SW_Runs[site].sw_p_accu[pd].vwcBulk,
                 (void *) &SW_Runs[site].sw_p_accu[pd].vwcMatric,
                 (void *) &SW_Runs[site].sw_p_accu[pd].swcBulk,
                 (void *) &SW_Runs[site].sw_p_accu[pd].swpMatric,
                 (void *) &SW_Runs[site].sw_p_accu[pd].swaBulk,
                 (void *) &SW_Runs[site].sw_p_accu[pd].SWA_VegType,
                 (void *) &SW_Runs[site].sw_p_accu[pd].swaMatric,
                 (void *) &SW_Runs[site].sw_p_accu[pd].transp_total,
                 (void *) &SW_Runs[site].sw_p_accu[pd].transp,
                 (void *) &SW_Runs[site].sw_p_accu[pd].evap_baresoil,
                 (void *) &SW_Runs[site].sw_p_accu[pd].lyrdrain,
                 (void *) &SW_Runs[site].sw_p_accu[pd].hydred_total,
                 (void *) &SW_Runs[site].sw_p_accu[pd].hydred,
                 (void *) &SW_Runs[site].sw_p_accu[pd].surfaceWater,
                 (void *) &SW_Runs[site].sw_p_accu[pd].surfaceWater_evap,
                 (void *) &SW_Runs[site].sw_p_accu[pd].total_evap,
                 (void *) &SW_Runs[site].sw_p_accu[pd].evap_veg,
                 (void *) &SW_Runs[site].sw_p_accu[pd].litter_evap,
                 (void *) &SW_Runs[site].sw_p_accu[pd].total_int,
                 (void *) &SW_Runs[site].sw_p_accu[pd].int_veg,
                 (void *) &SW_Runs[site].sw_p_accu[pd].litter_int,
                 (void *) &SW_Runs[site].sw_p_accu[pd].snowpack,
                 (void *) &SW_Runs[site].sw_p_accu[pd].snowdepth,
                 (void *) &SW_Runs[site].sw_p_accu[pd].et,
                 (void *) &SW_Runs[site].sw_p_accu[pd].aet,
                 (void *) &SW_Runs[site].sw_p_accu[pd].tran,
                 (void *) &SW_Runs[site].sw_p_accu[pd].esoil,
                 (void *) &SW_Runs[site].sw_p_accu[pd].ecnw,
                 (void *) &SW_Runs[site].sw_p_accu[pd].esurf,
                 (void *) &SW_Runs[site].sw_p_accu[pd].esnow,
                 (void *) &SW_Runs[site].sw_p_accu[pd].pet,
                 (void *) &SW_Runs[site].sw_p_accu[pd].H_oh,
                 (void *) &SW_Runs[site].sw_p_accu[pd].H_ot,
                 (void *) &SW_Runs[site].sw_p_accu[pd].H_gh,
                 (void *) &SW_Runs[site].sw_p_accu[pd].H_gt,
                 (void *) &SW_Runs[site].sw_p_accu[pd].deep,
                 (void *) &SW_Runs[site].sw_p_accu[pd].avgLyrTemp,
                 (void *) &SW_Runs[site].sw_p_accu[pd].lyrFrozen,
                 (void *) &SW_Runs[site].sw_p_accu[pd].minLyrTemperature,
                 (void *) &SW_Runs[site].sw_p_accu[pd].maxLyrTemperature,
                 (void *) &SW_Runs[site].sw_p_accu[pd].cwd,
                 (void *) &SW_Runs[site].sw_p_accu[pd].ddd5C0SWE30bar000to100cm,
                 (void *) &SW_Runs[site].sw_p_accu[pd].wdd5C0SWE15bar000to100cm,
                 (void *) &SW_Runs[site].sw_p_accu[pd].ddd5C30bar000to100cm,
                 (void *) &SW_Runs[site].sw_p_accu[pd].wdd5C15bar000to100cm,
                 (void *) &SW_Runs[site].sw_p_accu[pd].wet15bar000to100cm,
                 (void *) &SW_Runs[site].sw_p_accu[pd].swa30bar000to020cm,
                 (void *) &SW_Runs[site].sw_p_accu[pd].swa30bar020to060cm,
                 (void *) &SW_Runs[site].sw_p_accu[pd].swa30bar060toMAXcm,
                 (void *) &SW_Runs[site].sw_p_accu[pd].swa30bar000to100cm,
                 (void *) &SW_Runs[site].sw_p_accu[pd].swa39bar000to100cm,
                 (void *) &SW_Runs[site].sw_p_accu[pd].surfaceAlbedo},

                /* SW_SOILWAT_OUTPUTS - oagg */
                {(void *) &SW_Runs[site].sw_p_oagg[pd].wetdays,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].vwcBulk,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].vwcMatric,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].swcBulk,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].swpMatric,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].swaBulk,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].SWA_VegType,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].swaMatric,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].transp_total,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].transp,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].evap_baresoil,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].lyrdrain,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].hydred_total,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].hydred,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].surfaceWater,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].surfaceWater_evap,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].total_evap,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].evap_veg,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].litter_evap,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].total_int,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].int_veg,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].litter_int,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].snowpack,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].snowdepth,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].et,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].aet,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].tran,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].esoil,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].ecnw,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].esurf,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].esnow,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].pet,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].H_oh,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].H_ot,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].H_gh,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].H_gt,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].deep,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].avgLyrTemp,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].lyrFrozen,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].minLyrTemperature,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].maxLyrTemperature,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].cwd,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].ddd5C0SWE30bar000to100cm,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].wdd5C0SWE15bar000to100cm,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].ddd5C30bar000to100cm,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].wdd5C15bar000to100cm,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].wet15bar000to100cm,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].swa30bar000to020cm,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].swa30bar020to060cm,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].swa30bar060toMAXcm,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].swa30bar000to100cm,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].swa39bar000to100cm,
                 (void *) &SW_Runs[site].sw_p_oagg[pd].surfaceAlbedo},

                /* SW_VEGESTAB_OUTPUTS - accu */
                {(void *) SW_Runs[site].ves_p_accu[pd].days},

                /* SW_VEGESTAB_OUTPUTS - oagg */
                {(void *) SW_Runs[site].ves_p_oagg[pd].days},
            };

            startIndex = pd * numElem + actSiteIdx[site] * numElem * nPds;
            for (elem = 0; elem < numElem; elem++) {
                resIdx = startIndex + elem;

                if (isDynHist) {
                    /* Don't access elements beyond the annual history arrays
                       and don't restore elements that were not cached */
                    indLargerThanNLongDyn =
                        (Bool) ((size_t) vegReadWrite + elem >= nYearsDynHist);
                    if (indLargerThanNLongDyn && storeOutput) {
                        tempDoubles[resIdx] = NC_FILL_DOUBLE;
                    }

                    elemFilled = (Bool) EQ(tempDoubles[resIdx], NC_FILL_DOUBLE);

                    if (indLargerThanNLongDyn || (!storeOutput && elemFilled)) {
                        continue;
                    }
                }

                if (storeOutput) {
                    switch (varType) {
                    case NC_INT:
                        tempInts[resIdx] =
                            ((int *) vars[cacheCat][cacheVar])[elem];
                        break;
                    case NC_DOUBLE:
                        tempDoubles[resIdx] =
                            ((double *) vars[cacheCat][cacheVar])[elem];
                        break;
                    case NC_UINT64:
                        // NOLINTNEXTLINE(clang-analyzer-core.NullDereference)
                        tempIntU64[resIdx] =
                            ((uint64_t *) vars[cacheCat][cacheVar])[elem];
                        break;
                    default: /* NC_UINT */
                        tempUInts[resIdx] =
                            ((IntU *) vars[cacheCat][cacheVar])[elem];
                        break;
                    }
                } else {
                    switch (varType) {
                    case NC_INT:
                        ((int *) vars[cacheCat][cacheVar])[elem] =
                            tempInts[resIdx];
                        break;
                    case NC_DOUBLE:
                        ((double *) vars[cacheCat][cacheVar])[elem] =
                            tempDoubles[resIdx];
                        break;
                    case NC_UINT64:
                        ((uint64_t *) vars[cacheCat][cacheVar])[elem] =
                            tempIntU64[resIdx];
                        break;
                    default: /* NC_UINT */
                        ((IntU *) vars[cacheCat][cacheVar])[elem] =
                            tempUInts[resIdx];
                        break;
                    }
                }
            }
        }

        if (!storeOutput && cacheCat == 0 && cacheVar == 0) {
            SW_Runs[site].MarkovIn.eoy_rng_state[0] =
                SW_Runs[site].MarkovIn.eoy_rng_state[1];
        }
    }
}

/**
@brief Allocate/deallocate temporary silt storage

@param[in] allocate A flag specifying if the function is to allocate
the array, otherwise, this function will deallocate said array
@param[in] maxSoilLayers Maximum soil layers that can be expected to
be given to a variable
@param[in] numSites Number of sites that will be read in at once
@param[out] tempSilt Temorary storage for input silt values
@param[out] LogInfo Holds information on warnings and errors
*/
static void handle_silt_mem(
    Bool allocate,
    LyrIndex maxSoilLayers,
    size_t numSites,
    double **tempSilt,
    LOG_INFO *LogInfo
) {
    if (allocate) {
        *tempSilt = (double *) Mem_Calloc(
            maxSoilLayers * numSites, sizeof(double), "handle_silt_mem", LogInfo
        );
    } else {
        if (!isnull(*tempSilt)) {
            free((void *) *tempSilt);
        }
    }
}

/**
@breief Determine the last simulated day of the simulation; does not include
failed or disabled sites' daily value

@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
temporal/spatial information for a set of simulation runs
@param[out] endDay Highest day any site has made it (across all processes too,
if run in SWMPI mode)
*/
static void determine_next_sim_day(SW_DOMAIN *SW_Domain, TimeInt *endDay) {
#if defined(SWMPI)
    const int oneElem = 1;
#endif

    TimeInt localMaxDays = 0;

    // Calculate the maximum number of days a site has reached
    // (excluding skipped days at the beginning of the first year)
    if (SW_Domain->nActiveSuidsProc > 0) {
        localMaxDays = Time_years_to_days(
            SW_Domain->startyr,
            SW_Domain->SW_ConstInfo.ModelSim.year,
            SW_Domain->firstSimDoy,
            SW_Domain->SW_ConstInfo.ModelSim.doy
        );

        // Make this value base0 so we meet the unit "days since ..."
        // of the "start_day" (CACHE_DAY) variable in the progress file
        localMaxDays--;
    }

#if defined(SWMPI)
    SW_MPI_Allreduce(
        &localMaxDays, endDay, oneElem, MPI_UNSIGNED, MPI_MAX, MPI_COMM_WORLD
    );
#else
    *endDay = localMaxDays;
#endif
}

/**
@brief Helper function to test if a variable has an attribute by the
given name

@param[in] ncFileID File identifier to test within
@param[in] varID Variable identifier to test if it contains the queried
attribute
@param[in] attName Attribute name to test for
@param[out] attSize If the attribute exists, this will hold the number of
values the attribute contains
@param[out] attExists Specifies if the attribute we are querying exists within
the provided variable
@param[out] LogInfo Holds information on warnings and errors
*/
static void att_exists(
    int ncFileID,
    int varID,
    const char *attName,
    size_t *attSize,
    Bool *attExists,
    LOG_INFO *LogInfo
) {
    char filePath[MAX_FILENAMESIZE] = "\0";
    char varName[MAX_LOG_SIZE] = "\0";
    char *fileName = (char *) "\0";

    int result = nc_inq_attlen(ncFileID, varID, attName, attSize);

    if (result != NC_NOERR && result != NC_ENOTATT) {
        SW_NC_get_nc_filename_for_msg(ncFileID, &fileName, filePath, LogInfo);
        if (LogInfo->stopRun) {
            return;
        }

        SW_NC_get_nc_varname_for_msg(ncFileID, varID, varName, LogInfo);
        if (LogInfo->stopRun) {
            return;
        }

        LogError(
            LogInfo,
            LOGERROR,
            "Could not get information on the attribute '%s' (File: %s | "
            "Variable: %s).",
            attName,
            fileName,
            varName
        );
    }

    *attExists = (Bool) (result != NC_ENOTATT && !LogInfo->stopRun);
}

#if defined(SWUDUNITS)
/**
@brief Calculate the number of days within a given year based on the
calendar provided within nc files

@param[in] year Current year of the simulation to calculate the number of
days for
@param[in] endDoy Last day of year in last year of simulation
@param[in] lastYr Specifies if the number of days in the year we are gathering
is the last year of the simulation
@param[in] allLeap Flag specifying if the nc-provided calendar is all
366 days
@param[in] noLeap Flag specifying if the nc-provided calendar is all
365 days
*/
static TimeInt num_nc_days_in_year(
    unsigned int year, TimeInt endDoy, Bool lastYr, Bool allLeap, Bool noLeap
) {
    TimeInt result = 0;

    if (allLeap) {
        result = MAX_DAYS;
    } else if (noLeap) {
        result = MAX_DAYS - 1;
    } else {
        result = Time_get_lastdoy_y(year);
    }

    if (lastYr && endDoy < result) {
        result = endDoy;
    }

    return result;
}
#endif // SWUDUNITS

/**
@brief Check that the read-in spreadsheet conains the necessary
domain and progress file inputs, fail if not

@param[in] readDomInVars A list of flags specifying if the variables
    within the key 'inDomain' are turned on or off. Position 0 indicates
    if any are turned on.
@param[out] LogInfo Holds information on warnings and errors
*/
static void check_for_input_domain(
    const Bool readDomInVars[], LOG_INFO *LogInfo
) {
    const Bool varExists[] = {
        readDomInVars[eiv_domain + 1], readDomInVars[eiv_progressStatus + 1]
    };

    size_t varListSize = MAX_FILENAMESIZE - 1;
    char missVarList[MAX_FILENAMESIZE] = {'\0'};
    Bool oneVarName = swFALSE;

    int var;

    if (!readDomInVars[0]) {
        LogError(
            LogInfo,
            LOGERROR,
            "All domain, progress status and progress day variables were "
            "not provided."
        );
    } else if (!varExists[eiv_domain] || !varExists[eiv_progressStatus]) {
        for (var = eiv_domain; var <= eiv_progressStatus; var++) {
            if (!varExists[var]) {
                if (oneVarName) {
                    strncat(missVarList, " and ", varListSize);
                    varListSize -= strlen(" and ");
                }

                strncat(
                    missVarList, possVarNames[eSW_InDomain][var], varListSize
                );
                varListSize -= strlen(possVarNames[eSW_InDomain][var]);
                oneVarName = swTRUE;
            }
        }

        LogError(
            LogInfo,
            LOGERROR,
            "The following input variable(s) is not turned on: %s",
            missVarList
        );
    }
}

/**
@brief Helper function to `read_*_input()` to transpose a site index from the
read-in order to the order used by the input domain

@param[in] siteIdx Index of the site in the read-in order
@param[in] latSize Size of latitude dimension in the input domain
@param[in] lonSize Size of longitude dimension in the input domain
*/
static size_t transpose_site_idx(
    size_t siteIdx, size_t latSize, size_t lonSize
) {
    size_t row = siteIdx / lonSize;
    size_t col = siteIdx % lonSize;

    return col * latSize + row;
}

/**
@brief Check to see the input spreadsheet variable has the same units
as that provided in the provided nc file

@param[in] ncVarUnit User-provided variable unit from input spreadsheet
@param[in] ncUnit Nc file-provided variable unit
@param[out] LogInfo Holds information on warnings and errors
*/
static void invalid_conv(char *ncVarUnit, char *ncUnit, LOG_INFO *LogInfo) {
#if defined(SWUDUNITS)
    Bool sameUnit = (Bool) (strcmp(ncVarUnit, ncUnit) == 0);

    ut_system *system = NULL;
    ut_unit *unitFrom = NULL;
    ut_unit *unitTo = NULL;
    cv_converter *conv = NULL;
    ut_status status;

    Bool convertible;
    double testVal = 1;
    double res = 0;

    /* silence udunits2 error messages */
    ut_set_error_message_handler(ut_ignore);

    /* Load unit system database */
    system = ut_read_xml(NULL);

    unitFrom = ut_parse(system, ncVarUnit, UT_UTF8);
    unitTo = ut_parse(system, ncUnit, UT_UTF8);

    if (!sameUnit) {
        status = ut_get_status();

        if (status == UT_UNKNOWN) {
            LogError(
                LogInfo,
                LOGWARN,
                "The units '%s' are unknown and '%s' will be used instead.",
                ncUnit,
                ncVarUnit
            );
        } else {
            convertible = (Bool) (ut_are_convertible(unitFrom, unitTo) != 0);

            if (convertible) {
                conv = ut_get_converter(unitFrom, unitTo);
                res = cv_convert_double(conv, testVal);

                if (!EQ(res, testVal)) {
                    LogError(
                        LogInfo,
                        LOGERROR,
                        "The units '%s' are not equivalent to '%s': "
                        "the value %f is changed to %f.",
                        ncVarUnit,
                        ncUnit,
                        testVal,
                        res
                    );
                }
            } else {
                LogError(
                    LogInfo,
                    LOGWARN,
                    "The units '%s' and '%s' cannot be converted. The unit "
                    "'%s' will be used.",
                    ncVarUnit,
                    ncUnit,
                    ncVarUnit
                );
            }
        }
    }

    ut_free(unitFrom);
    ut_free(unitTo);
    ut_free_system(system);

    if (!isnull(conv)) {
        cv_free(conv);
    }
#else
    (void) ncVarUnit;
    (void) ncUnit;
    (void) LogInfo;
#endif
}

/*
@brief Translate an input keys into indices the program can understand

@param[in] varKey Read-in variable key/category from input file
@param[in] varName Read-in variable SW2 variable name from input file
@param[out] inKey Translated key from read-in values to local arrays
@param[out] inVarNum Translated key from read-in values to local arrays
@param[out] isIndex Specifies that the read-in values were related to an index
    file
@param[out] isAllVegVar Specifies that values for every vegetation type are
    organized along a pft-axis (instead of separate variables)
*/
static void get_2d_input_key(
    char *varKey,
    char *varName,
    int *inKey,
    int *inVarNum,
    Bool *isIndex,
    Bool *isAllVegVar
) {
    const int eiv_vegVarsWithPFTsStartIndices[5] = {
        eiv_vegfCover[0],
        eiv_vegLitter[0],
        eiv_vegBiomass[0],
        eiv_vegPctlive[0],
        eiv_vegLAIconv[0]
    };

    int keyNum;
    int varNum;
    int indexPFT = -1;

    char *possVarName;
    char possVarNameStr[MAX_FILENAMESIZE];

    *inKey = eSW_NoInKey;
    *inVarNum = KEY_NOT_FOUND;
    *isIndex = swFALSE;
    *isAllVegVar = swFALSE;

    for (keyNum = 0; keyNum < SW_NINKEYSNC; keyNum++) {
        if (strcmp(varKey, possInKeys[keyNum]) == 0) {
            *inKey = keyNum;
            break;
        }
    }

    if (*inKey != eSW_NoInKey) {
        for (varNum = 0; varNum < numVarsInKey[*inKey]; varNum++) {

            if ((*inKey == eSW_InSoil && varNum == eiv_transpCoeff[0]) ||
                (*inKey == eSW_InVeg &&
                 (varNum == eiv_vegfCover[0] || varNum == eiv_vegLitter[0] ||
                  varNum == eiv_vegBiomass[0] || varNum == eiv_vegPctlive[0] ||
                  varNum == eiv_vegLAIconv[0]))) {
                /* Start of variable with separate entry for each vegtype */
                indexPFT = 0;
            } else if (indexPFT >= NVEGTYPES - 1) {
                /* Reset to condition without vegtype */
                indexPFT = -1;
            } else if (indexPFT >= 0) {
                /* Go to next vegtype.
                   Assumption: contiguous arrangement of such variables
                   across NVEGTYPES in possVarNames */
                indexPFT += 1;
            }

            if (indexPFT >= 0 && indexPFT < NVEGTYPES) {
                /* construct full name as "key2veg[NVEGTYPES].name" */
                (void) snprintf(
                    possVarNameStr,
                    sizeof possVarNameStr,
                    "%s%s",
                    key2veg[indexPFT],
                    possVarNames[*inKey][varNum]
                );
                possVarName = possVarNameStr;
            } else {
                possVarName = (char *) possVarNames[*inKey][varNum];
            }

            if (strcmp(possVarName, varName) == 0) {
                if (varNum == eiv_indexSpatial && keyNum != eSW_InDomain) {
                    *isIndex = swTRUE;
                }

                *inVarNum = varNum;
                return;
            }
        }

        /* If varName has not yet been found among possVarNames, then check
           if varName is of the pattern '<veg>.*', i.e., input has
           all vegTypes along pft-axis (instead of in different variables) */
        if (*inKey == eSW_InVeg) {
            for (varNum = 0; varNum < numPossVarNamesVegWithPFTAxis; varNum++) {
                if (strcmp(possVarNamesVegWithPFTAxis[varNum], varName) == 0) {
                    *isAllVegVar = swTRUE;
                    *inVarNum = eiv_vegVarsWithPFTsStartIndices[varNum];
                    return;
                }
            }
        } else if (*inKey == eSW_InSoil) {
            if (strcmp(possVarNamesSoilWithPFTAxis[0], varName) == 0) {
                *isAllVegVar = swTRUE;
                *inVarNum = eiv_transpCoeff[0];
            }
        }
    }
}

/**
@brief Test to see if the information grid and spatial information
provided in `desc_nc.in` is consistent with that of what is provided in
the input spreadsheet

@param[in] SW_netCDFOut Constant netCDF output file information
@param[in] inputInfo Attribute information for a specific input variable
@param[out] LogInfo Holds information on warnings and errors
*/
static void check_domain_information(
    SW_NETCDF_OUT *SW_netCDFOut, char **inputInfo, LOG_INFO *LogInfo
) {
    Bool primCRSIsGeo = SW_netCDFOut->primary_crs_is_geographic;
    char *ncCRSGridMapName = inputInfo[INGRIDMAPPING];
    char *ncYAxisName = inputInfo[INYAXIS];
    char *ncXAxisName = inputInfo[INXAXIS];
    char *ncCRSName = inputInfo[INCRSNAME];
    char *geoCRS = SW_netCDFOut->crs_geogsc.crs_name;
    char *projCRS = SW_netCDFOut->crs_projsc.crs_name;
    char *geoGridMapName = SW_netCDFOut->crs_geogsc.grid_mapping_name;
    char *projGridMapName = SW_netCDFOut->crs_projsc.grid_mapping_name;
    char *geoYAxisName = SW_netCDFOut->geo_YAxisName;
    char *geoXAxisName = SW_netCDFOut->geo_XAxisName;
    char *projYAxisName = SW_netCDFOut->proj_YAxisName;
    char *projXAxisName = SW_netCDFOut->proj_XAxisName;
    char *siteName = SW_netCDFOut->siteName;

    Bool incorrGeo =
        (Bool) (primCRSIsGeo &&
                (strcmp(ncCRSGridMapName, "latitude_longitude") != 0 ||
                 strcmp(ncCRSGridMapName, geoGridMapName) != 0 ||
                 strcmp(ncYAxisName, geoYAxisName) != 0 ||
                 strcmp(ncXAxisName, geoXAxisName) != 0));

    Bool incorrProj =
        (Bool) (!primCRSIsGeo &&
                (strcmp(ncCRSGridMapName, "latitude_longitude") == 0 ||
                 strcmp(ncCRSGridMapName, projGridMapName) != 0 ||
                 strcmp(ncYAxisName, projYAxisName) != 0 ||
                 strcmp(ncXAxisName, projXAxisName) != 0));

    /* Test that the provided domain CRS in the input spreadsheet match */
    if ((primCRSIsGeo && strcmp(geoCRS, ncCRSName) != 0) ||
        (!primCRSIsGeo && strcmp(projCRS, ncCRSName) != 0)) {
        LogError(
            LogInfo,
            LOGERROR,
            "Input spreadsheet domain CRS name(s) ('%s' versus '%s') do "
            "not match.",
            (primCRSIsGeo) ? geoCRS : projCRS,
            ncCRSName
        );
        return;
    }

    /* Test that the following columns are consistent when testing the domain
       input:
       - ncCRSGridMappingName, ncXAxisName, ncYAxisName
       - ncCRSName
       - ncSiteName */
    if ((incorrGeo && primCRSIsGeo) || (incorrProj && !primCRSIsGeo)) {
        LogError(
            LogInfo,
            LOGERROR,
            "The geographical spatial information provided for "
            "'ncCRSGridMappingName', 'ncXAxisName', and 'ncYAxisName' "
            "do not match expected values for a %s domain.",
            (incorrGeo) ? "geographical" : "projected"
        );
    } else if (strcmp(ncCRSName, "NA") != 0 &&
               ((!primCRSIsGeo && strcmp(ncCRSName, "crs_geogsc") == 0) ||
                (primCRSIsGeo && strcmp(ncCRSName, "crs_projsc") == 0))) {
        LogError(
            LogInfo,
            LOGERROR,
            "Mismatch column 'ncCRSName' value compared to the primary "
            "CRS found in `desc_nc.in`."
        );
    } else if (strcmp(inputInfo[INSITENAME], "s") == 0 &&
               strcmp(siteName, inputInfo[INSITENAME]) != 0) {
        LogError(
            LogInfo,
            LOGERROR,
            "Site name of '%s' in `desc_nc.in` does not match that given "
            "in the input spreadsheet ('%s').",
            siteName,
            inputInfo[INSITENAME]
        );
    }
}

/**
@brief There are certain combinations of domain/inputs the program
accepts, this function checks the input spreadsheet that the
given configurations is an acceptable one

@param[in] primCRSIsGeo Specifies if the current CRS type is geographic
@param[in] inputInfo List of information pertaining to a specific input key
@param[in] varName First active input variable name within an input key
@param[in] simulationDomainType Specifies the domain type that the program is
making use of
@param[out] LogInfo Holds information on warnings and errors
*/
static void check_correct_spatial_config(
    Bool primCRSIsGeo,
    char **inputInfo,
    char *varName,
    char *simulationDomainType,
    LOG_INFO *LogInfo
) {
    Bool isSimDomDiscrete = (Bool) (strcmp(simulationDomainType, "s") == 0);
    Bool isInDomDiscrete = (Bool) (strcmp(inputInfo[INDOMTYPE], "s") == 0);
    Bool inGeoCRS =
        (Bool) (strcmp(inputInfo[INGRIDMAPPING], "latitude_longitude") == 0);
    Bool failedCaseOne = swFALSE;
    Bool failedCaseTwo = swFALSE;
    Bool failedCaseThree = swFALSE;
    Bool failedCaseFour = swFALSE;
    Bool failedCaseFive = swFALSE;
    Bool failedCaseSix = swFALSE;
    Bool failedCaseSeven = swFALSE;

    /* Gather information if fail case 1 - 3 is true; these cases cover:
        - Site, geo CRS domain with site, proj CRS input
        - Site, geo CRS domain with xy (gridded), proj CRS input
        - XY (gridded), geo CRS domain with xy (gridded), proj CRS input */
    failedCaseOne = (Bool) (isSimDomDiscrete && primCRSIsGeo &&
                            isInDomDiscrete && !inGeoCRS);
    failedCaseTwo = (Bool) (isSimDomDiscrete && primCRSIsGeo &&
                            !isInDomDiscrete && !inGeoCRS);
    failedCaseThree = (Bool) (!isSimDomDiscrete && primCRSIsGeo &&
                              !isInDomDiscrete && !inGeoCRS);

    if (failedCaseOne || failedCaseTwo || failedCaseThree) {
        LogError(
            LogInfo,
            LOGERROR,
            "Simulation domain has geographic CRS but input file containing "
            "'%s' has a projected CRS.",
            varName
        );
        return;
    }

    /* Gather information if fail case 4 - 7 is true; these cases cover:
        - XY (gridded), geo CRS domain with site, geo CRS input
        - XY (gridded), geo CRS domain with site, proj CRS input
        - XY (gridded), proj CRS domain with site, geo CRS input
        - XY (gridded), proj CRS domain with site, proj CRS input */
    if (!isSimDomDiscrete) {
        failedCaseFour = (Bool) (primCRSIsGeo && isInDomDiscrete && inGeoCRS);
        failedCaseFive = (Bool) (primCRSIsGeo && isInDomDiscrete && !inGeoCRS);
        failedCaseSix = (Bool) (!primCRSIsGeo && isInDomDiscrete && inGeoCRS);
        failedCaseSeven =
            (Bool) (!primCRSIsGeo && isInDomDiscrete && !inGeoCRS);

        if (failedCaseFour || failedCaseFive || failedCaseSix ||
            failedCaseSeven) {

            LogError(
                LogInfo,
                LOGERROR,
                "Simulation domain is 'xy' but input domain of the file "
                "containing '%s' is 's'.",
                varName
            );
        }
    }
}

/**
@brief Check that the required variable information was input through
the input variable file

@param[in] inputInfo Attribute information for a specific input variable
@param[in] weathStrideInfo List of stride information for weather variables
@param[in] key Current category of input variables being tested
@param[in] varNum Variable number within the given key
@param[out] LogInfo Holds information on warnings and errors
*/
static void check_variable_for_required(
    char ***inputInfo,
    const int weathStrideInfo[],
    int key,
    int varNum,
    LOG_INFO *LogInfo
) {
    int attNum;
    int mustTestAttInd[] = {
        INNCVARNAME,
        INDOMTYPE,
        INSITENAME,
        INCRSNAME,
        INGRIDMAPPING,
        INXAXIS,
        INYAXIS
    };
    const char *mustTestAttNames[] = {
        "ncVarName",
        "ncDomType",
        "ncSiteName",
        "ncCRSName",
        "ncCRSGridMappingName",
        "ncXAxisName",
        "ncYAxisName"
    };
    int mustTestAtts = 7;
    int testInd;
    int k;

    Bool testVegForTAxis = swFALSE;
    Bool canBeNA;

    Bool isIndex = (Bool) (key > eSW_InDomain && varNum == eiv_indexSpatial);
    Bool inputDomIsSite =
        (Bool) (strcmp(inputInfo[varNum][INDOMTYPE], "s") == 0);

    char *varName = inputInfo[varNum][INNCVARNAME];


    /* Make sure that the universally required attributes are filled in
       skip the testing of the nc var units (can be NA) */
    for (attNum = 0; attNum < mustTestAtts; attNum++) {
        testInd = mustTestAttInd[attNum];
        canBeNA = (Bool) ((key == eSW_InDomain && testInd >= INDOMTYPE) ||
                          (testInd == INSITENAME && !inputDomIsSite) ||
                          testInd == INCRSNAME);

        if (!canBeNA && strcmp(inputInfo[varNum][testInd], "NA") == 0) {
            LogError(
                LogInfo,
                LOGERROR,
                "The input column '%s' contains a value of 'NA' for the "
                "NC variable name '%s'. This is a required column and "
                "must have information.",
                mustTestAttNames[attNum],
                varName
            );
            return; /* Exit function prematurely due to error */
        }
    }

    if (!isIndex) {
        testVegForTAxis = swFALSE;
        if (key == eSW_InVeg) {
            for (k = 0; k < NVEGTYPES && !testVegForTAxis; k++) {
                testVegForTAxis =
                    (Bool) (testVegForTAxis || varNum == eiv_vegLitter[k] ||
                            varNum == eiv_vegBiomass[k] ||
                            varNum == eiv_vegPctlive[k] ||
                            varNum == eiv_vegLAIconv[k]);
            }
        }

        if (key == eSW_InSoil) {
            if (strcmp(inputInfo[varNum][INZAXIS], "NA") == 0) {
                LogError(
                    LogInfo,
                    LOGERROR,
                    "The input column '%s' contains a value of 'NA' for the "
                    "NC variable name '%s'. This is a required column and "
                    "must have information.",
                    "ncZAxisName",
                    varName
                );
                return; /* Exit function prematurely due to error */
            }
        } else if (key == eSW_InWeather || key == eSW_InClimate ||
                   testVegForTAxis) {
            if (strcmp(inputInfo[varNum][INTAXIS], "NA") == 0) {
                LogError(
                    LogInfo,
                    LOGERROR,
                    "The input column '%s' contains a value of 'NA' for the "
                    "NC variable name '%s'. This is a required column and "
                    "must have information.",
                    "ncTAxisName",
                    varName
                );
                return; /* Exit function prematurely due to error */
            }
        }

        if (key == eSW_InWeather) {
            if (weathStrideInfo[SW_INSTRIDEYR] > -1) {
                if (weathStrideInfo[SW_INSTRIDESTART] == -1 ||
                    strcmp(inputInfo[varNum][INSTPATRN], "NA") == 0) {

                    LogError(
                        LogInfo,
                        LOGERROR,
                        "The input column 'ncStrideStart' and/or "
                        "'ncStridePattern' "
                        "contains a value of 'NA' for the NC variable name "
                        "'%s'. "
                        "These are required columns when 'ncStrideYears' is "
                        "not "
                        "'Inf' and must have information.",
                        varName
                    );
                    return; /* Exit function prematurely due to error */
                }
            }
        }
    }
}

/**
@brief Given a certain input key, make sure that specified input columns
are the same throughout each active input variable

@param[in] inputInfo Attribute information for all input variables
@param[in] readInVars Specifies which variables are to be read-in as input
@param[in] key Current input key the variable is in
@param[out] LogInfo Holds information on warnings and errors
*/
static void check_inputkey_columns(
    char ***inputInfo, const Bool readInVars[], int key, LOG_INFO *LogInfo
) {

    int compIndex = -1;
    int varNum;
    int varStart = (key > eSW_InDomain) ? 1 : 0;
    int numVars = numVarsInKey[key];
    int attStart = INDOMTYPE;
    int attEnd = INVAXIS;
    int attNum;

    char *cmpAtt = NULL;
    char *currAtt = NULL;

    Bool ignoreAtt;

    for (varNum = varStart; varNum < numVars; varNum++) {
        if (readInVars[varNum + 1]) {
            if (compIndex == -1) {
                compIndex = varNum;
            } else {
                ignoreAtt = swFALSE;

                for (attNum = attStart; attNum <= attEnd; attNum++) {
                    currAtt = inputInfo[varNum][attNum];
                    cmpAtt = inputInfo[compIndex][attNum];

                    /* Ignore the checking of the V-axis of certain variables
                       in the input keys `eSW_InVeg` and `SW_InSoil` since
                       they were already checked in `SW_NCIN_read_input_vars()`
                    */
                    if (key == eSW_InVeg) {
                        ignoreAtt = (Bool) ((varNum > eiv_bareGroundfCover &&
                                             attNum == attEnd) ||
                                            (attNum == INTAXIS));
                    } else if (key == eSW_InSoil) {
                        ignoreAtt =
                            (Bool) (varNum >= eiv_transpCoeff[0] &&
                                    varNum <= eiv_transpCoeff[NVEGTYPES - 1] &&
                                    attNum == attEnd);
                    }

                    if (!ignoreAtt && strcmp(currAtt, cmpAtt) != 0) {
                        LogError(
                            LogInfo,
                            LOGERROR,
                            "The variable '%s' within the input key '%s' "
                            "has a column that does not match the others "
                            "from 'ncDomType' to 'ncVAxisName' with a "
                            "value of '%s' instead of '%s'.",
                            inputInfo[varNum][INNCVARNAME],
                            possInKeys[key],
                            currAtt,
                            cmpAtt
                        );
                        return; /* Exit function prematurely due to error */
                    }
                }
            }
        }
    }
}

/**
@brief Check that all markov inputs are either on or off

@param[in] readInVars Specifies which variables are to be read-in as input
@param[out] LogInfo Holds information on warnings and errors
*/
static void test_markov_inputs(const Bool readInVars[], LOG_INFO *LogInfo) {
    const IntU nVars = numVarsInKey[eSW_InMarkov];

    Bool anyEnabled = readInVars[0];

    for (IntU var = 1; var < nVars; var++) {
        if (anyEnabled && !readInVars[var + 1]) {
            LogError(
                LogInfo,
                LOGERROR,
                "All nc-provided markov inputs must be enabled or disabled "
                "(excluding index file)."
            );

            return;
        }
    }
}

/**
@brief Wrapper function to test all input variables for required
input columns and the same values for input columns within a given input key

@param[in] SW_netCDFOut Constant netCDF output file information
@param[in] inputInfo Attribute information for all input variables
@param[in] weathStrideInfo List of stride information for weather variables
@param[in] readInVars Specifies which variables are to be read-in as input
@param[out] LogInfo Holds information on warnings and errors
*/
static void check_input_variables(
    SW_NETCDF_OUT *SW_netCDFOut,
    char ****inputInfo,
    int weathStrideInfo[],
    Bool *readInVars[],
    LOG_INFO *LogInfo
) {
    int key;
    int varNum;
    int testVarIndex;
    int varStart;

    ForEachNCInKey(key) {
        if (readInVars[key][0]) {
            testVarIndex = -1;
            varStart = (key > eSW_InDomain) ? 1 : 0;

            for (varNum = varStart; varNum < numVarsInKey[key]; varNum++) {
                if (readInVars[key][varNum + 1]) {
                    if (testVarIndex == -1) {
                        testVarIndex = varNum;
                    }

                    check_variable_for_required(
                        inputInfo[key], weathStrideInfo, key, varNum, LogInfo
                    );
                    if (LogInfo->stopRun) {
                        /* Exit function prematurely due to failed test */
                        return;
                    }
                }
            }

            check_inputkey_columns(
                inputInfo[key], readInVars[key], key, LogInfo
            );
            if (LogInfo->stopRun) {
                return; /* Exit function prematurely due to failed test */
            }

            if (key == eSW_InDomain) {
                check_domain_information(
                    SW_netCDFOut, inputInfo[key][testVarIndex], LogInfo
                );
            } else {
                check_correct_spatial_config(
                    SW_netCDFOut->primary_crs_is_geographic,
                    inputInfo[key][testVarIndex],
                    inputInfo[key][testVarIndex][INNCVARNAME],
                    inputInfo[eSW_InDomain][0][INDOMTYPE],
                    LogInfo
                );
            }
            if (LogInfo->stopRun) {
                return; /* Exit function prematurely due to failed test */
            }

            if (key == eSW_InMarkov) {
                test_markov_inputs(readInVars[key], LogInfo);
                if (LogInfo->stopRun) {
                    return; /* Exit function prematurely due to failed test */
                }
            }
        }
    }
}

/**
@brief Helper function to check for availability of required soil inputs

Required soil properties if not constant soils:
    1. one out of {width, depth}
    2. soil density
    3. gravel
    4. two out of {sand, silt, clay}
    5. soil organic matter
    6. evaporation coefficients (unless estimated)
    7. transpiration coefficients (unless estimated)
    8. SWRCp (unless estimated)

Soil properties that are not required (value of 0 will be assumed if missing):
    9. impermeability
    10. initial soil temperature

@param[in] readInVarsSoils Specifies which variables are to be read-in as
    soil inputs
@param[in] hasConsistentSoilLayerDepths Flag indicating if all simulation
    run within domain have identical soil layer depths
    (though potentially variable number of soil layers)
@param[in] inputsProvideSWRCp Are SWRC parameters obtained from
    input files (TRUE) or estimated with a PTF (FALSE)
@param[in] inputsProvideEvCo Are evaporation coefficients obtained from
    input files (TRUE) or estimated from soil properties (FALSE)
@param[in] inputsProvideTrCo Are transpiration coefficients obtained from
    input files (TRUE) or estimated from a rooting profile equation (FALSE)
@param[out] LogInfo Holds information on warnings and errors
*/
static void checkRequiredSoils(
    const Bool readInVarsSoils[],
    Bool hasConsistentSoilLayerDepths,
    Bool inputsProvideSWRCp,
    Bool inputsProvideEvCo,
    Bool inputsProvideTrCo,
    LOG_INFO *LogInfo
) {
    char soilErrorMsg[MAX_FILENAMESIZE] = "";
    char tmpStr[100] = "";
    char *writePtr = soilErrorMsg;
    char *endWritePtr = soilErrorMsg + sizeof soilErrorMsg - 1;
    size_t writeSize = MAX_FILENAMESIZE;
    int tmp;
    int nSWRCInputs;
    int k;
    int nRequired1Var;
    int required1Vars[4] = {
        eiv_soilDensity, eiv_gravel, eiv_som, eiv_evapCoeff
    };
    const int nSuggested1Vars = 2;
    int suggested1Vars[2] = {eiv_impermeability, eiv_avgLyrTempInit};
    Bool fullBuffer = swFALSE;

    if (inputsProvideEvCo) {
        nRequired1Var = 4;
    } else {
        nRequired1Var = 3; // skip check for eiv_evapCoeff
    }

    /* Count number of input SWRCp */
    nSWRCInputs = 0;
    for (k = 0; k < SWRC_PARAM_NMAX; k++) {
        nSWRCInputs += (int) readInVarsSoils[eiv_swrcpMS[k] + 1];
    }

    /* Warn user if both PTF and any SWRCp nc-input are turned on */
    if (!inputsProvideSWRCp && nSWRCInputs > 0) {
        LogError(
            LogInfo,
            LOGWARN,
            "Requested pedotransfer function will overwrite "
            "provided SWRCp inputs: activate one or the other but not both."
        );
    }


    /* Check that we have sufficient soil inputs */
    if (hasConsistentSoilLayerDepths) {
        /* Note: SW_NCIN_soilProfile() warns if any soil nc-input has
          fewer layers than nMaxSoilLayers
        */
        /* Note: read_soil_inputs() will check that input
           layerDepth and layerWidth are consistent with depthsAllSoilLayers
           for each site/gridcell
        */

    } else {
        // Check that we have sufficient netCDF inputs to create complete soils

        // Check conditions that are warnings
        for (k = 0; k < nSuggested1Vars; k++) {
            if (!readInVarsSoils[suggested1Vars[k] + 1]) {
                LogError(
                    LogInfo,
                    LOGWARN,
                    "'%s' is suggested but not provided as soil input: "
                    "a default value of 0 will be used",
                    possVarNames[eSW_InSoil][suggested1Vars[k]]
                );
            }
        }

        // Check conditions that are errors
        for (k = 0; k < nRequired1Var; k++) {
            if (!readInVarsSoils[required1Vars[k] + 1]) {
                (void) snprintf(
                    tmpStr,
                    sizeof tmpStr,
                    "'%s' is required; ",
                    possVarNames[eSW_InSoil][required1Vars[k]]
                );

                fullBuffer = sw_memccpy_inc(
                    (void **) &writePtr,
                    endWritePtr,
                    (void *) tmpStr,
                    '\0',
                    &writeSize
                );
                if (fullBuffer) {
                    goto reportFullBuffer;
                }
            }
        }

        // Required: one out of {width, depth}
        tmp = (int) readInVarsSoils[eiv_soilLayerDepth + 1] +
              (int) readInVarsSoils[eiv_soilLayerWidth + 1];
        if (tmp < 1) {
            fullBuffer = sw_memccpy_inc(
                (void **) &writePtr,
                endWritePtr,
                (void *) "either layer depth or layer width is required; ",
                '\0',
                &writeSize
            );
            if (fullBuffer) {
                goto reportFullBuffer;
            }
        }

        // Required: two out of {sand, silt, clay}
        tmp = (int) readInVarsSoils[eiv_sand + 1] +
              (int) readInVarsSoils[eiv_silt + 1] +
              (int) readInVarsSoils[eiv_clay + 1];
        if (tmp < 2) {
            fullBuffer = sw_memccpy_inc(
                (void **) &writePtr,
                endWritePtr,
                (void *) "two out of sand, silt, clay are required; ",
                '\0',
                &writeSize
            );
            if (fullBuffer) {
                goto reportFullBuffer;
            }
        }

        // Required: all transpiration coefficients (unless estimated)
        if (inputsProvideTrCo) {
            tmp = 0;
            ForEachVegType(k) {
                tmp += (int) readInVarsSoils[eiv_transpCoeff[k] + 1];
            }
            if (tmp != NVEGTYPES) {
                fullBuffer = sw_memccpy_inc(
                    (void **) &writePtr,
                    endWritePtr,
                    (void *) "all transpiration coefficients are required; ",
                    '\0',
                    &writeSize
                );
                if (fullBuffer) {
                    goto reportFullBuffer;
                }
            }
        }

        // Required: all SWRCp required unless estimated via PTF
        if (inputsProvideSWRCp && nSWRCInputs != SWRC_PARAM_NMAX) {
            fullBuffer = sw_memccpy_inc(
                (void **) &writePtr,
                endWritePtr,
                (void *) "all SWRC parameters are required; ",
                '\0',
                &writeSize
            );
            if (fullBuffer) {
                goto reportFullBuffer;
            }
        }

        if (writeSize != MAX_FILENAMESIZE) {
            LogError(
                LogInfo, LOGERROR, "Incomplete soil inputs: %s", soilErrorMsg
            );
        }
    }

reportFullBuffer:
    if (fullBuffer) {
        reportFullBuffer(LOGWARN, LogInfo);
    }
}

/**
@brief Helper function to `fill_domain_netCDF_vars()` to allocate
memory for writing out values

@param[in] domTypeIsSite Specifies if the domain type is "s"
@param[in] nSUIDs Number of sites or gridcells
@param[in] numY Number of values along the Y-axis (lat or y)
@param[in] numX Number of values along the X-axis (lon or x)
@param[out] valsY Array to hold coordinate values for the Y-axis (lat or y)
@param[out] valsX Array to hold coordinate values for the X-axis (lon or x)
@param[out] valsYBnds Array to hold coordinate values for the
    bounds of the Y-axis (lat_bnds or y_bnds)
@param[out] valsXBnds Array to hold coordinate values for the
    bounds of the X-axis (lon_bnds or x_bnds)
@param[out] domVals Array to hold all values for the domain variable
@param[out] LogInfo Holds information on warnings and errors
*/
static void alloc_netCDF_domain_vars(
    Bool domTypeIsSite,
    size_t nSUIDs,
    unsigned int numY,
    unsigned int numX,
    double **valsY,
    double **valsX,
    double **valsYBnds,
    double **valsXBnds,
    unsigned int **domVals,
    LOG_INFO *LogInfo
) {

    double **vars[] = {valsY, valsX};
    double **bndsVars[] = {valsYBnds, valsXBnds};
    const unsigned int numVars = 2;
    const unsigned int numBnds = 2;
    unsigned int varNum;
    unsigned int bndVarNum;
    unsigned int numVals;

    for (varNum = 0; varNum < numVars; varNum++) {
        numVals = (varNum % 2 == 0) ? numY : numX;
        *(vars[varNum]) = (double *) Mem_Malloc(
            numVals * sizeof(double), "alloc_netCDF_domain_vars", LogInfo
        );
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }
    }

    if (!domTypeIsSite) {
        for (bndVarNum = 0; bndVarNum < numBnds; bndVarNum++) {
            numVals = (bndVarNum % 2 == 0) ? numY : numX;

            *(bndsVars[bndVarNum]) = (double *) Mem_Malloc(
                (size_t) (numVals * numBnds) * sizeof(double),
                "alloc_netCDF_domain_vars",
                LogInfo
            );

            if (LogInfo->stopRun) {
                return; // Exit function prematurely due to error
            }
        }
    }

    *domVals = (unsigned int *) Mem_Malloc(
        nSUIDs * sizeof(unsigned int), "alloc_netCDF_domain_vars", LogInfo
    );
}

/**
@brief Helper function to `fill_domain_netCDF_vars()` to free memory
that was allocated for the domain netCDF file variable values

@param[out] valsY Array to hold coordinate values for the Y-axis (lat or y)
@param[out] valsX Array to hold coordinate values for the X-axis (lon or x)
@param[out] valsYBnds Array to hold coordinate values for the
    bounds of the Y-axis (lat_bnds or y_bnds)
@param[out] valsXBnds Array to hold coordinate values for the
    bounds of the X-axis (lon_bnds or x_bnds)
@param[out] domVals Array to hold all values for the domain variable
*/
static void dealloc_netCDF_domain_vars(
    double **valsY,
    double **valsX,
    double **valsYBnds,
    double **valsXBnds,
    unsigned int **domVals
) {

    const int numVars = 4;
    double **vars[] = {valsY, valsX, valsYBnds, valsXBnds};
    int varNum;

    for (varNum = 0; varNum < numVars; varNum++) {
        if (!isnull(*vars[varNum])) {
            free(*vars[varNum]);
        }
    }

    if (!isnull(domVals)) {
        free(*domVals);
    }
}

/**
@brief Determine if a given CRS name is wgs84

@param[in] crs_name Name of the CRS to test
*/
static Bool is_wgs84(char *crs_name) {
    const int numPosSyns = 5;
    static char *wgs84_synonyms[] = {
        (char *) "WGS84",
        (char *) "WGS 84",
        (char *) "EPSG:4326",
        (char *) "WGS_1984",
        (char *) "World Geodetic System 1984"
    };

    for (int index = 0; index < numPosSyns; index++) {
        if (Str_CompareI(crs_name, wgs84_synonyms[index]) == 0) {
            return swTRUE;
        }
    }

    return swFALSE;
}

/**
@brief Fill horizontal coordinate variables, "domain"
(or another user-specified name) variable and "sites" (if applicable)
within the domain netCDF

@note A more descriptive explanation of the scenarios to write out the
values of a variable would be (names are user-provided, so the ones below
are not hard-coded)

CRS bounding box - geographic
    - Domain type "xy" (primary CRS - geographic & projected)
        - Write out values for "lat", "lat_bnds", "lon", and "lon_bnds"
    - Domain type "s" (primary CRS - geographic & projected)
        - Write out values for "site", "lat", and "lon"

CRS bounding box - projected
    - Domain type "xy" (primary CRS - geographic)
        - Cannot occur
    - Domain type "xy" (primary CRS - projected)
        - Write out values for "y", "y_bnds", "x", and "x_bnds"
    - Domain type "s" (primary CRS - geographic)
        - Cannot occur
    - Domain type "s" (primary CRS - projected)
        - Write out values for "site", "y", and "x"

While all scenarios fill the domain variable

@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
    temporal/spatial information for a set of simulation runs
@param[in] domFileID Domain netCDF file identifier
@param[in] domID Identifier of the "domain" (or another user-specified name)
    variable
@param[in] siteID Identifier of the "site" variable within the given netCDF
    (if the variable exists)
@param[in] YVarID Variable identifier of the Y-axis horizontal coordinate
    variable (lat or y)
@param[in] XVarID Variable identifier of the X-axis horizontal coordinate
    variable (lon or x)
@param[in] YBndsID Variable identifier of the Y-axis horizontal coordinate
    bounds variable (lat_bnds or y_bnds)
@param[in] XVarID Variable identifier of the X-axis horizontal coordinate
    bounds variable (lon_bnds or x_bnds)
@param[out] LogInfo Holds information on warnings and errors
*/
static void fill_domain_netCDF_vals(
    SW_DOMAIN *SW_Domain,
    int domFileID,
    int domID,
    int siteID,
    int YVarID,
    int XVarID,
    int YBndsID,
    int XBndsID,
    LOG_INFO *LogInfo
) {

    unsigned int suidNum;
    unsigned int gridNum = 0;
    unsigned int *domVals = NULL;
    unsigned int bndsIndex;
    double *valsY = NULL;
    double *valsX = NULL;
    double *valsYBnds = NULL;
    double *valsXBnds = NULL;
    size_t start[] = {0, 0};
    size_t domCount[2]; // domCount: 2 - [#lat dim, #lon dim] or [#sites, 0]
    size_t fillCountY[1];
    size_t fillCountX[1];
    size_t fillCountYBnds[] = {SW_Domain->nDimY, 2};
    size_t fillCountXBnds[] = {SW_Domain->nDimX, 2};
    double resY;
    double resX;
    unsigned int numX =
        (SW_Domain->isSimDomDiscrete) ? SW_Domain->nDimS : SW_Domain->nDimX;
    unsigned int numY =
        (SW_Domain->isSimDomDiscrete) ? SW_Domain->nDimS : SW_Domain->nDimY;

    int fillVarIDs[4] = {YVarID, XVarID};    // Fill other slots later if needed
    double **fillVals[4] = {&valsY, &valsX}; // Fill other slots later if needed
    size_t *fillCounts[] = {
        fillCountY, fillCountX, fillCountYBnds, fillCountXBnds
    };
    int numVars;
    int varNum;

    alloc_netCDF_domain_vars(
        SW_Domain->isSimDomDiscrete,
        SW_Domain->nSUIDs,
        numY,
        numX,
        &valsY,
        &valsX,
        &valsYBnds,
        &valsXBnds,
        &domVals,
        LogInfo
    );
    if (LogInfo->stopRun) {
        goto freeMem; // Exit function prematurely due to error
    }

    for (suidNum = 0; suidNum < SW_Domain->nSUIDs; suidNum++) {
        domVals[suidNum] = suidNum + 1;
    }

    // --- Setup domain size, number of variables to fill, fill values,
    // fill variable IDs, and horizontal coordinate variables for the section
    // `Write out all values to file`
    if (SW_Domain->isSimDomDiscrete) {
        // Handle variables differently due to domain being 1D (sites)
        fillCountY[0] = SW_Domain->nDimS;
        fillCountX[0] = SW_Domain->nDimS;
        domCount[0] = SW_Domain->nDimS;
        domCount[1] = 0;
        numVars = 2;

        // Sites are filled with the same values as the domain variable
        SW_NC_write_vals(
            &siteID, domFileID, NULL, (void *) domVals, start, domCount, LogInfo
        );

        if (LogInfo->stopRun) {
            goto freeMem; // Exit function prematurely due to error
        }

    } else {
        domCount[1] = fillCountX[0] = SW_Domain->nDimX;
        domCount[0] = fillCountY[0] = SW_Domain->nDimY;
        numVars = 4;

        fillVals[2] = &valsYBnds;
        fillVals[3] = &valsXBnds;
        fillVarIDs[2] = YBndsID;
        fillVarIDs[3] = XBndsID;
    }

    // --- Fill horizontal coordinate values

    // Calculate resolution for y and x and allocate value arrays
    resY = (SW_Domain->max_y - SW_Domain->min_y) / numY;
    resX = (SW_Domain->max_x - SW_Domain->min_x) / numX;

    // Generate/fill the horizontal coordinate variable values
    // These values are within a bounding box given by the user
    // I.e., lat values are within [ymin, ymax] and lon are within [xmin, xmax]
    // bounds are ordered consistently with the associated coordinate
    for (gridNum = 0; gridNum < numX; gridNum++) {
        valsX[gridNum] = SW_Domain->min_x + (gridNum + .5) * resX;

        if (!SW_Domain->isSimDomDiscrete) {
            bndsIndex = gridNum * 2;
            valsXBnds[bndsIndex] = SW_Domain->min_x + gridNum * resX;
            valsXBnds[bndsIndex + 1] = SW_Domain->min_x + (gridNum + 1) * resX;
        }
    }

    for (gridNum = 0; gridNum < numY; gridNum++) {
        valsY[gridNum] = SW_Domain->min_y + (gridNum + .5) * resY;

        if (!SW_Domain->isSimDomDiscrete) {
            bndsIndex = gridNum * 2;
            valsYBnds[bndsIndex] = SW_Domain->min_y + gridNum * resY;
            valsYBnds[bndsIndex + 1] = SW_Domain->min_y + (gridNum + 1) * resY;
        }
    }

    // --- Write out all values to file
    for (varNum = 0; varNum < numVars; varNum++) {
        SW_NC_write_vals(
            &fillVarIDs[varNum],
            domFileID,
            NULL,
            *fillVals[varNum],
            start,
            fillCounts[varNum],
            LogInfo
        );

        if (LogInfo->stopRun) {
            goto freeMem; // Exit function prematurely due to error
        }
    }

    // Fill domain variable with SUIDs
    SW_NC_write_vals(
        &domID, domFileID, NULL, domVals, start, domCount, LogInfo
    );

// Free allocated memory
freeMem:
    dealloc_netCDF_domain_vars(
        &valsY, &valsX, &valsYBnds, &valsXBnds, &domVals
    );
}

/**
@brief Fill the variable "domain" with it's attributes

@param[in] domainVarName User-specified domain variable name
@param[in,out] domID Identifier of the "domain"
    (or another user-specified name) variable
@param[in] domDims Set dimensions for the domain variable
@param[in] readinGeoYName User-provided geographical y-axis name
@param[in] readinGeoXName User-provided geographical x-axis name
@param[in] readinProjYName User-provided projected y-axis name
@param[in] readinProjXName User-provided projected x-axis name
@param[in] domFileID Domain netCDF file identifier
@param[in] nDomainDims Number of dimensions the domain variable will have
@param[in] primCRSIsGeo Specifies if the current CRS type is geographic
@param[in] deflateLevel Level of deflation that will be used for the created
variable
@param[out] LogInfo Holds information on warnings and errors
*/
static void fill_domain_netCDF_domain(
    const char *domainVarName,
    int *domVarID,
    int domDims[],
    const char *readinGeoYName,
    const char *readinGeoXName,
    const char *readinProjYName,
    const char *readinProjXName,
    int domFileID,
    int nDomainDims,
    Bool primCRSIsGeo,
    int deflateLevel,
    LOG_INFO *LogInfo
) {

    char *gridMapVal = (primCRSIsGeo) ?
                           (char *) "crs_geogsc" :
                           (char *) "crs_projsc: %s %s crs_geogsc: %s %s";

    char *coordVal = (char *) "%s %s";

    const char *strAttNames[] = {
        "long_name", "units", "grid_mapping", "coordinates"
    };

    char gridMapStr[MAX_FILENAMESIZE] = "\0";
    char coordStr[MAX_FILENAMESIZE] = "\0";
    const char *strAttVals[] = {"simulation domain", "1", gridMapVal, coordVal};
    unsigned int uintFillVal = NC_FILL_UINT;

    int attNum;
    const int numAtts = 4;

    /* Fill dynamic coordinate names and replace them in `strAttNames` */
    (void) snprintf(
        coordStr, MAX_FILENAMESIZE, coordVal, readinGeoYName, readinGeoXName
    );
    strAttVals[numAtts - 1] = coordStr;

    if (!primCRSIsGeo) {
        (void) snprintf(
            gridMapStr,
            MAX_FILENAMESIZE,
            gridMapVal,
            readinProjXName,
            readinProjYName,
            readinGeoYName,
            readinGeoXName
        );
        strAttVals[numAtts - 2] = gridMapStr;
    }

    SW_NC_create_netCDF_var(
        domVarID,
        domainVarName,
        domDims,
        &domFileID,
        NC_UINT,
        nDomainDims,
        NULL,
        deflateLevel,
        LogInfo
    );

    SW_NC_write_att(
        "_FillValue",
        (void *) &uintFillVal,
        *domVarID,
        domFileID,
        1,
        NC_UINT,
        LogInfo
    );
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }

    // Write all attributes to the domain variable
    for (attNum = 0; attNum < numAtts; attNum++) {
        SW_NC_write_string_att(
            strAttNames[attNum],
            strAttVals[attNum],
            *domVarID,
            domFileID,
            LogInfo
        );

        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }
    }
}

/**
@brief Fill the domain netCDF file with variables that are for domain type "s"

@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
    temporal/spatial information for a set of simulation runs
@param[in] domFileID Domain netCDF file ID
@param[out] sDimID 'site' dimension identifier
@param[out] sVarID 'site' variable identifier
@param[out] YVarID Variable identifier of the Y-axis horizontal coordinate
    variable (lat or y)
@param[out] XVarID Variable identifier of the X-axis horizontal coordinate
    variable (lon or x)
@param[in] deflateLevel Level of deflation that will be used for the created
variable
@param[out] LogInfo Holds information on warnings and errors
*/
static void fill_domain_netCDF_s(
    SW_DOMAIN *SW_Domain,
    int *domFileID,
    int *sDimID,
    int *sVarID,
    int *YVarID,
    int *XVarID,
    int deflateLevel,
    LOG_INFO *LogInfo
) {

    SW_NETCDF_OUT *netCDFOutput = &SW_Domain->OutDom.netCDFOutput;

    /* Get latitude/longitude names that were read-in from input file */
    char *readinGeoYName = SW_Domain->OutDom.netCDFOutput.geo_YAxisName;
    char *readinGeoXName = SW_Domain->OutDom.netCDFOutput.geo_XAxisName;
    char *readinProjYName = SW_Domain->OutDom.netCDFOutput.proj_YAxisName;
    char *readinProjXName = SW_Domain->OutDom.netCDFOutput.proj_XAxisName;
    char *siteName = SW_Domain->OutDom.netCDFOutput.siteName;

    char *geo_long_name = netCDFOutput->crs_geogsc.long_name;
    char *proj_long_name = netCDFOutput->crs_projsc.long_name;
    Bool primCRSIsGeo = netCDFOutput->primary_crs_is_geographic;
    char *units = netCDFOutput->crs_projsc.units;

    const int numSiteAtt = 3;
    const int numLatAtt = 4;
    const int numLonAtt = 4;
    const int numYAtt = 3;
    const int numXAtt = 3;
    // numVarsToWrite: Do or do not write "x" and "y"
    int numVarsToWrite = (primCRSIsGeo) ? 3 : 5;
    const char *attNames[][4] = {
        {"long_name", "units", "cf_role"},
        {"long_name", "standard_name", "units", "axis"},
        {"long_name", "standard_name", "units", "axis"},
        {"long_name", "standard_name", "units"},
        {"long_name", "standard_name", "units"}
    };

    const char *attVals[][4] = {
        {"simulation site", "1", "timeseries_id"},
        {"latitude", "latitude", "degree_north", "Y"},
        {"longitude", "longitude", "degree_east", "X"},
        {"y coordinate of projection", "projection_y_coordinate", units},
        {"x coordinate of projection", "projection_x_coordinate", units}
    };

    const char *varNames[] = {
        siteName,
        readinGeoYName,
        readinGeoXName,
        readinProjYName,
        readinProjXName
    };
    int varIDs[5]; // 5 - Maximum number of variables to create
    const int numAtts[] = {numSiteAtt, numLatAtt, numLonAtt, numYAtt, numXAtt};

    int varNum;
    int attNum;
    int ncType;

    SW_NC_create_netCDF_dim(
        siteName, SW_Domain->nDimS, domFileID, sDimID, LogInfo
    );
    if (LogInfo->stopRun) {
        return; // Exit prematurely due to error
    }

    // Create all variables above (may or may not include "x" and "y")
    // Then fill them with their respective attributes
    for (varNum = 0; varNum < numVarsToWrite; varNum++) {
        /* Make sure the "site" variable is an unsigned integer */
        ncType = (varNum == 0) ? NC_UINT : NC_DOUBLE;

        SW_NC_create_netCDF_var(
            &varIDs[varNum],
            varNames[varNum],
            sDimID,
            domFileID,
            ncType,
            1,
            NULL,
            deflateLevel,
            LogInfo
        );
        if (LogInfo->stopRun) {
            return; // Exit prematurely due to error
        }

        for (attNum = 0; attNum < numAtts[varNum]; attNum++) {
            SW_NC_write_string_att(
                attNames[varNum][attNum],
                attVals[varNum][attNum],
                varIDs[varNum],
                *domFileID,
                LogInfo
            );
            if (LogInfo->stopRun) {
                return; // Exit function prematurely due to error
            }
        }
    }

    // Set site variable ID and lat/lon IDs created above depending on
    // which CRS long_name matches "crs_bbox"
    *sVarID = varIDs[0];

    if (Str_CompareI(SW_Domain->crs_bbox, geo_long_name) == 0 ||
        (is_wgs84(SW_Domain->crs_bbox) && is_wgs84(geo_long_name))) {

        *YVarID = varIDs[1]; // lat
        *XVarID = varIDs[2]; // lon
    } else if (!primCRSIsGeo &&
               Str_CompareI(SW_Domain->crs_bbox, proj_long_name) == 0) {

        *YVarID = varIDs[3]; // y
        *XVarID = varIDs[4]; // x
    } else {
        LogError(
            LogInfo,
            LOGERROR,
            "The given bounding box name within the domain "
            "input file does not match either the geographic or projected "
            "CRS (if provided) in the netCDF attributes file. Please "
            "make sure the bounding box name matches the desired "
            "CRS 'long_name' that is to be filled."
        );
    }
}

/*
@brief Allocate the bound variables for the domain file when domain is "xy"

@param[out] bndNames Resulting bound names following the naming scheme "*_bnds"
@param[in] yName Read-in latitude/y-axis name
@param[in] xName Read-in longitude/x-axis name
@param[out] LogInfo Holds information on warnings and errors
*/
static void create_bnd_names(
    char bndNames[][MAX_FILENAMESIZE],
    const char *yName,
    const char *xName,
    LOG_INFO *LogInfo
) {

    int scanRes = 0;
    int varNum;
    const int numVars = 2;
    const char *const writeBndsNames[] = {yName, xName};

    for (varNum = 0; varNum < numVars; varNum++) {
        scanRes = snprintf(
            bndNames[varNum],
            MAX_FILENAMESIZE,
            "%s_bnds",
            writeBndsNames[varNum]
        );
        if (scanRes < 0 || scanRes >= (int) sizeof bndNames[varNum]) {
            LogError(
                LogInfo,
                LOGERROR,
                "Failed to create the bounds variable for '%s'.",
                writeBndsNames[varNum]
            );
            return; /* Exit function prematurely due to error */
        }
    }
}

/**
@brief Fill the domain netCDF file with variables that are for domain type
"xy", other in other words, gridded

@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
    temporal/spatial information for a set of simulation runs
@param[in] domFileID Domain netCDF file ID
@param[out] YDimID Dimension identifier of the Y-axis horizontal coordinate
    dimension (lat or y)
@param[out] XVarID Dimension identifier of the X-axis horizontal coordinate
    dimension (lon or x)
@param[out] YVarID Variable identifier of the Y-axis horizontal coordinate
    variable (lat or y)
@param[out] XVarID Variable identifier of the X-axis horizontal coordinate
    variable (lon or x)
@param[out] YBndsID Variable identifier of the Y-axis horizontal coordinate
    bounds variable (lat_bnds or y_bnds)
@param[out] XVarID Variable identifier of the X-axis horizontal coordinate
    bounds variable (lon_bnds or x_bnds)
@param[in] deflateLevel Level of deflation that will be used for the created
variable
@param[out] LogInfo Holds information on warnings and errors
*/
static void fill_domain_netCDF_gridded(
    SW_DOMAIN *SW_Domain,
    int *domFileID,
    int *YDimID,
    int *XDimID,
    int *YVarID,
    int *XVarID,
    int *YBndsID,
    int *XBndsID,
    int deflateLevel,
    LOG_INFO *LogInfo
) {

    char *geo_long_name = SW_Domain->OutDom.netCDFOutput.crs_geogsc.long_name;
    char *proj_long_name = SW_Domain->OutDom.netCDFOutput.crs_projsc.long_name;
    Bool primCRSIsGeo =
        SW_Domain->OutDom.netCDFOutput.primary_crs_is_geographic;
    char *units = SW_Domain->OutDom.netCDFOutput.crs_projsc.units;

    /* Get latitude/longitude names that were read-in from input file */
    char *readinGeoYName = SW_Domain->OutDom.netCDFOutput.geo_YAxisName;
    char *readinGeoXName = SW_Domain->OutDom.netCDFOutput.geo_XAxisName;
    char *readinProjYName = SW_Domain->OutDom.netCDFOutput.proj_YAxisName;
    char *readinProjXName = SW_Domain->OutDom.netCDFOutput.proj_XAxisName;

    int bndsID = 0;
    int bndVarDims[2]; // Used for bound variables in the netCDF file
    int dimNum;
    int varNum;
    int attNum;

    const int numVars = (primCRSIsGeo) ? 2 : 4; // lat/lon or lat/lon + x/y vars
    const char *varNames[] = {
        readinGeoYName, readinGeoXName, readinProjYName, readinProjXName
    };
    char bndVarNames[2][MAX_FILENAMESIZE] = {"\0"};
    const char *varAttNames[][5] = {
        {"long_name", "standard_name", "units", "axis", "bounds"},
        {"long_name", "standard_name", "units", "axis", "bounds"},
        {"long_name", "standard_name", "units", "bounds"},
        {"long_name", "standard_name", "units", "bounds"}
    };

    const char *varAttVals[][5] = {
        {"latitude", "latitude", "degree_north", "Y", "lat_bnds"},
        {"longitude", "longitude", "degree_east", "X", "lon_bnds"},
        {"y coordinate of projection",
         "projection_y_coordinate",
         units,
         "y_bnds"},
        {"x coordinate of projection",
         "projection_x_coordinate",
         units,
         "x_bnds"}
    };
    int numLatAtt = (primCRSIsGeo) ? 5 : 4;
    int numLonAtt = (primCRSIsGeo) ? 5 : 4;
    int numYAtt = 4;
    int numXAtt = 4;
    int numAtts[] = {numLatAtt, numLonAtt, numYAtt, numXAtt};

    const int numDims = 3;
    const char *YDimName = (primCRSIsGeo) ? readinGeoYName : readinProjYName;
    const char *XDimName = (primCRSIsGeo) ? readinGeoXName : readinProjXName;

    const char *dimNames[] = {YDimName, XDimName, "bnds"};
    const size_t dimVals[] = {SW_Domain->nDimY, SW_Domain->nDimX, 2};
    int *createDimIDs[] = {YDimID, XDimID, &bndsID};
    int dimIDs[] = {0, 0, 0};
    int dimIDIndex;

    int varIDs[4];
    int varBndIDs[4];

    create_bnd_names(bndVarNames, YDimName, XDimName, LogInfo);
    if (LogInfo->stopRun) {
        return; /* Exit function prematurely due to error */
    }

    if (primCRSIsGeo) {
        varAttVals[0][4] = bndVarNames[0];
        varAttVals[1][4] = bndVarNames[1];
    } else {
        varAttVals[2][4] = bndVarNames[0];
        varAttVals[3][4] = bndVarNames[1];
    }

    // Create dimensions
    for (dimNum = 0; dimNum < numDims; dimNum++) {
        SW_NC_create_netCDF_dim(
            dimNames[dimNum],
            dimVals[dimNum],
            domFileID,
            createDimIDs[dimNum],
            LogInfo
        );
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }

        dimIDs[dimNum] = *createDimIDs[dimNum];
    }

    // Create variables - lat/lon and (if the primary CRS is
    // not geographic) y/x along with the corresponding *_bnds variable
    bndVarDims[1] = bndsID; // Set the second dimension of variable to bounds

    for (varNum = 0; varNum < numVars; varNum++) {
        dimIDIndex = varNum % 2; // 2 - get lat/lon dim ids only, not bounds

        SW_NC_create_netCDF_var(
            &varIDs[varNum],
            varNames[varNum],
            (!primCRSIsGeo && varNum < 2) ? dimIDs : &dimIDs[dimIDIndex],
            domFileID,
            NC_DOUBLE,
            (!primCRSIsGeo && varNum < 2) ? 2 : 1,
            NULL,
            deflateLevel,
            LogInfo
        );
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }

        // Set the first dimension of the variable
        if (varNum < 2) {
            bndVarDims[0] = dimIDs[dimIDIndex];

            SW_NC_create_netCDF_var(
                &varBndIDs[varNum],
                bndVarNames[varNum],
                bndVarDims,
                domFileID,
                NC_DOUBLE,
                2,
                NULL,
                deflateLevel,
                LogInfo
            );
            if (LogInfo->stopRun) {
                return; // Exit function prematurely due to error
            }
        }

        // Fill attributes
        for (attNum = 0; attNum < numAtts[varNum]; attNum++) {
            SW_NC_write_string_att(
                varAttNames[varNum][attNum],
                varAttVals[varNum][attNum],
                varIDs[varNum],
                *domFileID,
                LogInfo
            );
            if (LogInfo->stopRun) {
                return; // Exit function prematurely due to error
            }
        }
    }

    // Set lat/lon IDs created above depending on which CRS long_name
    // matches "crs_bbox"
    *YBndsID = varBndIDs[0]; /* lat_bnds/y_bnds */
    *XBndsID = varBndIDs[1]; /* lon_bnds/x_bnds */

    if (Str_CompareI(SW_Domain->crs_bbox, geo_long_name) == 0 ||
        (is_wgs84(SW_Domain->crs_bbox) && is_wgs84(geo_long_name))) {

        *YVarID = varIDs[0]; // lat
        *XVarID = varIDs[1]; // lon
    } else if (!primCRSIsGeo &&
               Str_CompareI(SW_Domain->crs_bbox, proj_long_name) == 0) {

        *YVarID = varIDs[2]; // y
        *XVarID = varIDs[3]; // x
    } else {
        LogError(
            LogInfo,
            LOGERROR,
            "The given bounding box name within the domain "
            "input file does not match either the geographic or projected "
            "CRS (if provided) in the netCDF attributes file. Please "
            "make sure the bounding box name matches the desired "
            "CRS 'long_name' that is to be filled."
        );
    }
}

/**
@brief Fill the given netCDF with global attributes

@param[in] SW_netCDFOut Constant netCDF output file information
@param[in] ncFileID Identifier of the open netCDF file to write all information
@param[in] isSimDomDiscrete Is simulation domain discrete (site-based)?
    Otherwise, the simulation domain is gridded.
@param[in] freqAtt Value of a global attribute "frequency"
    * fixed (no time): "fx"
    * has time: "day", "week", "month", "season", or "year"
@param[in] isInputFile Specifies if the file being written to is input
@param[out] LogInfo Holds information on warnings and errors
*/
static void fill_netCDF_with_global_atts(
    SW_NETCDF_OUT *SW_netCDFOut,
    const int *ncFileID,
    Bool isSimDomDiscrete,
    const char *freqAtt,
    Bool isInputFile,
    LOG_INFO *LogInfo
) {

    char sourceStr[40]; // 40 - valid size of the SOILWAT2 global `SW2_VERSION`
                        // + "SOILWAT2"
    char creationDateStr[21]; // 21 - valid size to hold a string of format
                              // YYYY-MM-DDTHH:MM:SSZ

    int attNum;
    const int numGlobAtts = 15;
    const char *attNames[] = {
        "title",
        "author",
        "institution",
        "comment",
        "coordinate_system",
        "Conventions",
        "source",
        "source_id",
        "further_info_url",
        "creation_date",
        "history",
        "product",
        "frequency",
        "time_coverage_resolution",
        "featureType"
    };

    const char *productStr = (isInputFile) ? "model-input" : "model-output";
    // Use "time_coverage_resolution" only if freqAtt is not "fx"
    const char *timeResStr = SW_NC_time_coverage_resolution(freqAtt);
    // Use "featureType" only if isSimDomDiscrete
    const char *featureTypeStr = NULL;
    if (isSimDomDiscrete) {
        featureTypeStr = (strcmp(freqAtt, "fx") == 0) ? "point" : "timeSeries";
    }

    const char *attVals[] = {
        SW_netCDFOut->title,
        SW_netCDFOut->author,
        SW_netCDFOut->institution,
        SW_netCDFOut->comment,
        SW_netCDFOut->coordinate_system,
        "CF-1.10",
        sourceStr,
        "SOILWAT2",
        "https://github.com/DrylandEcology/SOILWAT2",
        creationDateStr,
        "No revisions.",
        productStr,
        freqAtt,
        timeResStr,
        featureTypeStr
    };

    // Fill `sourceStr` and `creationDateStr`
    (void) snprintf(sourceStr, 40, "SOILWAT2%s", SW2_VERSION);
    timeStringISO8601(creationDateStr, sizeof creationDateStr);

    // Write out the necessary global attributes that are listed above
    // (skip attributes that do not apply)
    for (attNum = 0; attNum < numGlobAtts; attNum++) {
        if (isnull(attVals[attNum])) {
            continue;
        }

        SW_NC_write_string_att(
            attNames[attNum], attVals[attNum], NC_GLOBAL, *ncFileID, LogInfo
        );
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }
    }
}

/**
@brief Fill the desired netCDF with a projected CRS

@param[in] crs_geogsc Struct of type SW_CRS that holds all information
    regarding to the CRS type "geographic"
@param[in] ncFileID Identifier of the open netCDF file to write all information
@param[in] coord_sys Name of the coordinate system being used
@param[in] geo_id Projected CRS variable identifier within the netCDF we are
    writing to
@param[out] LogInfo Holds information on warnings and errors
*/
static void fill_netCDF_with_geo_CRS_atts(
    SW_CRS *crs_geogsc,
    const int *ncFileID,
    char *coord_sys,
    int geo_id,
    LOG_INFO *LogInfo
) {

    int attNum;
    int numStrAtts = 3;
    int numDoubleAtts = 3;
    const int numValsToWrite = 1;
    const char *strAttNames[] = {"grid_mapping_name", "long_name", "crs_wkt"};
    const char *doubleAttNames[] = {
        "longitude_of_prime_meridian", "semi_major_axis", "inverse_flattening"
    };
    const char *strAttVals[] = {
        crs_geogsc->grid_mapping_name,
        crs_geogsc->long_name,
        crs_geogsc->crs_wkt
    };
    const double *doubleAttVals[] = {
        &crs_geogsc->longitude_of_prime_meridian,
        &crs_geogsc->semi_major_axis,
        &crs_geogsc->inverse_flattening
    };

    if (strcmp(coord_sys, "Absent") == 0) {
        // Only write out `grid_mapping_name`
        SW_NC_write_string_att(
            strAttNames[0], strAttVals[0], geo_id, *ncFileID, LogInfo
        );
    } else {
        // Write out all attributes
        for (attNum = 0; attNum < numStrAtts; attNum++) {
            SW_NC_write_string_att(
                strAttNames[attNum],
                strAttVals[attNum],
                geo_id,
                *ncFileID,
                LogInfo
            );
            if (LogInfo->stopRun) {
                return; // Exit function prematurely due to error
            }
        }

        for (attNum = 0; attNum < numDoubleAtts; attNum++) {
            SW_NC_write_att(
                doubleAttNames[attNum],
                (void *) doubleAttVals[attNum],
                geo_id,
                *ncFileID,
                numValsToWrite,
                NC_DOUBLE,
                LogInfo
            );
            if (LogInfo->stopRun) {
                return; // Exit function prematurely due to error
            }
        }
    }
}

/**
@brief Fill the desired netCDF with a projected CRS

@param[in] crs_projsc Struct of type SW_CRS that holds all information
    regarding to the CRS type "projected"
@param[in] ncFileID Identifier of the open netCDF file to write all information
@param[in] proj_id Projected CRS variable identifier within the netCDF we are
    writing to
@param[out] LogInfo Holds information on warnings and errors
*/
static void fill_netCDF_with_proj_CRS_atts(
    SW_CRS *crs_projsc, const int *ncFileID, int proj_id, LOG_INFO *LogInfo
) {

    const int numStrAtts = 5;
    const int numDoubleAtts = 8;
    int strAttNum;
    int doubleAttNum;
    int numValsToWrite;
    const char *strAttNames[] = {
        "long_name", "grid_mapping_name", "datum", "units", "crs_wkt"
    };
    const char *doubleAttNames[] = {
        "standard_parallel",
        "longitude_of_central_meridian",
        "latitude_of_projection_origin",
        "false_easting",
        "false_northing",
        "longitude_of_prime_meridian",
        "semi_major_axis",
        "inverse_flattening"
    };

    const char *strAttVals[] = {
        crs_projsc->long_name,
        crs_projsc->grid_mapping_name,
        crs_projsc->datum,
        crs_projsc->units,
        crs_projsc->crs_wkt
    };
    const double *doubleAttVals[] = {
        crs_projsc->standard_parallel,
        &crs_projsc->longitude_of_central_meridian,
        &crs_projsc->latitude_of_projection_origin,
        &crs_projsc->false_easting,
        &crs_projsc->false_northing,
        &crs_projsc->longitude_of_prime_meridian,
        &crs_projsc->semi_major_axis,
        &crs_projsc->inverse_flattening
    };

    for (strAttNum = 0; strAttNum < numStrAtts; strAttNum++) {
        SW_NC_write_string_att(
            strAttNames[strAttNum],
            strAttVals[strAttNum],
            proj_id,
            *ncFileID,
            LogInfo
        );
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }
    }

    for (doubleAttNum = 0; doubleAttNum < numDoubleAtts; doubleAttNum++) {
        if (doubleAttNum == 0 && isnan(crs_projsc->standard_parallel[0])) {
            continue; // Projection without standard parallel
        }

        numValsToWrite =
            (doubleAttNum > 0 || isnan(crs_projsc->standard_parallel[1])) ? 1 :
                                                                            2;

        SW_NC_write_att(
            doubleAttNames[doubleAttNum],
            (void *) doubleAttVals[doubleAttNum],
            proj_id,
            *ncFileID,
            numValsToWrite,
            NC_DOUBLE,
            LogInfo
        );
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }
    }
}

/**
@brief Wrapper function to fill a netCDF with all the invariant information
i.e., global attributes (including time created) and CRS information
(including the creation of these variables)

@param[in] SW_netCDFOut Constant netCDF output file information
@param[in] isSimDomDiscrete Is simulation domain discrete (site-based)?
    Otherwise, the simulation domain is gridded.
@param[in] ncFileID Identifier of the open netCDF file to write all information
@param[in] isInputFile Specifies whether the file being written to is input
@param[out] LogInfo Holds information on warnings and errors
*/
static void fill_netCDF_with_invariants(
    SW_NETCDF_OUT *SW_netCDFOut,
    Bool isSimDomDiscrete,
    int *ncFileID,
    Bool isInputFile,
    LOG_INFO *LogInfo
) {

    int geo_id = 0;
    int proj_id = 0;
    const char *fx = "fx";

    /* Do not deflate crs_geogsc */
    SW_NC_create_netCDF_var(
        &geo_id, "crs_geogsc", NULL, ncFileID, NC_BYTE, 0, NULL, 0, LogInfo
    );
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }

    // Geographic CRS attributes
    fill_netCDF_with_geo_CRS_atts(
        &SW_netCDFOut->crs_geogsc,
        ncFileID,
        SW_netCDFOut->coordinate_system,
        geo_id,
        LogInfo
    );
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }

    // Projected CRS variable/attributes
    if (!SW_netCDFOut->primary_crs_is_geographic) {

        /* Do not deflate crs_projsc */
        SW_NC_create_netCDF_var(
            &proj_id, "crs_projsc", NULL, ncFileID, NC_BYTE, 0, NULL, 0, LogInfo
        );
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }

        fill_netCDF_with_proj_CRS_atts(
            &SW_netCDFOut->crs_projsc, ncFileID, proj_id, LogInfo
        );
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }
    }

    // Write global attributes
    fill_netCDF_with_global_atts(
        SW_netCDFOut, ncFileID, isSimDomDiscrete, fx, isInputFile, LogInfo
    );
}

/**
@brief Dynamically get the value of the attribute '_FillValue' from the
domain variable

@param[in] domFileID Identifier of the domain file
@param[in] domVarID Identifier of the domain variable within the domain file
@param[out] LogInfo Holds information on warnings and errors
*/
static long get_dom_fill_value(int domFileID, int domVarID, LOG_INFO *LogInfo) {
    signed char byteVal;
    short twoByteVal;
    unsigned short uTwoByteVal;
    int fourByteVal;
    unsigned int uFourByteVal;
    float floatVal;
    double doubleVal;

    nc_type fillValType = 0;
    long result = 0;
    int callResult = NC_NOERR;

    SW_NC_get_att_type(
        domFileID, domVarID, "_FillValue", &fillValType, LogInfo
    );
    if (LogInfo->stopRun) {
        return (long) (NC_FILL_UINT);
    }

    switch (fillValType) {
    case NC_BYTE:
        callResult =
            nc_get_att_schar(domFileID, domVarID, "_FillValue", &byteVal);
        result = (long) byteVal;
        break;
    case NC_SHORT:
        callResult =
            nc_get_att_short(domFileID, domVarID, "_FillValue", &twoByteVal);
        result = (long) twoByteVal;
        break;
    case NC_USHORT:
        callResult =
            nc_get_att_ushort(domFileID, domVarID, "_FillValue", &uTwoByteVal);
        result = (long) uTwoByteVal;
        break;
    case NC_INT:
        callResult =
            nc_get_att_int(domFileID, domVarID, "_FillValue", &fourByteVal);
        result = (long) fourByteVal;
        break;
    case NC_UINT:
        callResult =
            nc_get_att_uint(domFileID, domVarID, "_FillValue", &uFourByteVal);
        result = (long) uFourByteVal;
        break;
    case NC_FLOAT:
        callResult =
            nc_get_att_float(domFileID, domVarID, "_FillValue", &floatVal);
        result = (long) floatVal;
        break;
    default: /* NC_DOUBLE */
        callResult =
            nc_get_att_double(domFileID, domVarID, "_FillValue", &doubleVal);
        result = (long) doubleVal;
        break;
    }

    if (callResult != NC_NOERR) {
        LogError(
            LogInfo,
            LOGERROR,
            "Failed to read '_FillValue' of the domain variable."
        );
        return (long) NC_FILL_UINT;
    }

    if (((fillValType == NC_DOUBLE && !EQ(fmod(doubleVal, 1.0), 0.0)) ||
         (fillValType == NC_FLOAT && !EQ(fmod(floatVal, 1.0), 0.0)))) {
        LogError(
            LogInfo,
            LOGERROR,
            "Domain variable attribute '_FillValue' must be a whole number "
            "when holding a floating-point type."
        );
    }

    return result;
}

/**
@brief Helper function to `SW_NCIN_create_progress()` to create one of the
two possible variables

@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
temporal/spatial information for a set of simulation runs
@param[in] progFileID Progress variable file identifier
@param[in] progVarID Progress variable ID within the "progFileID" netCDF
@param[in] progVarName Progress variable name
@param[in] progVarExists A flag specifying that the progress variable
exists
@param[out] LogInfo Holds information on warnings and errors
*/
static void create_prog_var(
    SW_DOMAIN *SW_Domain,
    int *progFileID,
    int *progVarID,
    const char *progVarName,
    Bool progVarExists,
    LOG_INFO *LogInfo
) {
    const Bool uTimeDim = swFALSE; // Doesn't matter for progress var
    const size_t dummyTimeChunkSize = 1;
    const size_t dummyLatChunkSize = 1;
    const size_t dummyLonChunkSize = 1;
    const Bool primCRSIsGeo =
        SW_Domain->OutDom.netCDFOutput.primary_crs_is_geographic;

    /* Progress status variable information */
    char coordStr[MAX_FILENAMESIZE] = "\0";
    char gridMapStr[MAX_FILENAMESIZE] = "\0";

    const char *projGridMap = "%s: %s %s %s: %s %s";
    const char *geoGridMap = SW_Domain->OutDom.netCDFOutput.crs_geogsc.crs_name;
    const char *coord = (char *) "%s %s";
    const char *grid_map = primCRSIsGeo ? geoGridMap : projGridMap;

    /* Get latitude/longitude names that were read-in from input file */
    char *readinGeoYName = (primCRSIsGeo) ?
                               SW_Domain->OutDom.netCDFOutput.geo_YAxisName :
                               SW_Domain->OutDom.netCDFOutput.proj_YAxisName;
    char *readinGeoXName = (primCRSIsGeo) ?
                               SW_Domain->OutDom.netCDFOutput.geo_XAxisName :
                               SW_Domain->OutDom.netCDFOutput.proj_XAxisName;
    const signed char flagVals[] = {PRGRSS_FAIL, PRGRSS_READY, PRGRSS_DONE};
    const char *flagMeanings =
        "simulation_error ready_to_simulate simulation_complete";
    const char *attNames[] = {
        "long_name", "units", "grid_mapping", "coordinates"
    };
    const char *attVals[] = {"simulation site statuses", "1", grid_map, coord};
    const int numAtts = 4;
    const double scaleFactor = 1.0; // Attribute not created
    const double addOffset = 0.0;   // Attribute not created

    // SW_NC_create_full_var/SW_NC_create_template
    // No time variable/dimension
    double startTime = 0;

    int numValsToWrite;

    /* Fill dynamic coordinate names */
    (void) snprintf(
        coordStr, MAX_FILENAMESIZE, coord, readinGeoYName, readinGeoXName
    );
    attVals[numAtts - 1] = coordStr;

    if (!primCRSIsGeo) {
        (void) snprintf(
            gridMapStr,
            MAX_FILENAMESIZE,
            grid_map,
            SW_Domain->OutDom.netCDFOutput.crs_projsc.crs_name,
            SW_Domain->OutDom.netCDFOutput.proj_XAxisName,
            SW_Domain->OutDom.netCDFOutput.proj_YAxisName,
            geoGridMap,
            readinGeoYName,
            readinGeoXName
        );

        attVals[numAtts - 2] = gridMapStr;
    }

    Bool useDefaultChunking = swTRUE;

    SW_NC_create_full_var(
        progFileID,
        SW_Domain->isSimDomDiscrete,
        uTimeDim,
        NC_BYTE,
        0, // timeSize
        0, // vertSize
        0, // pftSize
        dummyLatChunkSize,
        dummyLonChunkSize,
        dummyTimeChunkSize,
        progVarName,
        attNames,
        attVals,
        numAtts,
        swFALSE, // hasConsistentSoilLayerDepths
        0,       // posVerticalInBnds
        NULL,    // lyrDepths
        0,       // posTimeInBnds
        &startTime,
        scaleFactor,
        addOffset,
        0, // baseCalendarYear
        0, // startYr
        0, // pd
        SW_Domain->OutDom.netCDFOutput.deflateLevel,
        readinGeoYName,
        readinGeoXName,
        SW_Domain->OutDom.netCDFOutput.siteName,
        -1, // coordAttIndex
        useDefaultChunking,
        swTRUE, // addFillValueAttribute
        LogInfo
    );
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }

    SW_NC_get_var_identifier(*progFileID, progVarName, progVarID, LogInfo);
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }

    // If the progress existed before this function was called,
    // do not set the new attributes
    if (!progVarExists) {
        // Add attributes "flag_values" and "flag_meanings"
        numValsToWrite = 3;
        SW_NC_write_att(
            "flag_values",
            (void *) flagVals,
            *progVarID,
            *progFileID,
            numValsToWrite,
            NC_BYTE,
            LogInfo
        );
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }

        SW_NC_write_string_att(
            "flag_meanings", flagMeanings, *progVarID, *progFileID, LogInfo
        );
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }
    }
}

/**
@brief Fill the progress variable in the progress netCDF with values

@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
    temporal/spatial information for a set of simulation runs
@param[in,out] LogInfo Holds information on warnings and errors
*/
static void fill_prog_status_netCDF_vals(
    SW_DOMAIN *SW_Domain, LOG_INFO *LogInfo
) {

    int domVarID = SW_Domain->netCDFInput.ncDomVarIDs[vNCdom];
    int progVarID = SW_Domain->netCDFInput.ncDomVarIDs[vNCprogStatus];
    size_t nSUIDs = SW_Domain->nSUIDs;
    size_t nDimY = SW_Domain->nDimY;
    size_t nDimX = SW_Domain->nDimX;
    size_t nDimS = SW_Domain->nDimS;
    int progStatusFile = SW_Domain->SW_PathInputs.ncDomFileIDs[vNCprogStatus];
    int domFileID = SW_Domain->SW_PathInputs.ncDomFileIDs[vNCdom];
    size_t start[] = {0, 0};
    size_t count[] = {0, 0};
    size_t suid;

    long fillVal;

    long *readDomVals = NULL;
    signed char *vals = (signed char *) Mem_Malloc(
        nSUIDs * sizeof(signed char), "fill_prog_status_netCDF_vals", LogInfo
    );
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }

    fillVal = get_dom_fill_value(domFileID, domVarID, LogInfo);
    if (LogInfo->stopRun) {
        goto freeMem;
    }

    readDomVals = (long *) Mem_Malloc(
        nSUIDs * sizeof(long), "fill_prog_status_netCDF_vals", LogInfo
    );
    if (LogInfo->stopRun) {
        goto freeMem;
    }

    count[0] = SW_Domain->isSimDomDiscrete ? nDimS : nDimY;
    count[1] = SW_Domain->isSimDomDiscrete ? 0 : nDimX;

    // Values of the entire domain are in row-major order, i.e., ordered by suid
    if (nc_get_vara_long(domFileID, domVarID, start, count, readDomVals) !=
        NC_NOERR) {
        LogError(LogInfo, LOGERROR, "Could not read domain variable.");
        goto freeMem;
    }

    for (suid = 0; suid < nSUIDs; suid++) {
        vals[suid] =
            (readDomVals[suid] == fillVal) ? NC_FILL_BYTE : PRGRSS_READY;
    }

    SW_NC_write_vals(
        &progVarID, progStatusFile, "progress", vals, start, count, LogInfo
    );
    nc_sync(progStatusFile);

// Free allocated memory
freeMem:
    if (!isnull(vals)) {
        free(vals);
    }

    if (!isnull(readDomVals)) {
        free(readDomVals);
    }
}

/*
@brief Allocate space for input weather override calendars

@param[out] overrideCalendars Array holding a single override
calendar for every weather variable
@param[in] numInVars Maximum number of variables that are contained in
in the weather category
@param[out] LogInfo LogInfo Holds information on warnings and errors
*/
static void alloc_overrideCalendars(
    char ***overrideCalendars, int numInVars, LOG_INFO *LogInfo
) {
    int varNum;

    (*overrideCalendars) = (char **) Mem_Malloc(
        sizeof(char *) * numInVars, "alloc_overrideCalendars", LogInfo
    );
    if (LogInfo->stopRun) {
        return; /* Exit function prematurely due to error */
    }

    for (varNum = 0; varNum < numInVars; varNum++) {
        (*overrideCalendars)[varNum] = NULL;
    }
}

/*
@brief Allocate all information that pertains to weather input files

@param[out] ncWeatherInFiles Weather input file formats
@param[in] numInVars Maximum number of variables that are contained in
in the weather category
@param[out] LogInfo LogInfo Holds information on warnings and errors
*/
static void alloc_weath_input_files(
    char ****ncWeatherInFiles, int numInVars, LOG_INFO *LogInfo
) {

    int varNum;

    /* Allocate/initialize weather input files */
    (*ncWeatherInFiles) = (char ***) Mem_Malloc(
        sizeof(char **) * numInVars, "alloc_input_files", LogInfo
    );
    if (LogInfo->stopRun) {
        return; /* Exit functionality prematurely due to error */
    }

    for (varNum = 0; varNum < numInVars; varNum++) {
        (*ncWeatherInFiles)[varNum] = NULL;
    }
}

/*
@brief Generate expected input weather file names

Strided input: file `k` covers the years `start + k * n` to
`start + (k + 1) * n - 1` (`n` years per stride), also the last file;
the stride that contains the end year of the data set ends with that year.
Example: n = 5, start 1950, end 2005; EndYear 2003: "1950-1954", ...,
"2000-2004"; EndYear 2005: ..., "2005-2005".

Unstrided input (`n` is "Inf"): one file from the start to the end year of
the data set (first/last simulation year if not provided), e.g.,
"1950-2005".

Errors: data set start after EndYear; data set end before data set start;
no file overlaps StartYear.
Warnings: data set start after StartYear (the first file must contain the
earlier days); data set end before EndYear (later strides are not capped).

@param[in] weathNameFormat File name format of each weather variable,
    e.g., "weather_%4d-%4d.nc"
@param[in] strideInfo Years per stride, start year, and end year of the
    data set (-1 if "Inf" or "NA")
@param[in] weatherInputInfo Input information of each weather variable
    (uses the variable name and the stride pattern)
@param[in] startYr First year of the simulation
@param[in] endYr Last year of the simulation
@param[in] readInVars Flags of the weather variables to read
    (index 0: any variable; variable `v` at `v + 1`)
@param[out] outWeathFileNames File names `[variable][file]`
@param[out] ncWeatherInStartEndYrs First and last year of each file
    `[file][0, 1]`
@param[out] numncWeatherInFiles Number of files (same for every variable)
@param[out] weathStartFileIndex Index of the first file that contains
    StartYear
@param[out] LogInfo Holds information on warnings and errors
*/
static void generate_weather_filenames(
    char **weathNameFormat,
    const int strideInfo[],
    char ***weatherInputInfo,
    TimeInt startYr,
    TimeInt endYr,
    const Bool readInVars[],
    char ****outWeathFileNames,
    unsigned int ***ncWeatherInStartEndYrs,
    unsigned int *numncWeatherInFiles,
    unsigned int *weathStartFileIndex,
    LOG_INFO *LogInfo
) {

    int numStYr = strideInfo[SW_INSTRIDEYR];
    int numStStart = strideInfo[SW_INSTRIDESTART];
    int numStEnd = strideInfo[SW_INSTRIDEEND];
    int weathVar;
    char *stridePattern = NULL;
    unsigned int beginFileYr;
    unsigned int endFileYr;
    Bool doubleStrVal = swFALSE;
    Bool singleStrVal = swFALSE;
    Bool naStrVal = swFALSE;
    Bool isUnstrided;
    int sprintfRes = 0;
    int numWeathIn = -1;
    int inFileNum;
    const int infNAVal = -1;

    char newFileName[MAX_FILENAMESIZE] = {'\0'};

    if (numStStart > infNAVal && numStEnd > infNAVal && numStEnd < numStStart) {
        LogError(
            LogInfo,
            LOGERROR,
            "Stride end year (%d) of weather inputs is earlier than the "
            "stride start year (%d).",
            numStEnd,
            numStStart
        );
        return; /* Exit function prematurely due to error */
    }

    /* Unstrided input (one file): the file covers the years from the stride
       start to the stride end; the first/last simulation year is used
       if the stride start/end is not provided */
    isUnstrided = (Bool) (numStYr == infNAVal);
    if (isUnstrided) {
        if (numStStart == infNAVal) {
            numStStart = (int) startYr;
        }
        numStYr =
            ((numStEnd > infNAVal) ? numStEnd : (int) endYr) - numStStart + 1;
    }

    /* Warn once (all weather variables share the stride information) */
    if (numStStart > (int) startYr && numStStart <= (int) endYr) {
        LogError(
            LogInfo,
            LOGWARN,
            "Stride start year (%d) of weather inputs is later than the "
            "start year of the simulation (%u): the first weather file "
            "is expected to contain days before %d.",
            numStStart,
            startYr,
            numStStart
        );
    }

    if (numStEnd > infNAVal && numStEnd < (int) endYr) {
        LogError(
            LogInfo,
            LOGWARN,
            "Stride end year (last year of the weather data set; %d) is "
            "earlier than the end year of the simulation (%u).",
            numStEnd,
            endYr
        );
    }

    for (weathVar = 1; weathVar < numVarsInKey[eSW_InWeather]; weathVar++) {
        if (!readInVars[weathVar + 1]) {
            continue;
        }

        stridePattern = weatherInputInfo[weathVar][INSTPATRN];

        doubleStrVal = (Bool) (strcmp(stridePattern, "%4d-%4d") == 0 ||
                               strcmp(stridePattern, "%4d_%4d") == 0);
        singleStrVal = (Bool) (strcmp(stridePattern, "%4d") == 0);
        naStrVal = (Bool) (strcmp(stridePattern, "NA") == 0);

        if (numStStart > (int) endYr) {
            LogError(
                LogInfo,
                LOGERROR,
                "Stride start year for weather variable '%s' is greater "
                "than the end year of the program (%d).",
                weatherInputInfo[weathVar][INNCVARNAME],
                endYr
            );
            return; /* Exit function prematurely due to error */
        }

        /* Calculate the number of weather files and start/end year of
           the first one */
        if (numWeathIn == -1) {
            numWeathIn =
                (naStrVal || isUnstrided) ?
                    1 :
                    (int) ceil((double) (endYr - numStStart + 1) / numStYr);
            *numncWeatherInFiles = numWeathIn;
        }

        beginFileYr = numStStart;
        endFileYr = beginFileYr + numStYr - 1;
        if (numStEnd > infNAVal && beginFileYr <= (unsigned int) numStEnd &&
            endFileYr > (unsigned int) numStEnd) {
            endFileYr = numStEnd;
        }

        SW_NCIN_alloc_weath_input_info(
            outWeathFileNames,
            ncWeatherInStartEndYrs,
            numWeathIn,
            weathVar,
            LogInfo
        );
        if (LogInfo->stopRun) {
            return; /* Exit function prematurely due to error */
        }

        /* Handle if there is only one input file which does not
           have a year format */
        if (naStrVal) {
            (*outWeathFileNames)[weathVar][0] =
                Str_Dup(weathNameFormat[weathVar], LogInfo);
            if (LogInfo->stopRun) {
                return; /* Exit function prematurely due to error */
            }

            *numncWeatherInFiles = 1;

            (*ncWeatherInStartEndYrs)[0][0] = beginFileYr;
            (*ncWeatherInStartEndYrs)[0][1] = endFileYr;

            continue;
        }

        /* Generate every input file */
        inFileNum = 0;
        while (inFileNum < numWeathIn && beginFileYr <= endYr) {
            if (doubleStrVal) {
                sprintfRes = snprintf(
                    newFileName,
                    MAX_FILENAMESIZE,
                    weathNameFormat[weathVar],
                    beginFileYr,
                    endFileYr
                );
            } else if (singleStrVal) {
                sprintfRes = snprintf(
                    newFileName,
                    MAX_FILENAMESIZE,
                    weathNameFormat[weathVar],
                    beginFileYr
                );
            } else {
                LogError(
                    LogInfo,
                    LOGERROR,
                    "Could not understand stride pattern '%s' for file "
                    "format '%s'.",
                    stridePattern,
                    weathNameFormat[weathVar]
                );
                return; /* Exit function prematurely due to error */
            }

            if (sprintfRes < 0 ||
                (unsigned int) sprintfRes >= MAX_FILENAMESIZE) {
                LogError(
                    LogInfo,
                    LOGERROR,
                    "Could not create input file name from '%s'.",
                    weathNameFormat[weathVar]
                );
                return; /* Exit function prematurely due to error */
            }

            (*outWeathFileNames)[weathVar][inFileNum] =
                Str_Dup(newFileName, LogInfo);
            if (LogInfo->stopRun) {
                return; /* Exit function prematurely due to error */
            }

            (*ncWeatherInStartEndYrs)[inFileNum][0] = beginFileYr;
            (*ncWeatherInStartEndYrs)[inFileNum][1] = endFileYr;

            /* The last file ends with its stride (not with EndYear),
               capped by the stride end (last year of the data set) for the
               stride that contains it */
            beginFileYr += numStYr;
            endFileYr = beginFileYr + numStYr - 1;
            if (numStEnd > infNAVal && beginFileYr <= (unsigned int) numStEnd &&
                endFileYr > (unsigned int) numStEnd) {
                endFileYr = numStEnd;
            }

            inFileNum++;
        }
    }

    inFileNum = 0;
    while (inFileNum < (int) *numncWeatherInFiles &&
           (*ncWeatherInStartEndYrs)[inFileNum][1] < startYr) {
        inFileNum++;
    }
    *weathStartFileIndex = inFileNum;

    if (inFileNum == (int) *numncWeatherInFiles) {
        LogError(
            LogInfo,
            LOGERROR,
            "Could not find a weather input file that overlaps with the "
            "start year."
        );
    }
}

#ifdef SWDEBUG
// since `generate_weather_filenames` is static we cannot do unit tests unless
// we set it up as an externed function pointer
// NOLINTBEGIN(cppcoreguidelines-avoid-non-const-global-variables)
void (*test_generate_weather_filenames)(char **, const int[], char ***, TimeInt, TimeInt, const Bool[], char ****, unsigned int ***, unsigned int *, unsigned int *, LOG_INFO *) =
    &generate_weather_filenames;
// NOLINTEND(cppcoreguidelines-avoid-non-const-global-variables)
#endif

/**
@brief Get the type of a given variable

@param[in] ncFileID Identifier of the open netCDF file to write all information
@param[in] varID Current variable identifier
@param[in] varName Variable to get the type of
@param[out] ncType Resulting nc type of the variable in question
@param[out] LogInfo LogInfo Holds information on warnings and errors
*/
static void get_var_type(
    int ncFileID, int varID, char *varName, nc_type *ncType, LOG_INFO *LogInfo
) {
    char filePath[MAX_FILENAMESIZE] = "\0";
    char *fileName = (char *) "\0";

    if (nc_inq_vartype(ncFileID, varID, ncType) != NC_NOERR) {
        SW_NC_get_nc_filename_for_msg(ncFileID, &fileName, filePath, LogInfo);
        if (LogInfo->stopRun) {
            return;
        }

        LogError(
            LogInfo,
            LOGERROR,
            "Could not read the type of the variable '%s' in %s.",
            varName,
            fileName
        );
    }
}

/**
@brief Determine if a spatial variable within an input file is
2-dimensional (1D and 2D are handled differently)

@param[in] ncFileID Identifier of the open netCDF file to write all information
@param[in] yName Latitude/y variable/dimension name
@param[out] LogInfo LogInfo Holds information on warnings and errors

@return Result of the check that the y variable has two dimensions
*/
static Bool spatial_var_is_2d(int ncFileID, char *yName, LOG_INFO *LogInfo) {

    int varID = -1;
    int nDims = 0;

    char filePath[MAX_FILENAMESIZE] = "\0";
    char *fileName = (char *) "\0";

    SW_NC_get_var_identifier(ncFileID, yName, &varID, LogInfo);
    if (LogInfo->stopRun) {
        return swFALSE;
    }

    if (nc_inq_varndims(ncFileID, varID, &nDims) != NC_NOERR) {
        SW_NC_get_nc_filename_for_msg(ncFileID, &fileName, filePath, LogInfo);
        if (LogInfo->stopRun) {
            return swFALSE;
        }

        LogError(
            LogInfo,
            LOGERROR,
            "Could not get the number of dimensions from the variable '%s' in "
            "%s.",
            yName,
            fileName
        );
    }

    return (Bool) (nDims == 2);
}

/**
@brief Retrieve the dimension sizes of a given variable

@param[in] ncFileID Identifier of the open netCDF file to write all informatio
@param[in] numDims Number of dimensions to read (1 or 2); the variable must
have exactly this number of dimensions
@param[out] dimSizes All dimension sizes that the variable contains
@param[in] varName Variable to get the dimension size(s) of
@param[out] varID Identifier of the variable
@param[out] LogInfo Holds information dealing with logfile output
*/
static void get_var_dimsizes(
    int ncFileID,
    const int numDims,
    size_t **dimSizes,
    char *varName,
    int *varID,
    LOG_INFO *LogInfo
) {
    int index;
    int nDims = 0;
    int dimID[2] = {0};

    char filePath[MAX_FILENAMESIZE] = "\0";
    char *fileName = (char *) "\0";

    SW_NC_get_nc_filename_for_msg(ncFileID, &fileName, filePath, LogInfo);
    if (LogInfo->stopRun) {
        return;
    }

    if (nc_inq_varid(ncFileID, varName, varID) != NC_NOERR) {
        LogError(
            LogInfo,
            LOGERROR,
            "Could not get identifier of the variable '%s' in %s.",
            varName,
            fileName
        );
        return;
    }

    /* Check the number of dimensions first: `nc_inq_vardimid()` writes
       one value per dimension */
    if (nc_inq_varndims(ncFileID, *varID, &nDims) != NC_NOERR ||
        nDims != numDims) {
        LogError(
            LogInfo,
            LOGERROR,
            "The variable '%s' in %s must have %d dimension(s).",
            varName,
            fileName,
            numDims
        );
        return;
    }

    if (nc_inq_vardimid(ncFileID, *varID, dimID) != NC_NOERR) {
        LogError(
            LogInfo,
            LOGERROR,
            "Could not get the identifiers of the dimension of the "
            "variable '%s' in %s.",
            varName,
            fileName
        );
        return;
    }

    for (index = 0; index < numDims; index++) {
        SW_NC_get_dimlen_from_dimid(
            ncFileID, dimID[index], dimSizes[index], LogInfo
        );
        if (LogInfo->stopRun) {
            return;
        }
    }
}

/**
@brief Helper function to allocate memory for storing the spatial coordinate
values of the programs domain

@param[out] domCoordArrs List holding the arrays to be allocated
@param[in] domCoordSizes List holding the sizes that the arrays should be
@param[in] numCoords Number of variables to allocate
@param[in] domFileID Domain file identifier
@param[out] allocArrays Specifies which variables exist and were allocated
@param[in] varNames Names of the coordinate variables
@param[in] isSimDomDiscrete Is simulation domain discrete (site-based)?
    Otherwise, the simulation domain is gridded.
@param[out] LogInfo Holds information dealing with logfile output
*/
static void alloc_dom_coord_info(
    double **domCoordArrs[],
    size_t *domCoordSizes[],
    const int numCoords,
    int domFileID,
    Bool allocArrays[],
    char *varNames[],
    Bool isSimDomDiscrete,
    LOG_INFO *LogInfo
) {
    size_t coordArr;
    size_t coordIndex;
    size_t allocSize;
    const int numGeo = 2;

    for (coordArr = 0; coordArr < (size_t) numCoords; coordArr++) {
        allocArrays[coordArr] = SW_NC_varExists(domFileID, varNames[coordArr]);

        if (allocArrays[coordArr]) {
            allocSize = *domCoordSizes[coordArr];
            if (numCoords > numGeo && coordArr < (size_t) numGeo &&
                !isSimDomDiscrete) {
                /* Geographic coordinates of a projected gridded domain are
                   2-D: lat(y, x), lon(y, x) */
                allocSize = *domCoordSizes[0] * *domCoordSizes[1];
            }

            *domCoordArrs[coordArr] = (double *) Mem_Malloc(
                sizeof(double) * allocSize, "alloc_dom_coord_info", LogInfo
            );
            if (LogInfo->stopRun) {
                return; /* Exit function prematurely due to error */
            }

            for (coordIndex = 0; coordIndex < allocSize; coordIndex++) {
                (*domCoordArrs[coordArr])[coordIndex] = 0.0;
            }
        }
    }
}

/**
@brief Read/store the spatial coordinates that the program contains

@param[out] SW_netCDFIn Constant netCDF input file information
@param[in] domCoordVarNames A list of the two latitude/y and longitude/x
coordinate variable/dimension names
@param[in] siteName User-provided site dimension/variable "site" name
@param[in] domFileID Domain file identifier
@param[in] isSimDomDiscrete Is simulation domain discrete (site-based)?
    Otherwise, the simulation domain is gridded.
@param[in] primCRSIsGeo Specifies if the current CRS type is geographic
@param[out] LogInfo Holds information dealing with logfile output
*/
static void read_domain_coordinates(
    SW_NETCDF_IN *SW_netCDFIn,
    char *domCoordVarNames[],
    char *siteName,
    int domFileID,
    Bool isSimDomDiscrete,
    Bool primCRSIsGeo,
    LOG_INFO *LogInfo
) {
    int index;
    int varID;
    const int numReadInDims = (primCRSIsGeo) ? 2 : 4;
    const int numDims = 2;
    const size_t *nullStart = NULL;
    const size_t *nullCount = NULL;
    Bool allocArrays[] = {swFALSE, swFALSE, swFALSE, swFALSE};
    Bool validY;
    const double *latVals;
    size_t lastLat;
    int numDimsInVar = 0;
    int dimIDs[] = {-1, -1};
    int varIDs[] = {-1, -1};
    int firstDimID;

    char *domCoordNames[2]; /* Set later */

    size_t *domCoordSizes[] = {
        &SW_netCDFIn->domYCoordGeoSize,
        &SW_netCDFIn->domXCoordGeoSize,
        &SW_netCDFIn->domYCoordProjSize,
        &SW_netCDFIn->domXCoordProjSize
    };
    double **domCoordArrs[] = {
        &SW_netCDFIn->domYCoordsGeo,
        &SW_netCDFIn->domXCoordsGeo,
        &SW_netCDFIn->domYCoordsProj,
        &SW_netCDFIn->domXCoordsProj
    };

    *domCoordSizes[0] = *domCoordSizes[1] = *domCoordSizes[2] =
        *domCoordSizes[3] = 0;

    /* Determine the dimension lengths from the currect dimension
       names matching site/xy and geographical/projected */
    if (isSimDomDiscrete) {
        domCoordNames[0] = siteName;
        domCoordNames[1] = siteName;
    } else {
        if (primCRSIsGeo) {
            domCoordNames[0] = domCoordVarNames[0];
            domCoordNames[1] = domCoordVarNames[1];
        } else {
            domCoordNames[0] = domCoordVarNames[2];
            domCoordNames[1] = domCoordVarNames[3];
        }
    }

    for (index = 0; index < numDims; index++) {
        SW_NC_get_var_identifier(
            domFileID, domCoordNames[index], &varIDs[index], LogInfo
        );
        if (LogInfo->stopRun) {
            return;
        }
    }

    /* Each coordinate variable must have exactly one dimension
       (see CF convention section 5 Coordinate Systems and Domain);
       2-D coordinates (curvilinear grids) are not supported */
    for (index = 0; index < numDims; index++) {
        if (nc_inq_varndims(domFileID, varIDs[index], &numDimsInVar) !=
            NC_NOERR) {
            LogError(
                LogInfo,
                LOGERROR,
                "Could not get the number of dimensions from the variable "
                "'%s' in domain file.",
                domCoordNames[index]
            );
        } else if (numDimsInVar != 1) {
            LogError(
                LogInfo,
                LOGERROR,
                "Domain coordinate variable '%s' must have exactly one "
                "dimension (it has %d).",
                domCoordNames[index],
                numDimsInVar
            );
        } else if (nc_inq_vardimid(domFileID, varIDs[index], &dimIDs[index]) !=
                   NC_NOERR) {
            LogError(
                LogInfo,
                LOGERROR,
                "Could not get the dimension identifier of the variable '%s' "
                "in domain file.",
                domCoordNames[index]
            );
        }
        if (LogInfo->stopRun) {
            return; /* Exit function prematurely due to error */
        }

        SW_NC_get_dimlen_from_dimid(
            domFileID, dimIDs[index], domCoordSizes[index], LogInfo
        );
        if (LogInfo->stopRun) {
            return; /* Exit function prematurely due to error */
        }
    }

    if (!isSimDomDiscrete && dimIDs[0] == dimIDs[1]) {
        LogError(
            LogInfo,
            LOGERROR,
            "Domain coordinate variables '%s' and '%s' must have different "
            "dimensions.",
            domCoordNames[0],
            domCoordNames[1]
        );
        return; /* Exit function prematurely due to error */
    }

    /* The domain file must have a dimension named as the first (y or site)
       coordinate variable */
    SW_NC_get_dim_identifier(domFileID, domCoordNames[0], &firstDimID, LogInfo);
    if (LogInfo->stopRun) {
        return; /* Exit function prematurely due to error */
    }

    if (!primCRSIsGeo) {
        *(domCoordSizes[2]) = *(domCoordSizes[0]);
        *(domCoordSizes[3]) = *(domCoordSizes[1]);
    }

    alloc_dom_coord_info(
        domCoordArrs,
        domCoordSizes,
        numReadInDims,
        domFileID,
        allocArrays,
        domCoordVarNames,
        isSimDomDiscrete,
        LogInfo
    );
    if (LogInfo->stopRun) {
        return; /* Exit function prematurely due to error */
    }

    for (index = 0; index < numReadInDims; index++) {
        varID = -1;

        if (allocArrays[index]) {
            SW_NC_get_vals(
                domFileID,
                &varID,
                domCoordVarNames[index],
                nullStart,
                nullCount,
                SW_NC_CONV_TO_DOUBLE,
                *domCoordArrs[index],
                LogInfo
            );
            if (LogInfo->stopRun) {
                return; /* Exit prematurely due to error */
            }

            if (primCRSIsGeo && index == 0) {
                /* Check first and last value of latitude */
                latVals = *domCoordArrs[index];
                lastLat =
                    (*domCoordSizes[index] > 0) ? *domCoordSizes[index] - 1 : 0;
                validY =
                    (Bool) (*domCoordSizes[index] > 0 &&
                            GE(latVals[0], -90.0) && LE(latVals[0], 90.0) &&
                            GE(latVals[lastLat], -90.0) &&
                            LE(latVals[lastLat], 90.0));

                if (!validY) {
                    LogError(
                        LogInfo,
                        LOGERROR,
                        "Coordinate value(s) do not fit within the "
                        "range [-90, 90] for the variable '%s'.",
                        domCoordVarNames[index]
                    );
                    return;
                }
            }
        }
    }
}

/**
@brief Compare the coordinate values from an input file against those of
the domain input file and determine if the program should use an index file(s)

@param[in] domYCoordsGeo Domain latitude/y coordinates
@param[in] domXCoordsGeo Domain longitude/x coordinates
@param[in] readinY Read-in latitude/y values
@param[in] readinX Read-in longitude/x values
@param[in] ySize Size of the latitude/y dimension
@param[in] xSize Size of the longitude/x dimension
@param[in] spatialTol User-provided tolerance for comparing spatial coordinates
@param[out] useIndexFile Specifies if the program should use an index file(s)
*/
static void determine_index_file_use(
    const double *domYCoords,
    const double *domXCoords,
    double *readinY,
    double *readinX,
    size_t ySize,
    size_t xSize,
    double spatialTol,
    Bool *useIndexFile
) {
    size_t coordIndex = 0;
    double domCordVal = 0.0;

    /* Check to see if the read-in coordinates are the same
       as that of domain, if not set a flag staying that
       an index file must be used */
    while (!*useIndexFile && (coordIndex < ySize || coordIndex < xSize)) {
        if (coordIndex < ySize) {
            domCordVal = domYCoords[coordIndex];
            *useIndexFile =
                (Bool) (!EQ_w_tol(readinY[coordIndex], domCordVal, spatialTol));
        }

        if (!*useIndexFile && coordIndex < xSize) {
            domCordVal = domXCoords[coordIndex];
            *useIndexFile =
                (Bool) (!EQ_w_tol(readinX[coordIndex], domCordVal, spatialTol));
        }

        coordIndex++;
    }
}

/**
@brief Read one-dimensional input coordinate variables from an input file

@param[in] SW_netCDFIn Constant netCDF input file information
@param[in] ncFileID Identifier of the open netCDF file to write all information
@param[out] readinYVals Read-in latitude/y values
@param[out] readinXVals Read-in longitude/x values
@param[out] dimSizes Sizes of the dimensions of the variables to read
@param[in] yxVarNames A list of two variable names for the input variables
that contain latitude/y and longitude/x coordinate values
@param[in] numReadInDims Number of dimensions to read in
@param[out] useIndexFile Specifies to create/use an index file
@param[in] compareCoords Specifies if the function should compare the
coordinates to the domain coordinates
@param[in] spatialTol User-provided tolerance for comparing spatial coordinates
@param[in] inPrimCRSIsGeo Specifies if the input file has a primary
CRS of geographical
@param[out] LogInfo Holds information dealing with logfile output
*/
static void get_1D_input_coordinates(
    SW_NETCDF_IN *SW_netCDFIn,
    int ncFileID,
    double **readinYVals,
    double **readinXVals,
    size_t *dimSizes[],
    char **yxVarNames,
    const int numReadInDims,
    Bool *useIndexFile,
    Bool compareCoords,
    double spatialTol,
    Bool inPrimCRSIsGeo,
    LOG_INFO *LogInfo
) {
    int varNum;
    int varID;

    double **yxVals[] = {readinYVals, readinXVals};
    double *domYVals = (inPrimCRSIsGeo) ? SW_netCDFIn->domYCoordsGeo :
                                          SW_netCDFIn->domYCoordsProj;
    double *domXVals = (inPrimCRSIsGeo) ? SW_netCDFIn->domXCoordsGeo :
                                          SW_netCDFIn->domXCoordsProj;

    size_t *ySize = dimSizes[0];
    size_t *xSize = dimSizes[1];
    size_t start[] = {0};
    size_t count[] = {0};

    for (varNum = 0; varNum < numReadInDims; varNum++) {
        get_var_dimsizes(
            ncFileID, 1, &dimSizes[varNum], yxVarNames[varNum], &varID, LogInfo
        );
        if (LogInfo->stopRun) {
            return;
        }
    }

    for (varNum = 0; varNum < numReadInDims; varNum++) {
        varID = -1;
        count[0] = *dimSizes[varNum];

        *(yxVals[varNum]) = (double *) Mem_Malloc(
            sizeof(double) * *dimSizes[varNum],
            "get_1D_input_coordinates",
            LogInfo
        );
        if (LogInfo->stopRun) {
            return;
        }

        SW_NC_get_var_identifier(ncFileID, yxVarNames[varNum], &varID, LogInfo);
        if (LogInfo->stopRun) {
            return;
        }

        SW_NC_get_vals(
            ncFileID,
            &varID,
            yxVarNames[varNum],
            start,
            count,
            SW_NC_CONV_TO_DOUBLE,
            *(yxVals[varNum]),
            LogInfo
        );
        if (LogInfo->stopRun) {
            return; /* Exit prematurely due to error */
        }
    }

    if (compareCoords) {
        *useIndexFile = (Bool) (*useIndexFile ||
                                (inPrimCRSIsGeo &&
                                 (*ySize != SW_netCDFIn->domYCoordGeoSize ||
                                  *xSize != SW_netCDFIn->domXCoordGeoSize)) ||
                                (!inPrimCRSIsGeo &&
                                 (*ySize != SW_netCDFIn->domYCoordProjSize ||
                                  *xSize != SW_netCDFIn->domXCoordProjSize)));

        if (!*useIndexFile) {
            determine_index_file_use(
                domYVals,
                domXVals,
                *readinYVals,
                *readinXVals,
                *ySize,
                *xSize,
                spatialTol,
                useIndexFile
            );
        }
    }
}

/**
@brief Read two-dimensional input coordinate variables from an input file

Values are returned in (y, x) order, i.e., value [row * xSize + col],
also if the coordinate variables are stored as (x, y).

@param[in] SW_netCDFIn Constant netCDF input file information
@param[in] ncFileID Identifier of the open netCDF file to write all information
@param[out] readinYVals Read-in latitude/y values to store
@param[out] readinXVals Read-in longitude/x values
@param[out] dimSizes Sizes of the y and x dimensions
@param[in] yxVarNames A list of two variable names for the input variables
that contain latitude/y and longitude/x coordinate values
@param[in] yDimName A user-provided name of the y-dimension, in
general this is separate from the coordinate variable name
but it can be the exact same
@param[in] numReadInDims Number of dimensions to read in
@param[in,out] useIndexFile Specifies to create/use an index file
(set if the coordinates differ from those of the simulation domain)
@param[in] compareCoords Specifies if the function should compare the
coordinates to the domain coordinates
@param[in] spatialTol User-provided tolerance for comparing spatial coordinates
@param[in] inPrimCRSIsGeo Specifies if the input file has a primary
CRS of geographical
@param[in] domGeoCoordsAre2D Specifies if the geographic coordinates of the
simulation domain are 2-D (projected gridded domain)
@param[out] LogInfo Holds information dealing with logfile output
*/
static void get_2D_input_coordinates(
    SW_NETCDF_IN *SW_netCDFIn,
    int ncFileID,
    double **readinYVals,
    double **readinXVals,
    size_t **dimSizes,
    char **yxVarNames,
    char *yDimName,
    const int numReadInDims,
    Bool *useIndexFile,
    Bool compareCoords,
    double spatialTol,
    Bool inPrimCRSIsGeo,
    Bool domGeoCoordsAre2D,
    LOG_INFO *LogInfo
) {
    char filePath[MAX_FILENAMESIZE] = "\0";
    char *fileName = (char *) "\0";

    size_t varDimSizes[2] = {0UL, 0UL};
    size_t *allDimSizes[2] = {&varDimSizes[0], &varDimSizes[1]};
    size_t ySize;
    size_t xSize;
    size_t numPoints;
    size_t row;
    size_t col;
    size_t point;
    const double *domYVals = (inPrimCRSIsGeo) ? SW_netCDFIn->domYCoordsGeo :
                                                SW_netCDFIn->domYCoordsProj;
    const double *domXVals = (inPrimCRSIsGeo) ? SW_netCDFIn->domXCoordsGeo :
                                                SW_netCDFIn->domXCoordsProj;
    size_t domYSize = (inPrimCRSIsGeo) ? SW_netCDFIn->domYCoordGeoSize :
                                         SW_netCDFIn->domYCoordProjSize;
    size_t domXSize = (inPrimCRSIsGeo) ? SW_netCDFIn->domXCoordGeoSize :
                                         SW_netCDFIn->domXCoordProjSize;
    Bool domIs2D = (Bool) (inPrimCRSIsGeo && domGeoCoordsAre2D);

    int varIDs[2] = {-1, -1};
    int varNum;
    size_t start[] = {0, 0};
    int yDimID = -1;
    int varDimIDs[2][2] = {{-1, -1}, {-1, -1}};
    int varNDims = 0;
    Bool yIsFirstDim;
    double *varOrderVals = NULL;

    double **yxVals[] = {readinYVals, readinXVals};

    /* === Sizes of the dimensions in the order of the variable === */
    get_var_dimsizes(
        ncFileID, 2, allDimSizes, yxVarNames[0], &varIDs[0], LogInfo
    );
    if (LogInfo->stopRun) {
        return; /* Exit function prematurely due to error */
    }

    SW_NC_get_var_identifier(ncFileID, yxVarNames[1], &varIDs[1], LogInfo);
    if (LogInfo->stopRun) {
        return;
    }

    /* Get information to decide the order of lat/lon or y/x dimensions */
    SW_NC_get_dim_identifier(ncFileID, yDimName, &yDimID, LogInfo);
    if (LogInfo->stopRun) {
        return;
    }

    SW_NC_get_nc_filename_for_msg(ncFileID, &fileName, filePath, LogInfo);
    if (LogInfo->stopRun) {
        return;
    }

    for (varNum = 0; varNum < numReadInDims; varNum++) {
        /* Check the number of dimensions first: `nc_inq_vardimid()` writes
           one value per dimension */
        if (nc_inq_varndims(ncFileID, varIDs[varNum], &varNDims) != NC_NOERR ||
            varNDims != 2) {
            LogError(
                LogInfo,
                LOGERROR,
                "The coordinate variable '%s' in %s must have two dimensions.",
                yxVarNames[varNum],
                fileName
            );
            return; /* Exit function prematurely due to error */
        }

        if (nc_inq_vardimid(ncFileID, varIDs[varNum], varDimIDs[varNum]) !=
            NC_NOERR) {
            LogError(
                LogInfo,
                LOGERROR,
                "Could not get the dimension IDs of the variable '%s' in %s.",
                yxVarNames[varNum],
                fileName
            );
            return; /* Exit function prematurely due to error */
        }
    }

    /* Both coordinate variables have the same two dimensions,
       one of which is the y-dimension */
    if (varDimIDs[0][0] != varDimIDs[1][0] ||
        varDimIDs[0][1] != varDimIDs[1][1] ||
        (varDimIDs[0][0] != yDimID && varDimIDs[0][1] != yDimID)) {
        LogError(
            LogInfo,
            LOGERROR,
            "The 2-D coordinate variables '%s' and '%s' in %s must have the "
            "same dimensions, one of which is '%s'.",
            yxVarNames[0],
            yxVarNames[1],
            fileName,
            yDimName
        );
        return; /* Exit function prematurely due to error */
    }

    yIsFirstDim = (Bool) (varDimIDs[0][0] == yDimID);
    ySize = (yIsFirstDim) ? varDimSizes[0] : varDimSizes[1];
    xSize = (yIsFirstDim) ? varDimSizes[1] : varDimSizes[0];
    numPoints = ySize * xSize;

    *dimSizes[0] = ySize;
    *dimSizes[1] = xSize;

    if (!yIsFirstDim) {
        varOrderVals = (double *) Mem_Malloc(
            sizeof(double) * numPoints, "get_2D_input_coordinates", LogInfo
        );
        if (LogInfo->stopRun) {
            return; /* Exit function prematurely due to error */
        }
    }

    for (varNum = 0; varNum < numReadInDims; varNum++) {
        (*yxVals[varNum]) = (double *) Mem_Malloc(
            sizeof(double) * numPoints, "get_2D_input_coordinates", LogInfo
        );
        if (LogInfo->stopRun) {
            goto freeMem; /* Exit function prematurely due to error */
        }

        /* Read in the dimension order of the variable */
        SW_NC_get_vals(
            ncFileID,
            &varIDs[varNum],
            yxVarNames[varNum],
            start,
            varDimSizes,
            SW_NC_CONV_TO_DOUBLE,
            (yIsFirstDim) ? *(yxVals[varNum]) : varOrderVals,
            LogInfo
        );
        if (LogInfo->stopRun) {
            goto freeMem; /* Exit function prematurely due to error */
        }

        if (!yIsFirstDim) {
            /* Transpose from (x, y) to (y, x) order */
            for (row = 0; row < ySize; row++) {
                for (col = 0; col < xSize; col++) {
                    (*yxVals[varNum])[row * xSize + col] =
                        varOrderVals[col * ySize + row];
                }
            }
        }
    }

    if (compareCoords && !*useIndexFile) {
        /* An index file is needed unless the domain has the same grid */
        *useIndexFile = (Bool) (isnull(domYVals) || isnull(domXVals) ||
                                ySize != domYSize || xSize != domXSize);

        for (point = 0; !*useIndexFile && point < numPoints; point++) {
            row = point / xSize;
            col = point % xSize;

            *useIndexFile = (Bool) (!EQ_w_tol(
                                        (*readinYVals)[point],
                                        domYVals[(domIs2D) ? point : row],
                                        spatialTol
                                    ) ||
                                    !EQ_w_tol(
                                        (*readinXVals)[point],
                                        domXVals[(domIs2D) ? point : col],
                                        spatialTol
                                    ));
        }
    }

freeMem:
    free(varOrderVals);
}

/**
@brief Read coordinates from the given input file and read them differently
depending on if they are 1D or 2D

@param[in,out] SW_netCDFIn Constant netCDF input file information
@param[in] ncFileID Identifier of the open netCDF file to write all information
@param[in] inFileName Name of the current file being read
@param[in] dimSizes Sizes of the dimensions of the variables to read
@param[out] coordVarIs2D Specifies if the variables are 2D
@param[in] k Input key that is being read in (e.g., weather, `eSW_InWeather`)
@param[in] spatialTol User-provided tolerance for comparing spatial coordinates
@param[out] readinYVals Read-in latitude/y values
@param[out] readinXVals Read-in longitude/x values
@param[in] yxVarNames A list of two variable names for the input variables
that contain latitude/y and longitude/x coordinate values
@param[in] yDimName User-provided name for the y-dimension (may or
may not be the same as the coordinate variable)
@param[in] compareCoords Specifies if the function should compare the
coordinates to the domain coordinates
@param[in] inPrimCRSIsGeo Specifies if the input file has a primary
CRS of geographical
@param[in] domGeoCoordsAre2D Specifies if the geographic coordinates of the
simulation domain are 2-D (projected gridded domain)
@param[out] LogInfo Holds information dealing with logfile output
*/
static void get_input_coordinates(
    SW_NETCDF_IN *SW_netCDFIn,
    int *ncFileID,
    char *inFileName,
    size_t **dimSizes,
    Bool *coordVarIs2D,
    int k,
    double spatialTol,
    double **readinYVals,
    double **readinXVals,
    char **yxVarNames,
    char *yDimName,
    Bool compareCoords,
    Bool inPrimCRSIsGeo,
    Bool domGeoCoordsAre2D,
    LOG_INFO *LogInfo
) {
    const int numReadInDims = 2;

    if (k == eSW_InMarkov && !FileExists(inFileName)) {
        return;
    }

    if (*ncFileID == -1 && !isnull(inFileName)) {
        SW_NC_open(inFileName, NC_NOWRITE, ncFileID, LogInfo);
        if (LogInfo->stopRun) {
            return;
        }
    }

    *coordVarIs2D = spatial_var_is_2d(*ncFileID, yxVarNames[0], LogInfo);
    if (LogInfo->stopRun) {
        return;
    }

    if (inPrimCRSIsGeo && (isnull(SW_netCDFIn->domYCoordsGeo) ||
                           isnull(SW_netCDFIn->domXCoordsGeo))) {

        LogError(
            LogInfo,
            LOGERROR,
            "Programs domain does not provide geographic coordinates to "
            "use for geographic input domains."
        );
        return; /* Exit function prematurely due to error */
    }

    if (*coordVarIs2D) {
        get_2D_input_coordinates(
            SW_netCDFIn,
            *ncFileID,
            readinYVals,
            readinXVals,
            dimSizes,
            yxVarNames,
            yDimName,
            numReadInDims,
            &SW_netCDFIn->useIndexFile[k],
            compareCoords,
            spatialTol,
            inPrimCRSIsGeo,
            domGeoCoordsAre2D,
            LogInfo
        );
    } else {
        get_1D_input_coordinates(
            SW_netCDFIn,
            *ncFileID,
            readinYVals,
            readinXVals,
            dimSizes,
            yxVarNames,
            numReadInDims,
            &SW_netCDFIn->useIndexFile[k],
            compareCoords,
            spatialTol,
            inPrimCRSIsGeo,
            LogInfo
        );
    }
}

#if defined(SWUDUNITS)
/**
@brief Make sure that a calendar for the input weather files is one that
we accept

@param[in] calType Input file provided calendar type
@param[in] calUnit Input file provided start date (unit) for the first
weather file
@param[in] calIsNoLeap Specifies if the calendar only contains 365 days
@param[in] calIsAllLeap Specifies if the calendar only contains 366 days
@param[in] fileName Weather input file name
@param[out] LogInfo Holds information dealing with logfile output
*/
static void determine_valid_cal(
    char *calType,
    char *calUnit,
    Bool *calIsNoLeap,
    Bool *calIsAllLeap,
    char *fileName,
    LOG_INFO *LogInfo
) {

    const char *const acceptableCals[] = {
        /* 365 - 366 days */
        "standard",
        "gregorian",
        "proleptic_gregorian",

        /* Always has 366 days and will discard values */
        "all_leap",
        "allleap",
        "366day",
        "366_day",

        /* No leap day */
        "no_leap",
        "noleap",
        "365day",
        "365_day"
    };

    const int numPossCals = 11;
    int index;
    Bool matchFound = swFALSE;
    int year = 0;
    char monthDay[MAX_FILENAMESIZE] = {'\0'};
    char yearStr[5] = {'\0'}; /* Hold 4-digit year and '\0' */
    int scanRes;

    for (index = 0; index < numPossCals && !matchFound; index++) {
        if (Str_CompareI(calType, (char *) acceptableCals[index]) == 0) {
            /* Gregorian calendars that are not used before August 10, 1582 */
            /* days since <year>-01-01 00:00:00 */
            if (index == 0 || index == 1) {
                scanRes =
                    sscanf(calUnit, "days since %4s-%s", yearStr, monthDay);

                if (scanRes < 0 || scanRes > MAX_FILENAMESIZE) {
                    LogError(
                        LogInfo,
                        LOGERROR,
                        "Could not read input file calendar units."
                    );
                    return; /* Exit function prematurely due to error */
                }

                year = sw_strtoi(yearStr, fileName, LogInfo);
                if (LogInfo->stopRun) {
                    return; /* Exit function prematurely due to error */
                }

                if (year <= 1582) {
                    LogError(
                        LogInfo,
                        LOGERROR,
                        "Starting year <= 1582 is not supported."
                    );
                    return; /* Exit function prematurely due to error */
                }

            } else if (index >= 3 && index <= 6) { /* All leap calendars */
                LogError(
                    LogInfo,
                    LOGWARN,
                    "The usage of the calendar '%s' has been detected. "
                    "When not a leap year, this will result in the 366th "
                    "value within the year being ignored.",
                    calType
                );
                *calIsAllLeap = swTRUE;
            } else if (index >= 7 && index <= 11) { /* No leap calendars */
                *calIsNoLeap = swTRUE;
            }

            matchFound = swTRUE;
        }
    }

    if (!matchFound) {
        LogError(
            LogInfo, LOGERROR, "Calendary type '%s' is not supported.", calType
        );
    }
}

/**
@brief Convert a given number of days from one start date to another

@param[in] system Conversion system used for translating from one
unit to another
@param[in] hasTimeUnit Start unit for number of days
@param[in] reqTimeUnit Destination unit for number of days
*/
static double conv_times(
    ut_system *system, char *hasTimeUnit, char *reqTimeUnit
) {
    double res;
    ut_unit *unitFrom = ut_parse(system, reqTimeUnit, UT_UTF8);
    ut_unit *unitTo = ut_parse(system, hasTimeUnit, UT_UTF8);
    cv_converter *conv = ut_get_converter(unitFrom, unitTo);

    res = cv_convert_double(conv, 1) - 1;

    ut_free(unitFrom);
    ut_free(unitTo);
    cv_free(conv);

    return res;
}

/**
@brief Read the temporal values of a weather input file

@param[in] ncFileID Identifier of the open netCDF file to write all information
@param[out] timeVals Temporal values that were contained in the input file
@param[in] timeName User-provided name for "time" dimension/variable
@param[in] timeSize Time dimension size
@param[out] LogInfo Holds information dealing with logfile output
*/
static void get_temporal_vals(
    int ncFileID,
    double **timeVals,
    char *timeName,
    size_t *timeSize,
    LOG_INFO *LogInfo
) {
    char filePath[MAX_FILENAMESIZE] = "\0";
    char *fileName = (char *) "\0";

    int varID = -1;
    nc_type ncVarType = 0;
    size_t *timeSizeArr[] = {timeSize};
    char *timeNameArr[] = {timeName};
    size_t start[] = {0};
    size_t count[] = {0};

    get_var_dimsizes(ncFileID, 1, timeSizeArr, timeNameArr[0], &varID, LogInfo);
    if (LogInfo->stopRun) {
        return; /* Exit function prematurely due to error */
    }

    if (nc_inq_vartype(ncFileID, varID, &ncVarType) != NC_NOERR) {
        SW_NC_get_nc_filename_for_msg(ncFileID, &fileName, filePath, LogInfo);
        if (LogInfo->stopRun) {
            return;
        }

        LogError(
            LogInfo,
            LOGERROR,
            "Could not get the type of the variable '%s' in %s.",
            timeName,
            fileName
        );
        return;
    }

    *timeVals = (double *) Mem_Malloc(
        sizeof(double) * *timeSize, "get_temporal_vals", LogInfo
    );
    if (LogInfo->stopRun) {
        return; /* Exit function prematurely due to error */
    }

    count[0] = *timeSize;

    SW_NC_get_vals(
        ncFileID,
        &varID,
        timeNameArr[0],
        start,
        count,
        SW_NC_CONV_TO_DOUBLE,
        *timeVals,
        LogInfo
    );
    if (LogInfo->stopRun) {
        return;
    }
}

/**
@brief Convert number of days since the input-provided start date to
file-specific indices to know the start/end indices of the temporal
dimension for weather

@param[out] ncWeathYrStartIndex Start/end indices for the current
weather input file
@param[in] timeVals List of time values from the current weather input file
@param[in] timeSize Time dimension size
@param[in] target Start temporal value that we will search for to get the
index
@param[in] fileName Weather input file name that is being searched
@param[in] timeName User-provided time variable/dimension name
@param[out] LogInfo Holds information dealing with logfile output
*/
static void get_startend_indices(
    unsigned int *ncWeathYrStartIndex,
    const double *timeVals,
    size_t timeSize,
    double target,
    char *fileName,
    char *timeName,
    LOG_INFO *LogInfo
) {
    int left = 0;
    int right = (int) timeSize - 1;
    int middle;

    while (left <= right) {
        middle = left + (right - left) / 2;

        // NOLINTNEXTLINE(clang-analyzer-core.NullDereference)
        if (GT(timeVals[middle], target)) {
            right = middle - 1;
        } else if (LT(timeVals[middle], target)) {
            left = middle + 1;
        } else {
            /* Set start/end indices */
            *ncWeathYrStartIndex = middle;

            return; /* No longer search for results, they were found */
        }
    }

    LogError(
        LogInfo,
        LOGERROR,
        "Could not find the '%s' value '%f' in '%s'.",
        timeName,
        target,
        fileName
    );
}

/**
@brief Check that the weather input files of every active weather variable
provide values until the last day of a year

@param[in] SW_netCDFIn Constant netCDF input file information
@param[in] SW_PathInputs Struct of type SW_PATH_INPUTS which
holds basic information about input files and values
@param[in] fileIndex Index of the weather input files that contain @p year
@param[in] year Calendar year
@param[in] fullYearDays Number of days in @p year (of the weather calendar)
@param[in] system Unit system (udunits2)
@param[out] LogInfo Holds information dealing with logfile output

@return swTRUE if the time values of every active weather variable reach
the last day of @p year; swFALSE otherwise
*/
static Bool weather_has_full_year(
    SW_NETCDF_IN *SW_netCDFIn,
    SW_PATH_INPUTS *SW_PathInputs,
    unsigned int fileIndex,
    TimeInt year,
    TimeInt fullYearDays,
    ut_system *system,
    LOG_INFO *LogInfo
) {
    int weathVar;
    int ncFileID = -1;
    char *timeName;
    char *timeUnit = NULL;
    double *timeVals = NULL;
    size_t timeSize = 0;
    double valDoy1;
    double valLastDoy;
    char newCalUnit[MAX_FILENAMESIZE] = "\0";
    Bool hasFullYear = swTRUE;

    (void) snprintf(
        newCalUnit, MAX_FILENAMESIZE, "days since %u-01-01 00:00:00", year
    );

    for (weathVar = 1; hasFullYear && weathVar < numVarsInKey[eSW_InWeather];
         weathVar++) {
        if (!SW_netCDFIn->readInVars[eSW_InWeather][weathVar + 1]) {
            continue;
        }

        timeName = SW_netCDFIn->inVarInfo[eSW_InWeather][weathVar][INTAXIS];

        SW_NC_open_mode(
            SW_PathInputs->ncWeatherInFiles[weathVar][fileIndex],
            NC_NOWRITE,
            &ncFileID,
            LogInfo
        );
        if (LogInfo->stopRun) {
            goto freeMem;
        }

        SW_NC_get_str_att_val(ncFileID, timeName, "units", &timeUnit, LogInfo);
        if (LogInfo->stopRun) {
            goto freeMem;
        }

        get_temporal_vals(ncFileID, &timeVals, timeName, &timeSize, LogInfo);
        if (LogInfo->stopRun) {
            goto freeMem;
        }

        if (timeSize == 0) {
            hasFullYear = swFALSE;
        } else {
            // NOLINTBEGIN(clang-analyzer-core.NullDereference)
            // Same first-day convention as calc_temporal_weather_indices()
            valDoy1 = conv_times(system, timeUnit, newCalUnit) +
                      ((fmod(timeVals[timeSize - 1], 1.0) == 0.0) ? 0.0 : 0.5);
            valLastDoy = valDoy1 + (double) (fullYearDays - 1);
            hasFullYear = (Bool) GE(timeVals[timeSize - 1], valLastDoy);
            // NOLINTEND(clang-analyzer-core.NullDereference)
        }

        free(timeVals);
        timeVals = NULL;
        nc_close(ncFileID);
        ncFileID = -1;
    }

freeMem: {
    if (!isnull(timeVals)) {
        free(timeVals);
    }

    if (!isnull(timeUnit)) {
        free((void *) timeUnit);
    }

    if (ncFileID > -1) {
        nc_close(ncFileID);
    }
}

    return (Bool) (hasFullYear && !LogInfo->stopRun);
}

/**
@brief Similar to that of the spatial coordinates, the temporal information
provided in weather input files will not be something that the program can
understand, so this function will generate indices that we can understand
and use to index through the time dimension in weather input files

@param[in] SW_netCDFIn Constant netCDF input file information
@param[out] SW_PathInputs Struct of type SW_PATH_INPUTS which
holds basic information about input files and values
@param[in] startYr Start year of the simulation
@param[in] endYr End year of the simulation
@param[in] lastDoy Last day of year in last year of simulation
@param[in] estStartYr Start year of weather generator coefficient estimation
(used if "estWeathGenCoeff" is enabled)
@param[in] estEndYr End year of weather generator coefficient estimation
(used if "estWeathGenCoeff" is enabled)
@param[in] estWeathGenCoeff Estimate weather generator coefficients
@param[out] LogInfo Holds information dealing with logfile output
*/
static void calc_temporal_weather_indices(
    SW_NETCDF_IN *SW_netCDFIn,
    SW_PATH_INPUTS *SW_PathInputs,
    TimeInt startYr,
    TimeInt endYr,
    TimeInt estStartYr,
    TimeInt estEndYr,
    TimeInt lastDoy,
    Bool estWeathGenCoeff,
    LOG_INFO *LogInfo
) {

    TimeInt year;
    unsigned int fileIndex = 0;
    int probeIndex = -1;
    int varIndex = 1;
    unsigned int weatherEnd;
    Bool hasCalOverride = swFALSE;
    char *weatherCal = NULL;
    char *fileName;
    double valDoy1 = 0.0;
    double valDoy1Add = 0.0;
    TimeInt fullYearDays;
    Bool hasFullYear;

    unsigned int numWeathFiles = SW_PathInputs->ncNumWeatherInFiles;
    char **weathInFiles = NULL;

    int ncFileID = -1;

    char newCalUnit[MAX_FILENAMESIZE] = "\0";
    char *calTypeUnit = NULL;
    char *timeName = NULL;
    Bool calIsNoLeap = swFALSE;
    Bool calIsAllLeap = swFALSE;
    Bool checkCal = swTRUE;
    Bool lastYear;
    double *timeVals = NULL;
    size_t timeSize = 0;
    char *calOverride = NULL;
    TimeInt yearIndex;

    const TimeInt nYearsInWeathFiles =
        SW_PathInputs->ncWeatherInStartEndYrs[numWeathFiles - 1][1] -
        SW_PathInputs->ncWeatherInStartEndYrs[0][0] + 1;
    const TimeInt startWeathYear = SW_PathInputs->ncWeatherInStartEndYrs[0][0];
    const TimeInt endWeathYear =
        SW_PathInputs->ncWeatherInStartEndYrs[numWeathFiles - 1][1];

    ut_system *system;

    /* silence udunits2 error messages */
    ut_set_error_message_handler(ut_ignore);

    /* Load unit system database */
    system = ut_read_xml(NULL);

    if ((startYr < startWeathYear || endYr > endWeathYear ||
         startYr > endWeathYear) ||
        (estWeathGenCoeff &&
         (estStartYr < startWeathYear || estEndYr > endWeathYear ||
          estStartYr > endWeathYear))) {

        LogError(
            LogInfo,
            LOGERROR,
            "Total weather year range must contain all simulation/estimation "
            "years. "
            "Weather range: %u - %u | Simulation range: %u - %u | Estimation "
            "range: %u - %u",
            startWeathYear,
            endWeathYear,
            startYr,
            endYr,
            estStartYr,
            estEndYr
        );
        return;
    }

    /* Get the first available list of input files */
    while (probeIndex == -1) {
        probeIndex = (SW_netCDFIn->readInVars[eSW_InWeather][varIndex + 1]) ?
                         varIndex :
                         -1;

        if (probeIndex == -1) {
            varIndex++;
        }
    }

    weathInFiles = SW_PathInputs->ncWeatherInFiles[varIndex];
    timeName = SW_netCDFIn->inVarInfo[eSW_InWeather][varIndex][INTAXIS];

    calOverride = SW_netCDFIn->weathCalOverride[varIndex];
    hasCalOverride = (Bool) (strcmp(calOverride, "NA") != 0);

    SW_NCIN_alloc_weather_indices_years(
        &SW_PathInputs->ncWeathYrStartIndex,
        nYearsInWeathFiles,
        &SW_PathInputs->numDaysInYear,
        nYearsInWeathFiles,
        LogInfo
    );
    if (LogInfo->stopRun) {
        return; /* Exit function prematurely due to error */
    }

    SW_PathInputs->nYearsWeathToStart = startYr - startWeathYear;
    SW_PathInputs->nYearsWeathToEstStart = estStartYr - startWeathYear;

    /* Go through each year and get the indices within the input file(s) */
    for (year = startWeathYear; year <= endWeathYear; year++) {
        yearIndex = year - startWeathYear;

        if ((year < startYr || year > endYr) &&
            (!estWeathGenCoeff || (year < estStartYr || year > estEndYr))) {

            continue;
        }

        weatherEnd = SW_PathInputs->ncWeatherInStartEndYrs[fileIndex][1];
        lastYear = (Bool) (year == endYr);

        /* Increment file and reset all information for a new file */
        if (year > weatherEnd) {
            if (fileIndex + 1 >= numWeathFiles) {
                LogError(
                    LogInfo,
                    LOGERROR,
                    "No weather input file covers the year %u "
                    "(last file '%s' ends with %u).",
                    year,
                    weathInFiles[fileIndex],
                    weatherEnd
                );
                goto freeMem;
            }

            while (SW_PathInputs->ncWeatherInStartEndYrs[fileIndex][1] < year) {
                fileIndex++;
            }
            nc_close(ncFileID);

            ncFileID = -1;
        }

        fileName = weathInFiles[fileIndex];

        if (ncFileID == -1) {
            SW_NC_open_mode(fileName, NC_NOWRITE, &ncFileID, LogInfo);
            if (LogInfo->stopRun) {
                goto freeMem;
            }
        }

        /* Get information from new file if it's newly opened */
        if (checkCal) {
            if (!hasCalOverride) {
                SW_NC_get_str_att_val(
                    ncFileID, timeName, "calendar", &calTypeUnit, LogInfo
                );
                if (LogInfo->stopRun) {
                    goto freeMem;
                }

                weatherCal = Str_Dup(calTypeUnit, LogInfo);
            } else {
                weatherCal = Str_Dup(calOverride, LogInfo);
            }
            if (LogInfo->stopRun) {
                goto freeMem;
            }
        }
        SW_NC_get_str_att_val(
            ncFileID, timeName, "units", &calTypeUnit, LogInfo
        );
        if (LogInfo->stopRun) {
            goto freeMem;
        }

        if (checkCal) {
            checkCal = swFALSE;

            // NOLINTNEXTLINE(readability-suspicious-call-argument)
            determine_valid_cal(
                weatherCal,
                calTypeUnit,
                &calIsNoLeap,
                &calIsAllLeap,
                fileName,
                LogInfo
            );
            if (LogInfo->stopRun) {
                goto freeMem;
            }
        }

        (void) snprintf(
            newCalUnit, MAX_FILENAMESIZE, "days since %u-01-01 00:00:00", year
        );

        get_temporal_vals(ncFileID, &timeVals, timeName, &timeSize, LogInfo);
        if (LogInfo->stopRun) {
            goto freeMem;
        }

        if (timeSize <= 0) {
            LogError(
                LogInfo,
                LOGERROR,
                "Time dimension size must be > 0 in '%s'.",
                fileName
            );
            goto freeMem;
        }

        // NOLINTBEGIN(clang-analyzer-core.NullDereference)
        /* Calculate the first day of the year in nc file
           the provided time values may be double whole numbers
           rather than x.5, so check to see if you do the + 0.5
           at the end of the calculation */
        valDoy1Add = (fmod(timeVals[timeSize - 1], 1.0) == 0.0) ? 0.0 : 0.5;
        valDoy1 = conv_times(system, calTypeUnit, newCalUnit) + valDoy1Add;
        SW_PathInputs->numDaysInYear[year - startWeathYear] =
            num_nc_days_in_year(
                year, lastDoy, lastYear, calIsAllLeap, calIsNoLeap
            );

        /* Read the full last year if the files of all weather variables
           provide it (days after EndDoy are needed by annual predictors,
           see fill_weather_blocks() of SW_Control.c);
           otherwise, read until EndDoy */
        if (lastYear) {
            fullYearDays = num_nc_days_in_year(
                year, lastDoy, swFALSE, calIsAllLeap, calIsNoLeap
            );
            hasFullYear = weather_has_full_year(
                SW_netCDFIn,
                SW_PathInputs,
                fileIndex,
                year,
                fullYearDays,
                system,
                LogInfo
            );
            if (LogInfo->stopRun) {
                goto freeMem;
            }

            if (hasFullYear) {
                SW_PathInputs->numDaysInYear[year - startWeathYear] =
                    fullYearDays;
            }
        }
        get_startend_indices(
            &SW_PathInputs->ncWeathYrStartIndex[yearIndex],
            timeVals,
            timeSize,
            valDoy1,
            fileName,
            timeName,
            LogInfo
        );
        // NOLINTEND(clang-analyzer-core.NullDereference)
        if (LogInfo->stopRun) {
            goto freeMem;
        }

        free(timeVals);
        timeVals = NULL;
    }

freeMem: {
    if (!isnull(timeVals)) {
        free(timeVals);
        timeVals = NULL;
    }

    if (!isnull(calTypeUnit)) {
        free((void *) calTypeUnit);
        calTypeUnit = NULL;
    }

    if (!hasCalOverride && !isnull(weatherCal)) {
        free((void *) weatherCal);
        weatherCal = NULL;
    }

    if (ncFileID > -1) {
        nc_close(ncFileID);
    }

    ut_free_system(system);
}
}
#endif // SWUDUNITS

/**
@brief Free provided temporary locations for coordinate values

@param[out] tempCoords A list holding all of the temporary coordinate
lists to (possibly) be freed
@param[in] numCoordVars Number of coordinate variables to free
*/
static void free_tempcoords_close_files(
    double ***tempCoords, int numCoordVars
) {
    int index;

    for (index = 0; index < numCoordVars; index++) {
        if (!isnull(*(tempCoords[index]))) {
            free((void *) *(tempCoords[index]));
            *(tempCoords[index]) = NULL;
        }
    }
}

#if defined(SWUDUNITS)
/**
@brief Similar to what is done with text weather, find out the flags
for each weather input, this uses the "read in variable" flags instead
of those in the weather `weathsetup.in`

@param[in] SW_netCDFIn Constant netCDF input file information
@param[out] SW_WeatherIn Struct of type SW_WEATHER_INPUTS holding all relevant
information pretaining to meteorological input data
@param[out] LogInfo Holds information dealing with logfile output
*/
static void get_weather_flags(
    SW_NETCDF_IN *SW_netCDFIn,
    SW_WEATHER_INPUTS *SW_WeatherIn,
    LOG_INFO *LogInfo
) {
    int varNum;
    Bool *weathVarFlags = SW_netCDFIn->readInVars[eSW_InWeather];

    for (varNum = 1; varNum < numVarsInKey[eSW_InWeather]; varNum++) {
        SW_WeatherIn->dailyInputFlags[varNum - 1] = weathVarFlags[varNum + 1];
    }

    check_and_update_dailyInputFlags(
        SW_WeatherIn->use_cloudCoverMonthly,
        SW_WeatherIn->use_humidityMonthly,
        SW_WeatherIn->use_windSpeedMonthly,
        SW_WeatherIn->use_shortWaveRadMonthly,
        SW_WeatherIn->dailyInputFlags,
        LogInfo
    );
}
#endif // SWUDUNITS

/**
@brief Determine if the spatial coordinates within the input file
being tested is the same as that of which the program understands
(our own domain generated in `domain.nc`)

@param[in,out] SW_netCDFIn Constant netCDF input file information
@param[in] SW_PathInputs Struct of type SW_PATH_INPUTS which
holds basic information about input files and values
@param[in] spatialTol User-provided tolerance for comparing spatial coordinates
@param[in] domGeoCoordsAre2D Specifies if the geographic coordinates of the
simulation domain are 2-D (projected gridded domain)
@param[out] LogInfo Holds information dealing with logfile output
*/
static void determine_indexfile_use(
    SW_NETCDF_IN *SW_netCDFIn,
    SW_PATH_INPUTS *SW_PathInputs,
    const double spatialTol,
    Bool domGeoCoordsAre2D,
    LOG_INFO *LogInfo
) {
    int k;
    int ncFileID;
    int fIndex;

    char *fileName = NULL;
    char *axisNames[2] = {NULL, NULL}; /* Set later */
    char *yDimName;
    char *gridMap;

    size_t ySize = 0;
    size_t xSize = 0;
    size_t *dimSizes[] = {&ySize, &xSize};
    Bool coordVarIs2D = swFALSE;
    Bool inPrimCRSIsGeo;

    double *tempY = NULL;
    double *tempX = NULL;
    double **freeArr[] = {&tempY, &tempX};
    const int numFreeArr = 2;
    unsigned int weathFileIndex = SW_PathInputs->weathStartFileIndex;
    char *domDomType = SW_netCDFIn->inVarInfo[eSW_InDomain][0][INDOMTYPE];
    char *inDomType;

    ForEachNCInKey(k) {
        if (SW_netCDFIn->readInVars[k][0] && k > eSW_InDomain) {
            fIndex = 1;
            ncFileID = -1;

            /* Find the first input file within the key */
            while (!SW_netCDFIn->readInVars[k][fIndex + 1]) {
                fIndex++;
            }

            if (k == eSW_InWeather) {
                fileName =
                    SW_PathInputs->ncWeatherInFiles[fIndex][weathFileIndex];
            } else {
                fileName = SW_PathInputs->ncInFiles[k][fIndex];

                /* No need for an index file if domain.nc itself provides
                 * spatial coordinates */
                if (k == eSW_InSpatial &&
                    strcmp(
                        fileName, SW_PathInputs->ncInFiles[eSW_InDomain][vNCdom]
                    ) == 0) {
                    SW_netCDFIn->useIndexFile[k] = swFALSE;
                    continue;
                }
            }

            axisNames[0] = SW_netCDFIn->inVarInfo[k][fIndex][INYAXIS];
            axisNames[1] = SW_netCDFIn->inVarInfo[k][fIndex][INXAXIS];
            yDimName = SW_netCDFIn->inVarInfo[k][fIndex][INYDIM];
            inDomType = SW_netCDFIn->inVarInfo[k][fIndex][INDOMTYPE];

            if (strcmp(yDimName, "NA") == 0) {
                yDimName = axisNames[0];
            }

            gridMap = SW_netCDFIn->inVarInfo[k][fIndex][INGRIDMAPPING];
            inPrimCRSIsGeo =
                (Bool) (strcmp(gridMap, (char *) "latitude_longitude") == 0);

            SW_netCDFIn->useIndexFile[k] =
                (Bool) (strcmp(inDomType, domDomType) != 0);

            get_input_coordinates(
                SW_netCDFIn,
                &ncFileID,
                fileName,
                dimSizes,
                &coordVarIs2D,
                k,
                spatialTol,
                &tempY,
                &tempX,
                axisNames,
                yDimName,
                swTRUE,
                inPrimCRSIsGeo,
                domGeoCoordsAre2D,
                LogInfo
            );
            if (LogInfo->stopRun) {
                goto freeMem;
            }

            if (SW_netCDFIn->useIndexFile[k] &&
                !SW_netCDFIn->readInVars[k][1]) {

                LogError(
                    LogInfo,
                    LOGERROR,
                    "Detected need to use index file for the input key "
                    "'%s' but index file ('indexSpatial') input is "
                    "turned off.",
                    possInKeys[k]
                );
            }

        freeMem:
            nc_close(ncFileID);

            free_tempcoords_close_files(freeArr, numFreeArr);
            if (LogInfo->stopRun) {
                return;
            }
        } else {
            SW_netCDFIn->useIndexFile[k] = swFALSE;
        }
    }
}

/**
@brief Create the individual index variable(s) that were determined in
`get_index_vars_info()`

@param[out] varIDs
@param[in] numVarsToWrite Number of variables to write into the index file
@param[in] indexVarNames A list of all index variable names that are to be
created
@param[in] dimIDs Dimension identifiers for the index variables
@param[in] templateID New index file identifier to write to
@param[in] nDims Number of dimensions for each coordinate variable
@param[in] deflateLevel Level of deflation that will be used for the created
variable
@param[in] isInDomDiscrete Is input domain discrete (site-based)?
    Otherwise, the input domain is gridded.
@param[in] numAtts Number of attributes to give to each index variable(s)
@param[in] key Current input key these variables/file is meant for
@param[in] indexFileName Name of the newly created index file
@param[in] geoYCoordName Name of the geographical coordinate variable/dimension
latitude/y (user-provided)
@param[in] geoXCoordName Name of the geographical coordinate variable/dimension
longitude/x (user-provided)
@param[out] LogInfo Holds information dealing with logfile output
*/
static void create_index_vars(
    int varIDs[],
    int numVarsToWrite,
    char *indexVarNames[],
    int dimIDs[][2],
    int templateID,
    int nDims,
    int deflateLevel,
    Bool isInDomDiscrete,
    int numAtts,
    int key,
    char *indexFileName,
    char *geoYCoordName,
    char *geoXCoordName,
    LOG_INFO *LogInfo
) {
    int varNum;
    int attNum;

    char *indexVarAttNames[] = {
        (char *) "long_name",
        (char *) "comment",
        (char *) "units",
        (char *) "coordinates"
    };
    char *coordString = (char *) "%s %s";

    /* Size 3 - "long_name", "comment", "units" */
    /* Size 2 - maximum possible values to write out for variable(s) */
    char *indexVarAttVals[4][2] = {
        {/* long_name, set later dynamically */
         NULL,
         NULL
        },
        {/* comment */
         (char *) INDEX_COMMENT_PREFIX " of %s"
        },
        {/* units */
         (char *) "1"
        },
        {/* coordinates, set later */
         NULL
        }
    };

    char tempIndexVal[MAX_FILENAMESIZE];
    char tempCoord[MAX_FILENAMESIZE];
    char *tempIndexValPtr;
    unsigned int uintFillVal = NC_FILL_UINT;

    for (varNum = 0; varNum < numVarsToWrite; varNum++) {
        SW_NC_create_netCDF_var(
            &varIDs[varNum],
            indexVarNames[varNum],
            dimIDs[varNum],
            &templateID,
            NC_UINT,
            nDims,
            /* Default chunk sizes: chunks of one value each need much
               memory and time to read (HDF5 metadata per chunk) */
            NULL,
            deflateLevel,
            LogInfo
        );
        if (LogInfo->stopRun) {
            return;
        }

        /* Masked sites or grid cells get the fill value */
        SW_NC_write_att(
            "_FillValue",
            (void *) &uintFillVal,
            varIDs[varNum],
            templateID,
            1,
            NC_UINT,
            LogInfo
        );
        if (LogInfo->stopRun) {
            return;
        }

        if (isInDomDiscrete) {
            indexVarAttVals[0][0] = (char *) "site-position of %s";
        } else {
            indexVarAttVals[0][0] = (char *) "y-position of %s";
            indexVarAttVals[0][1] = (char *) "x-position of %s";
        }

        (void) snprintf(
            tempCoord,
            MAX_FILENAMESIZE,
            coordString,
            geoYCoordName,
            geoXCoordName
        );
        indexVarAttVals[3][0] = (char *) tempCoord;

        for (attNum = 0; attNum < numAtts; attNum++) {
            tempIndexVal[0] = '\0';

            tempIndexValPtr = tempIndexVal;
            switch (attNum) {
            case 0:
                (void) snprintf(
                    tempIndexVal,
                    MAX_FILENAMESIZE,
                    indexVarAttVals[attNum][varNum],
                    possInKeys[key]
                );
                break;
            case 1:
                (void) snprintf(
                    tempIndexVal,
                    MAX_FILENAMESIZE,
                    indexVarAttVals[attNum][0],
                    indexFileName
                );
                break;
            default:
                tempIndexValPtr = indexVarAttVals[attNum][0];
                break;
            }

            SW_NC_write_string_att(
                indexVarAttNames[attNum],
                tempIndexValPtr,
                varIDs[varNum],
                templateID,
                LogInfo
            );
            if (LogInfo->stopRun) {
                return;
            }
        }
    }
}

/**
@brief Select the domain coordinates that are matched with the coordinates
of an input file

@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
temporal/spatial information for a set of simulation runs
@param[in] inPrimCRSIsGeo Specifies if the primary CRS of the input file is
geographic
@param[out] domYCoords Latitude/y coordinates of the domain
@param[out] domXCoords Longitude/x coordinates of the domain
@param[out] domSizes Number of sites (twice), or number of rows and columns
of the domain
@param[out] domCoordsAre2D Specifies if the coordinates are 2-D (geographic
coordinates of a projected gridded domain)
@param[out] LogInfo Holds information on warnings and errors
(error if the domain lacks these coordinates)
*/
static void get_index_domain_points(
    SW_DOMAIN *SW_Domain,
    Bool inPrimCRSIsGeo,
    const double **domYCoords,
    const double **domXCoords,
    size_t domSizes[],
    Bool *domCoordsAre2D,
    LOG_INFO *LogInfo
) {
    SW_NETCDF_IN *SW_netCDFIn = &SW_Domain->netCDFInput;

    *domCoordsAre2D =
        (Bool) (inPrimCRSIsGeo &&
                !SW_Domain->OutDom.netCDFOutput.primary_crs_is_geographic &&
                !SW_Domain->isSimDomDiscrete);

    if (inPrimCRSIsGeo) {
        *domYCoords = SW_netCDFIn->domYCoordsGeo;
        *domXCoords = SW_netCDFIn->domXCoordsGeo;
        domSizes[0] = SW_netCDFIn->domYCoordGeoSize;
        domSizes[1] = SW_netCDFIn->domXCoordGeoSize;
    } else {
        *domYCoords = SW_netCDFIn->domYCoordsProj;
        *domXCoords = SW_netCDFIn->domXCoordsProj;
        domSizes[0] = SW_netCDFIn->domYCoordProjSize;
        domSizes[1] = SW_netCDFIn->domXCoordProjSize;
    }

    if (isnull(*domYCoords) || isnull(*domXCoords)) {
        LogError(
            LogInfo,
            LOGERROR,
            "The simulation domain lacks the %s coordinates that are "
            "needed to match it with an input that requires an index file.",
            (inPrimCRSIsGeo) ? "geographic" : "projected"
        );
    }
}

/**
@brief Coordinates of a site or grid cell of the simulation domain

@param[in] domYCoords Latitude/y coordinates of the domain
@param[in] domXCoords Longitude/x coordinates of the domain
@param[in] domSizes Number of sites (twice), or number of rows and columns
of the domain
@param[in] isSimDomDiscrete Is simulation domain discrete (site-based)?
    Otherwise, the simulation domain is gridded.
@param[in] domCoordsAre2D Specifies if the coordinates are 2-D
@param[in] point Site, or grid cell (row * number of columns + column)
@param[out] queryCoords Latitude/y and longitude/x of the site or grid cell
*/
static void get_domain_point(
    const double *domYCoords,
    const double *domXCoords,
    const size_t domSizes[],
    Bool isSimDomDiscrete,
    Bool domCoordsAre2D,
    size_t point,
    double queryCoords[]
) {
    size_t yPos = point;
    size_t xPos = point;

    if (!isSimDomDiscrete && !domCoordsAre2D) {
        yPos = point / domSizes[1];
        xPos = point % domSizes[1];
    }

    queryCoords[0] = domYCoords[yPos];
    queryCoords[1] = domXCoords[xPos];
}

/**
@brief Identify the active sites or grid cells of the simulation domain

A site or grid cell is inactive (masked) if its value of the domain variable
is the fill value; it is never simulated (see `fill_prog_status_netCDF_vals()`)
and needs no index value. All points are active if the domain variable has
no fill value.

@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
    temporal/spatial information for a set of simulation runs
@param[out] isActive Array of size `nSUIDs` (allocated here, in the order of
    the domain points); swTRUE for an active site or grid cell
@param[out] LogInfo Holds information on warnings and errors
*/
static void get_domain_active_points(
    SW_DOMAIN *SW_Domain, Bool **isActive, LOG_INFO *LogInfo
) {
    int domFileID = SW_Domain->SW_PathInputs.ncDomFileIDs[vNCdom];
    int domVarID = SW_Domain->netCDFInput.ncDomVarIDs[vNCdom];
    size_t nPoints = SW_Domain->nSUIDs;
    Bool hasFill =
        (Bool) (nc_inq_att(domFileID, domVarID, "_FillValue", NULL, NULL) ==
                NC_NOERR);
    long fillVal = 0;
    long *domVals = NULL;
    size_t point;

    *isActive = (Bool *) Mem_Malloc(
        nPoints * sizeof(Bool), "get_domain_active_points", LogInfo
    );
    if (LogInfo->stopRun) {
        return; /* Exit function prematurely due to error */
    }

    for (point = 0; point < nPoints; point++) {
        (*isActive)[point] = swTRUE;
    }

    if (!hasFill) {
        return;
    }

    fillVal = get_dom_fill_value(domFileID, domVarID, LogInfo);
    if (LogInfo->stopRun) {
        return; /* Exit function prematurely due to error */
    }

    domVals = (long *) Mem_Malloc(
        nPoints * sizeof(long), "get_domain_active_points", LogInfo
    );
    if (LogInfo->stopRun) {
        return; /* Exit function prematurely due to error */
    }

    if (nc_get_var_long(domFileID, domVarID, domVals) != NC_NOERR) {
        LogError(LogInfo, LOGERROR, "Could not read domain variable.");
    } else {
        for (point = 0; point < nPoints; point++) {
            (*isActive)[point] = (Bool) (domVals[point] != fillVal);
        }
    }

    free(domVals);
}

/**
@brief Determine and write indices for the given input key, in other
words, find and write out the translation index from what the programs
domain knows to the spatial point that the input file(s) provide

A site of the simulation domain is matched with the input site whose
coordinates are within the spatial tolerance; a site or grid cell is matched
with the grid cell of a gridded input that contains it (or, for a 1x1 input,
whose center is within the spatial tolerance); see `SW_DATA_queryTree()`.
The function reports an error if an active site or grid cell has no match;
inactive (masked) sites or grid cells get the fill value `NC_FILL_UINT`.

@param[in] domYCoords Latitude/y domain coordinates
@param[in] domXCoords Longitude/x domain coordinates
@param[in] domSizes Number of sites (twice), or number of rows and columns
of the domain
@param[in] domCoordsAre2D Specifies if the domain coordinates are 2-D
@param[in] isActive Specifies for each site or grid cell of the domain if it
is active (see `get_domain_active_points()`)
@param[in] yCoords Latitude/y coordinates read-in from the user-provided file
@param[in] xCoords Longitude/x coordinates read-in from the user-provided file
@param[in] isInDomDiscrete Is input domain discrete (site-based)?
    Otherwise, the input domain is gridded.
@param[in] isSimDomDiscrete Is simulation domain discrete (site-based)?
    Otherwise, the simulation domain is gridded.
@param[in] inPrimCRSIsGeo Specifies if the CRS in the provided input file is
geographical or projected
@param[in] indexVarIDs Identifiers of the created variable(s) in the new
index file that will be written to
@param[in] templateID New index file identifier to write to
@param[in] indexVarName Variable name(s) within the new index file to
write to and will hold the indices to translate from the programs domain
to the input file's domain
@param[in] indexFileName Name of the newly created index file
@param[in] inFileDimSizes Dimension sizes of the spatial coordinates within
the input file that the index file is being created for
@param[in] has2DCoordVars Specifies if the read-in coordinates from an input
file came from a 2-dimensional variable
@param[in] spatialTol User-provided tolerance for comparing spatial coordinates
@param[in] yxConvs A list of two unit converters for the coordinate variables
(one for y and one for x)
@param[out] LogInfo Holds information dealing with logfile output
*/
static void write_indices(
    const double *domYCoords,
    const double *domXCoords,
    const size_t domSizes[],
    Bool domCoordsAre2D,
    const Bool *isActive,
    const double *yCoords,
    const double *xCoords,
    Bool isInDomDiscrete,
    Bool isSimDomDiscrete,
    Bool inPrimCRSIsGeo,
    int indexVarIDs[],
    int templateID,
    char *indexVarName[],
    char *indexFileName,
    size_t **inFileDimSizes,
    Bool has2DCoordVars,
    double spatialTol,
    sw_converter_t *yxConvs[],
    LOG_INFO *LogInfo
) {
    SW_KD_TREE tree;
    const SW_KD_NODE *match = NULL;

    const int numIndexVars = (isInDomDiscrete) ? 1 : 2;
    const size_t nPoints =
        (isSimDomDiscrete) ? domSizes[0] : domSizes[0] * domSizes[1];
    size_t start[] = {0, 0};
    size_t count[] = {domSizes[0], (isSimDomDiscrete) ? 0 : domSizes[1]};

    unsigned int *indexVals[2] = {NULL, NULL};
    double queryCoords[2] = {0.};
    size_t point;
    int varNum;

    SW_DATA_create_tree(
        &tree,
        yCoords,
        xCoords,
        *(inFileDimSizes[0]),
        *(inFileDimSizes[1]),
        isInDomDiscrete,
        has2DCoordVars,
        inPrimCRSIsGeo,
        spatialTol,
        yxConvs,
        swTRUE,
        LogInfo
    );
    if (LogInfo->stopRun) {
        goto freeMem; /* Exit function prematurely due to error */
    }

    for (varNum = 0; varNum < numIndexVars; varNum++) {
        indexVals[varNum] = (unsigned int *) Mem_Malloc(
            sizeof(unsigned int) * nPoints, "write_indices", LogInfo
        );
        if (LogInfo->stopRun) {
            goto freeMem; /* Exit function prematurely due to error */
        }
    }

    for (point = 0; point < nPoints; point++) {
        if (!isActive[point]) {
            for (varNum = 0; varNum < numIndexVars; varNum++) {
                indexVals[varNum][point] = NC_FILL_UINT;
            }
            continue;
        }

        get_domain_point(
            domYCoords,
            domXCoords,
            domSizes,
            isSimDomDiscrete,
            domCoordsAre2D,
            point,
            queryCoords
        );

        match = SW_DATA_queryTree(&tree, queryCoords);

        if (isnull(match)) {
            if (isInDomDiscrete || tree.nNodes == 1) {
                LogError(
                    LogInfo,
                    LOGERROR,
                    "No input site/cell within SpatialTolerance of the "
                    "simulation site/grid cell at [%f, %f] (index file "
                    "'%s').",
                    queryCoords[0],
                    queryCoords[1],
                    indexFileName
                );
            } else {
                LogError(
                    LogInfo,
                    LOGERROR,
                    "The simulation site/grid cell at [%f, %f] lies outside "
                    "the input grid (index file '%s').",
                    queryCoords[0],
                    queryCoords[1],
                    indexFileName
                );
            }
            goto freeMem; /* Exit function prematurely due to error */
        }

        for (varNum = 0; varNum < numIndexVars; varNum++) {
            indexVals[varNum][point] = match->indices[varNum];
        }
    }

    for (varNum = 0; varNum < numIndexVars; varNum++) {
        SW_NC_write_vals(
            &indexVarIDs[varNum],
            templateID,
            indexVarName[varNum],
            indexVals[varNum],
            start,
            count,
            LogInfo
        );
        if (LogInfo->stopRun) {
            goto freeMem; /* Exit function prematurely due to error */
        }
    }

freeMem:
    free(indexVals[0]);
    free(indexVals[1]);
    SW_DATA_destroyTree(&tree);
}

/**
@brief Get the names and dimension lengths of the index variables that
will be created as a translation between the spatial coordinates contained
in the programs domain and the input file domain(s)

@param[in] inFileID Input file identifier
@param[in] templateID Identifier of the newly created index file
@param[in] domYName Name of the programs domain latitude/y axis/variable
@param[in] domXName Name of the programs domain longitude/x axis/variable
@param[in] isInDomDiscrete Is input domain discrete (site-based)?
    Otherwise, the input domain is gridded.
@param[out] nDims Number of dimensions for each coordinate variable
@param[out] dimIDs Identifier of the coordinate dimensions
@param[out] indexVarNames A list of all index variable names that are to be
created
@param[out] numVars Number of variables to create (1 - site, 2 - gridded)
@param[out] LogInfo Holds information dealing with logfile output
*/
static void get_index_vars_info(
    int inFileID,
    int *nDims,
    int templateID,
    char *domYName,
    char *domXName,
    int dimIDs[][2],
    Bool isInDomDiscrete,
    char *siteName,
    char *indexVarNames[],
    char *domName,
    int *numVars,
    LOG_INFO *LogInfo
) {
    int varNum;
    char *varNames[] = {domYName, domXName};
    char *varName;

    if (isInDomDiscrete && !SW_NC_dimExists(siteName, inFileID)) {
        LogError(
            LogInfo,
            LOGERROR,
            "Input spreadsheet claims to have site variable '%s' "
            "but it is not seen in the input nc file itself.",
            siteName
        );
    }

    indexVarNames[0] =
        (isInDomDiscrete) ? (char *) "site_index" : (char *) "y_index";
    indexVarNames[1] = (isInDomDiscrete) ? (char *) "" : (char *) "x_index";
    *numVars = (isInDomDiscrete) ? 1 : 2;

    for (varNum = 0; varNum < *numVars; varNum++) {
        varName = (isInDomDiscrete) ? varNames[varNum] : domName;

        SW_NC_get_vardimids(
            templateID, -1, varName, dimIDs[varNum], nDims, LogInfo
        );
        if (LogInfo->stopRun) {
            return;
        }
    }
}

/**
@brief Get attribute values of any type

@param[in] ncFileID File identifier to get value(s) from
@param[in] varID Variable identifier to get value(s) from
@param[in] attName Attribute name to get the value(s) of
@param[out] vals List of read-in values from the variable's attribute
@param[out] LogInfo Holds information on warnings and errors
*/
static void get_att_vals(
    int ncFileID, int varID, const char *attName, void *vals, LOG_INFO *LogInfo
) {
    char filePath[MAX_FILENAMESIZE] = "\0";
    char *fileName = (char *) "\0";
    char varName[MAX_LOG_SIZE] = "\0";

    if (nc_get_att(ncFileID, varID, attName, vals) != NC_NOERR) {
        SW_NC_get_nc_filename_for_msg(ncFileID, &fileName, filePath, LogInfo);
        if (LogInfo->stopRun) {
            return;
        }

        SW_NC_get_nc_varname_for_msg(ncFileID, varID, varName, LogInfo);
        if (LogInfo->stopRun) {
            return;
        }

        LogError(
            LogInfo,
            LOGERROR,
            "Could not get values from attribute '%s' (Variable: %s | File: "
            "%s).",
            attName,
            varName,
            fileName
        );
    }
}

/**
@brief Compare a user-provided input file against the program-generated/
user-provided index file to make sure the following criteria matches:
    * (Auxilary) Spatial coordinate variable names
    * Certain attributes of the CRS that we should expect

@param[in] inVarInfo List of lists that holds variable information for the
varible being checked within the given nc file
@param[in] indexFileID Index file identifier
@param[in] testFileID Testing file (input) identifier
@param[in] numSpatialVars The number of spatial variables to test for
@param[in] indexCRSName The name of the CRS variable within the index file
@param[in] testCRSName The name of the CRS variable within the input file
@param[in,out] LogInfo Holds information on warnings and errors
*/
static void check_input_file_against_index(
    char **inVarInfo,
    int indexFileID,
    int testFileID,
    char *indexCRSName,
    char *testCRSName,
    LOG_INFO *LogInfo
) {
    int index;
    int att;
    const int numDimsAndVars = 2;
    nc_type attType;

    size_t indexAttSize = 0;
    size_t testAttSize = 0;
    size_t *attSizes[] = {&indexAttSize, &testAttSize};
    Bool indexAttExists;
    Bool testAttExists;
    Bool *attExists[] = {&indexAttExists, &testAttExists};
    Bool indexCRSExists = SW_NC_varExists(indexFileID, indexCRSName);
    Bool testCRSExists = SW_NC_varExists(testFileID, testCRSName);

    int fileIDs[] = {indexFileID, testFileID};
    int indexVarID = -1;
    int testVarID = -1;
    int *varIDs[] = {&indexVarID, &testVarID};
    char *indexCRSAtt = NULL;
    char *testCRSAtt = NULL;
    char *unitsAtt = NULL;
    char **crsAttVals[] = {&indexCRSAtt, &testCRSAtt};
    const int numCrsAtts = 9;
    const char *crsAttNames[] = {
        "grid_mapping_name",
        "semi_major_axis",
        "inverse_flattening",
        "longitude_of_prime_meridian",
        "longitude_of_central_meridian",
        "latitude_of_projection_origin",
        "false_easting",
        "false_northing",
        "standard_parallel"
    };
    char *CRSNames[] = {indexCRSName, testCRSName};

    /* Standard parallel values 1 or 2 */
    double indexDoubleVals[2] = {0.0};
    double testDoubleVals[2] = {0.0};
    double *doubleVals[] = {indexDoubleVals, testDoubleVals};

    /* Identical CRS if present this includes testing for
       grid_mapping_name, semi_major_axis, inverse_flattening,
       longitude_of_central_meridian, latitude_of_projection_origin,
       false_easting, false_northing, and standard_parallel (if they exist);
       The for-loops that are contained within this conditional loop through
       the index file information (0) and the input file information (1),
       the specific type of information is dependent on the loop instance */
    if (indexCRSExists && testCRSExists) {
        for (index = 0; index < numDimsAndVars; index++) {
            SW_NC_get_var_identifier(
                fileIDs[index], CRSNames[index], varIDs[index], LogInfo
            );
            if (LogInfo->stopRun) {
                return;
            }
        }

        for (att = 0; att < numCrsAtts; att++) {
            for (index = 0; index < numDimsAndVars; index++) {
                att_exists(
                    fileIDs[index],
                    *varIDs[index],
                    crsAttNames[att],
                    attSizes[index],
                    attExists[index],
                    LogInfo
                );
                if (LogInfo->stopRun) {
                    return;
                }
            }

            if (indexAttExists && testAttExists) {
                SW_NC_get_att_type(
                    testFileID, testVarID, crsAttNames[att], &attType, LogInfo
                );
                if (LogInfo->stopRun) {
                    return;
                }

                if (attType == NC_CHAR || attType == NC_STRING) {
                    for (index = 0; index < numDimsAndVars; index++) {
                        SW_NC_get_str_att_val(
                            fileIDs[index],
                            CRSNames[index],
                            crsAttNames[att],
                            crsAttVals[index],
                            LogInfo
                        );
                        if (LogInfo->stopRun) {
                            return;
                        }
                    }

                    // `isnull()` should not be necessary here, it is only to
                    // silence Clang Tidy
                    if (isnull(testCRSAtt) ||
                        strcmp(indexCRSAtt, testCRSAtt) != 0) {
                        LogError(
                            LogInfo,
                            LOGERROR,
                            "The attribute '%s' under the CRS variables '%s' "
                            "and '%s' do not match.",
                            crsAttNames[att],
                            indexCRSName,
                            testCRSName
                        );
                        goto freeMem;
                    }
                } else if (attType == NC_DOUBLE) {
                    /* Compare the values of attributes that are of type
                       NC_DOUBLE, "standard_parallel" may have one or
                       two values, others should have one */
                    for (index = 0; index < numDimsAndVars; index++) {
                        get_att_vals(
                            fileIDs[index],
                            *varIDs[index],
                            crsAttNames[att],
                            (void *) doubleVals[index],
                            LogInfo
                        );
                        if (LogInfo->stopRun) {
                            goto freeMem;
                        }
                    }

                    if (indexAttSize == testAttSize) {
                        if (!EQ(indexDoubleVals[0], testDoubleVals[0]) ||
                            (indexAttSize == 2 &&
                             !EQ(indexDoubleVals[1], testDoubleVals[1]))) {

                            LogError(
                                LogInfo,
                                LOGERROR,
                                "The value(s) for the attribute '%s' do not "
                                "match between the input file and index "
                                "file.",
                                crsAttNames[att]
                            );
                            goto freeMem;
                        }
                    }
                }
            }
        }
    }

    /* Check input variable units */
    SW_NC_get_str_att_val(
        testFileID, inVarInfo[INNCVARNAME], "units", &unitsAtt, LogInfo
    );
    if (LogInfo->stopRun) {
        return;
    }

    if (strcmp(inVarInfo[INVARUNITS], "NA") != 0) {
        invalid_conv(inVarInfo[INVARUNITS], unitsAtt, LogInfo);
    }

freeMem:
    for (att = 0; att < numDimsAndVars; att++) {
        if (!isnull(*(crsAttVals[att]))) {
            free((void *) *(crsAttVals[att]));
            *(crsAttVals[att]) = NULL;
        }
    }

    if (!isnull(unitsAtt)) {
        free((void *) unitsAtt);
        unitsAtt = NULL;
    }
}

/**
@brief Set values identified by the netCDF as missing to NAN

@param[in] varType Type of the value that is being tested
@param[in] valHasMissing A list of flags that specify the methods
of determining a missing value that was provided by the user
@param[in] missingVals If there are any methods `valHasMissing` provided
by the user, this is a list of missing value(s) to compare the value
to and see if it is missing
@param[in,out] value Updated value after either setting it to missing
or converted value
*/
static void set_missing_val(
    nc_type varType,
    const Bool *valHasMissing,
    double *missingVals,
    double *value
) {
    const int missVal = 1;
    const int fillVal = 2;
    const int validMax = 3;
    const int validMin = 4;
    const int validRange = 5;
    double ncMissVal;
    Bool setMissing = swFALSE;

    if (valHasMissing[0] && !isnull(missingVals)) {

        setMissing =
            (Bool) (((valHasMissing[missVal] || valHasMissing[fillVal]) &&
                     EQ(*value, missingVals[0])) ||

                    (((valHasMissing[validMax] && valHasMissing[validMin]) ||
                      valHasMissing[validRange]) &&
                     (LT(*value, missingVals[0]) || GT(*value, missingVals[1])))
            );
    } else {
        switch (varType) {
        case NC_BYTE:
            ncMissVal = (double) (NC_FILL_BYTE);
            break;
        case NC_SHORT:
            ncMissVal = (double) (NC_FILL_SHORT);
            break;
        case NC_INT:
            ncMissVal = (double) (NC_FILL_INT);
            break;
        case NC_FLOAT:
            ncMissVal = (double) (NC_FILL_FLOAT);
            break;
        case NC_DOUBLE:
            ncMissVal = NC_FILL_DOUBLE;
            break;
        case NC_UBYTE:
            ncMissVal = (double) (NC_FILL_UBYTE);
            break;
        case NC_USHORT:
            ncMissVal = (double) (NC_FILL_USHORT);
            break;
        default: /* NC_UINT */
            ncMissVal = (double) (NC_FILL_UINT);
            break;
        }

        setMissing = (Bool) EQ(*value, ncMissVal);
    }
    if (setMissing) {
        /* We use NAN instead of SW_MISSING. NAN allows to distinguish between
        values equal to SOILWAT2's SW_MISSING but which are not
        truly missing as identified by the netCDF */
        *value = NAN;
    }
}

/*
@brief Calculates offset with mixed dimensions when reading more than
one site's/gridcell's worth of data to index to the next day, layer, etc.
within read data

@param[in] latOrder Index placement within `counts` in which the latitude
    count resides
@param[in] lonOrder Index placement within `counts` in which the longitude
    count resides
@param[in] count List of numbers specifying the number of
    values per dimension of the variable to read in
*/
static size_t calc_read_offset(
    int order, const int numCount, const size_t count[]
) {
    size_t val = 1;
    int cIndex;

    for (cIndex = order + 1; cIndex < numCount; cIndex++) {
        val *= (count[cIndex] > 0) ? count[cIndex] : 1;
    }

    return val;
}

/**
@brief Identify values as missing, unpack values, and apply unit conversion

Values are recognized as missing
(i) if they meet one of the conditions specified by the netCDF as missing, or
(ii) if they are NAN.

When reading in values from an nc file, we cannot expect them
to be the same type of NC_DOUBLE, so this function makes use of
a provided void pointer and converts the read value(s) from
the provided type to double (helper) and if we are to "unpack" the values,
this function also does that calculation given a value of
"scale_factor" and "add_offset"

@param[in] valHasMissing A list of flags specifying what type(s)
(if any) of methods the user provided for specifying how to
detect a missing input value
@param[in] missingVals Value(s) that specify when to determine
if a read-in value is missing (can be a single value or a range)
@param[in] readVals Temporary list of read-in double values to
transfer to `resVals`
@param[in] numVals Number of values that were read in to transfer from
one array to another
@param[in] varType Type of the variable that was read-in and will
be set with those value(s)
@param[in] scale_factor User-provided factor to multiply the read-in
values to "unpack" the value into a float/double (may be 0 if the
variable is not to be unpacked)
@param[in] add_offset User-provided offset to add to the product of
the read-in value(s) and scale_factor to "unpack" the value(s)
(may be 0 if the variable is not to be unpacked)
@param[in] unitConv Unit converter for the current variable that
we read in
@param[in] stride A stride value to properly index the read values to match
mixed variable dimensions
@param[in] sameIndexPlace Specifies if read values should be put into the
same index location as they were read from (swrcp), otherwise, start the value
setting at index 0 (anything but swrcp)
@param[in,out] resVals Resulting values which the actual destination
within a struct used within a simulation run, and values are scaled/set to
missing as needed
*/
static void set_read_vals(
    const Bool *valHasMissing,
    double *missingVals,
    const double *readVals,
    TimeInt numVals,
    nc_type varType,
    double scale_factor,
    double add_offset,
    sw_converter_t *unitConv,
    size_t stride,
    Bool sameIndexPlace,
    double *resVals
) {
    TimeInt valIndex;
    double *dest;
    Bool notMissingBefore;
    double readVal;
    size_t strideIndex;

    for (valIndex = 0; valIndex < numVals; valIndex++) {
        strideIndex = valIndex * stride;
        dest = (sameIndexPlace) ? &resVals[strideIndex] : &resVals[valIndex];

        readVal = readVals[strideIndex];
        notMissingBefore = (Bool) (isfinite(readVal));
        set_missing_val(varType, valHasMissing, missingVals, &readVal);

        if (notMissingBefore && isfinite(readVal)) {
            *dest = readVal;
            *dest *= scale_factor;
            *dest += add_offset;

#if defined(SWUDUNITS)
            if (!isnull(unitConv)) {
                *dest = cv_convert_double(unitConv, *dest);
            }
#else
            (void) unitConv;
#endif
        } else {
            *dest = SW_MISSING;
        }
    }
}

/**
@brief Condensed function to read topographical, spatial,
and climate inputs and convert the units from input nc files,
rather than having separate functions, this will specifically read
    - Latitude/longitude                             (inSpatial)
    - Elevation, slope, and aspect                   (inTopo)
    - Cloud cover, wind speed, relative humidity,
      snow density, and number of days with rain     (inClimate)
    - Tsoil_constant, alpha_soil_dry, alpha_soil_sat,
      paramSoilAlbedoDarkening                       (inSite)
    - probWetFollowWet, probWetFollowDry, pptAvg,
      pptSD, weeklyTMax, weeklyTMin, dailyVarTMax,
      dailyCovarTMaxMin, dailyCovarTMinMax,
      dailyVarTMin, CFTMaxWet, CFTMaxDry, CFTMinWet,
      CFTMinDry                                      (inMarkov)

@important This function handles both defines SWNETCDF without
    SWMPI and SWNETCDF with SWMPI

@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
temporal/spatial information for a set of simulation runs
@param[in] spatStart A list of size SW_NINKEYSNC storing calculated
start indices for netCDFs to read a subdomain worth of inputs
@param[in] spatCount A list of size SW_NINKEYSNC storing calculated
count sizes for netCDFs to read a subdomain worth of inputs
@param[in] convs List of all conversion systems throughout all
input keys
@param[in] tempVals An allocated space to store temporary input values
    for converting and setting into proper location
@param[out] SW_Runs A list of n active sites of comprehensive structs
of type SW_RUN containing all information in the simulation
@param[in,out] siteLogs Site-specific log states used to report missing
Markov coefficients
@param[out] LogInfo Holds information on warnings and errors
*/
static void read_stcsm_inputs(
    SW_DOMAIN *SW_Domain,
    size_t spatStart[][NC_DIMS],
    size_t spatCount[][NC_DIMS],
    sw_converter_t ***convs,
    double tempVals[],
    SW_RUN *SW_Runs,
    LOG_INFO *siteLogs,
    LOG_INFO *LogInfo
) {
    const size_t numDomSites = SW_Domain->nActiveSuidsProc;
    const Bool needMarkov =
        (Bool) (SW_Domain->SW_ConstInfo.WeatherIn.generateWeatherMethod == wgMKV
        );

    char ***inVarInfo;
    Bool *readInput;
    Bool isInDomDiscrete;

    size_t count[] = {0, 0, 0};
    size_t start[] = {0, 0, 0};
    int varNum;
    int adjVarNum;
    int keyNum;
    int fIndex;
    int varID;
    int ncFileID = -1;
    char *varName;
    nc_type *varTypes;
    nc_type varType;
    int *varIDs;
    double scaleFactor;
    double addOffset;
    Bool **missValFlags;
    double **doubleMissVals;
    int **dimOrderInVar;
    int numVals;
    size_t numSpatVals;
    int latIndex;
    int lonIndex;
    int timeIndex;
    size_t *keyInIdx;
    Bool *useIndexFile = SW_Domain->netCDFInput.useIndexFile;
    char *fileName;

    double **scaleAddFactors;
    const InKeys keys[] = {
        eSW_InSpatial, eSW_InTopo, eSW_InClimate, eSW_InSite, eSW_InMarkov
    };
    const int numKeys = (int) (sizeof(keys) / sizeof(keys[0]));
    InKeys currKey;
    size_t site;
    size_t siteIdx;
    size_t tempRead = 0;
    size_t stride = 1;
    Bool twoDSpat;
    Bool spatial1D;
    Bool keyHasTime;
    Bool readMarkovCoeffs = swFALSE;

    for (keyNum = 0; keyNum < numKeys; keyNum++) {
        currKey = keys[keyNum];
        inVarInfo = SW_Domain->netCDFInput.inVarInfo[currKey];
        readInput = SW_Domain->netCDFInput.readInVars[currKey];
        fIndex = 1;
        numVals = (currKey == eSW_InClimate) ? MAX_MONTHS : 1;

        if (!readInput[0] || (currKey == eSW_InMarkov && !needMarkov)) {
            continue;
        }

        while (!readInput[fIndex + 1]) {
            fIndex++;
        }

        varIDs = SW_Domain->SW_PathInputs.inVarIDs[currKey];
        varTypes = SW_Domain->SW_PathInputs.inVarTypes[currKey];
        scaleAddFactors = SW_Domain->SW_PathInputs.scaleAndAddFactVals[currKey];
        missValFlags = SW_Domain->SW_PathInputs.missValFlags[currKey];
        doubleMissVals = SW_Domain->SW_PathInputs.doubleMissVals[currKey];
        dimOrderInVar = SW_Domain->netCDFInput.dimOrderInVar[currKey];

        isInDomDiscrete = SW_Domain->netCDFInput.isInDomDiscrete[currKey];
        keyInIdx = (useIndexFile[currKey]) ?
                       SW_Domain->actSiteIdx[currKey] :
                       SW_Domain->actSiteIdx[eSW_InDomain];

        for (varNum = fIndex; varNum < numVarsInKey[currKey]; varNum++) {
            adjVarNum = varNum + 1;
            if (!readInput[adjVarNum]) {
                continue;
            }

            varID = varIDs[varNum];
            varType = varTypes[varNum];
            varName = inVarInfo[varNum][INNCVARNAME];
            latIndex = dimOrderInVar[varNum][0];
            lonIndex = dimOrderInVar[varNum][1];
            timeIndex = dimOrderInVar[varNum][3];

            scaleFactor = scaleAddFactors[varNum][0];
            addOffset = scaleAddFactors[varNum][1];

            twoDSpat = (Bool) (currKey == eSW_InSpatial &&
                               ((varNum == eiv_latitude && lonIndex > -1) ||
                                (varNum == eiv_longitude && latIndex > -1)));

            count[0] = count[1] = count[2] = 0;
            start[0] = start[1] = start[2] = 0;

            if (latIndex > -1) {
                start[latIndex] = spatStart[currKey][0];
                count[latIndex] = spatCount[currKey][0];
            }

            if (lonIndex > -1) {
                start[lonIndex] = spatStart[currKey][1];
                count[lonIndex] = spatCount[currKey][1];
            }

            /* Determine how many values we will be reading from the
            variables within this input key */
            if (timeIndex > -1) {
                if (currKey == eSW_InMarkov) {
                    // 5 = last MAX_DAYS variable --> currently std_ppt
                    count[timeIndex] = (varNum < 5) ? MAX_DAYS : MAX_WEEKS;
                    numVals = (int) count[timeIndex];
                } else { // eSW_InClimate
                    count[timeIndex] = MAX_MONTHS;
                }
            }

            fileName = SW_Domain->SW_PathInputs.ncInFiles[currKey][varNum];

            if (currKey == eSW_InMarkov &&
                SW_Domain->SW_ConstInfo.WeatherIn.estWeathGenCoeff &&
                !FileExists(fileName)) {
                continue;
            }

            SW_NC_open_mode(fileName, NC_NOWRITE, &ncFileID, LogInfo);
            checkReturn(LogInfo->stopRun);

            SW_NC_get_vals(
                ncFileID,
                &varID,
                varName,
                start,
                count,
                SW_NC_CONV_TO_DOUBLE,
                tempVals,
                LogInfo
            );
            checkJumpToLabel(LogInfo->stopRun, closeFile);

            if (currKey == eSW_InMarkov) {
                readMarkovCoeffs = swTRUE;
            }

            keyHasTime =
                (Bool) (currKey == eSW_InClimate || currKey == eSW_InMarkov);
            stride =
                calc_read_offset(keyHasTime ? timeIndex : latIndex, 3, count);

            spatial1D = (Bool) (currKey != eSW_InSpatial ||
                                (!twoDSpat && !isInDomDiscrete));

            for (site = 0; site < numDomSites; site++) {
                siteIdx = keyInIdx[site];

                double *values[][13] = {
                    /* must match possVarNames[eSW_InSpatial] */
                    {&SW_Runs[site].RunIn.ModelRunIn.latitude,
                     &SW_Runs[site].RunIn.ModelRunIn.longitude},
                    /* must match possVarNames[eSW_InTopo]
                        (without spatial index) */
                    {&SW_Runs[site].RunIn.ModelRunIn.elevation,
                     &SW_Runs[site].RunIn.ModelRunIn.slope,
                     &SW_Runs[site].RunIn.ModelRunIn.aspect},
                    /* must match possVarNames[eSW_InClimate]
                        (without spatial index) */
                    {SW_Runs[site].RunIn.SkyRunIn.cloudcov,
                     SW_Runs[site].RunIn.SkyRunIn.windspeed,
                     SW_Runs[site].RunIn.SkyRunIn.r_humidity,
                     SW_Runs[site].RunIn.SkyRunIn.snow_density,
                     SW_Runs[site].RunIn.SkyRunIn.n_rain_per_day,
                     SW_Runs[site].RunIn.SkyRunIn.shortWaveRad},
                    {&SW_Runs[site].RunIn.SiteRunIn.Tsoil_constant,
                     &SW_Runs[site].RunIn.SiteRunIn.alpha_soil_dry,
                     &SW_Runs[site].RunIn.SiteRunIn.alpha_soil_sat,
                     &SW_Runs[site].RunIn.SiteRunIn.paramSoilAlbedoDarkening},

                    /* must match possVarNames[eSW_InMarkov] */
                    {SW_Runs[site].MarkovIn.wetprob,
                     SW_Runs[site].MarkovIn.dryprob,
                     SW_Runs[site].MarkovIn.avg_ppt,
                     SW_Runs[site].MarkovIn.std_ppt,
                     SW_Runs[site].MarkovIn.wTempMax,
                     SW_Runs[site].MarkovIn.wTempMin,
                     SW_Runs[site].MarkovIn.tMaxVar,
                     SW_Runs[site].MarkovIn.tMaxMinCovar,
                     SW_Runs[site].MarkovIn.tMinVar,
                     SW_Runs[site].MarkovIn.cfxw,
                     SW_Runs[site].MarkovIn.cfxd,
                     SW_Runs[site].MarkovIn.cfnw,
                     SW_Runs[site].MarkovIn.cfnd}
                };

                if (!useIndexFile[currKey] && lonIndex > -1 &&
                    lonIndex < latIndex) {
                    /*
                        Transpose the site index if the spatial order is
                        not [lat, lon] but is instead [lon, lat]
                        */
                    siteIdx = transpose_site_idx(
                        siteIdx, count[latIndex], count[lonIndex]
                    );
                }

                tempRead = siteIdx;
                if (keyHasTime) {
                    if (lonIndex > -1) {
                        if (timeIndex > latIndex && timeIndex > lonIndex) {
                            tempRead = siteIdx * count[timeIndex];
                        } else if (timeIndex < latIndex &&
                                   timeIndex < lonIndex) {
                            tempRead = siteIdx;
                        } else {
                            if (latIndex > lonIndex) {
                                tempRead = (siteIdx / count[latIndex]) *
                                               count[latIndex] *
                                               count[timeIndex] +
                                           (siteIdx % count[latIndex]);
                            } else {
                                tempRead = (siteIdx / count[lonIndex]) *
                                               count[lonIndex] *
                                               count[timeIndex] +
                                           (siteIdx % count[lonIndex]);
                            }
                        }
                    } else { // Site domain
                        tempRead = (timeIndex > latIndex) ?
                                       (count[timeIndex] * siteIdx) :
                                       siteIdx;
                    }
                }

                if (currKey != eSW_InSpatial || !spatial1D) {
                    set_read_vals(
                        missValFlags[varNum],
                        isnull(doubleMissVals) ? NULL : doubleMissVals[varNum],
                        &tempVals[tempRead],
                        numVals,
                        varType,
                        scaleFactor,
                        addOffset,
                        convs[currKey][varNum],
                        stride,
                        swFALSE,
                        values[keyNum][varNum - 1]
                    );
                } else {
                    if (isInDomDiscrete) {
                        numSpatVals = (varNum == eiv_longitude) ?
                                          spatCount[eSW_InDomain][0] :
                                          1;
                    } else {
                        numSpatVals = spatCount[eSW_InDomain][1];
                    }

                    *(values[0][varNum - 1]) =
                        (varNum == eiv_latitude) ?
                            tempVals[siteIdx / numSpatVals] :
                            tempVals[siteIdx % numSpatVals];

#if defined(SWUDUNITS)
                    if (!isnull(convs[currKey][varNum])) {
                        *(values[0][varNum - 1]) = cv_convert_double(
                            convs[currKey][varNum], *(values[0][varNum - 1])
                        );
                    }
#endif
                }
            }

            nc_close(ncFileID);
            ncFileID = -1;
        }
    }

    if (readMarkovCoeffs) {
        SW_MKV_check_wgen_coeffs(SW_Runs, numDomSites, siteLogs);
    }

    for (site = 0; site < numDomSites; site++) {
        SW_Runs[site].RunIn.ModelRunIn.isnorth =
            (Bool) (GT(SW_Runs[site].RunIn.ModelRunIn.latitude, 0.0));

        SW_MDL_validate_spatial_info(
            SW_Runs[site].RunIn.ModelRunIn.latitude,
            SW_Runs[site].RunIn.ModelRunIn.elevation,
            SW_Runs[site].RunIn.ModelRunIn.slope,
            SW_Runs[site].RunIn.ModelRunIn.aspect,
            LogInfo
        );
        if (LogInfo->stopRun) {
            goto closeFile;
        }
    }

closeFile:
    if (ncFileID > -1) {
        nc_close(ncFileID);
    }
}

/**
@brief Read an attribute value(s) to specify a way to detect
a missing value when reading inputs later programs before running
simulations

@param[in] ncFileID Identifier of the file that contains the variable
with the attribute to read
@param[in] varID Identifier of the variable that has the attribute to read
@param[in] varNum Variable number within an input key
@param[in] attName Name of the attribute that will be read
@param[in] attType Type of the attribute to give proper storage
to
@param[out] doubleMissValsRes Array of two values for every
variable within an input key to specify missing values
@param[out] LogInfo Holds information dealing with logfile output
*/
static void read_miss_vals(
    int ncFileID,
    int varID,
    int varNum,
    char *attName,
    nc_type attType,
    double **doubleMissValsRes,
    LOG_INFO *LogInfo
) {
    int typeIndex = (attType != NC_BYTE) ? attType - 2 : attType - 1;
    char byteMissVals[] = {(char) 0, (char) 0};
    short shortMissVals[] = {0, 0};
    int intMissVals[] = {0, 0};
    float floatMissVals[] = {0.0f, 0.0f};
    double doubleMissVals[] = {0.0, 0.0};
    unsigned char uByteMissVals[] = {0, 0};
    unsigned short uShortMissVals[] = {0, 0};
    unsigned int uIntMissVals[] = {0, 0};
    void *valPtrs[] = {
        (void *) byteMissVals,
        (void *) shortMissVals,
        (void *) intMissVals,
        (void *) floatMissVals,
        (void *) doubleMissVals,
        (void *) uByteMissVals,
        (void *) uShortMissVals,
        (void *) uIntMissVals
    };
    void *valPtr = valPtrs[typeIndex];
    double tempMaxMissVal = SW_MISSING;

    if (attType < NC_BYTE || attType == NC_CHAR || attType > NC_UINT) {
        LogError(
            LogInfo,
            LOGERROR,
            "Retrieved a type of attribute that is not supported. The "
            "attribute types for missing value specifiers ('missing_value', "
            "'range_max', 'range_min', 'valid_range', '_FillValue') are "
            "byte, ubyte, short, ushort, int, uint, float, and double."
        );
        return;
    }

    get_att_vals(ncFileID, varID, attName, valPtr, LogInfo);

    if (strcmp(attName, "valid_min") == 0) {
        tempMaxMissVal = doubleMissValsRes[varNum][0];
    }

    switch (attType) {
    case NC_BYTE:
        doubleMissValsRes[varNum][0] = (double) byteMissVals[0];
        doubleMissValsRes[varNum][1] = (double) byteMissVals[1];
        break;
    case NC_SHORT:
        doubleMissValsRes[varNum][0] = (double) shortMissVals[0];
        doubleMissValsRes[varNum][1] = (double) shortMissVals[1];
        break;
    case NC_INT:
        doubleMissValsRes[varNum][0] = (double) intMissVals[0];
        doubleMissValsRes[varNum][1] = (double) intMissVals[1];
        break;
    case NC_FLOAT:
        doubleMissValsRes[varNum][0] = (double) floatMissVals[0];
        doubleMissValsRes[varNum][1] = (double) floatMissVals[1];
        break;
    case NC_DOUBLE:
        doubleMissValsRes[varNum][0] = doubleMissVals[0];
        doubleMissValsRes[varNum][1] = doubleMissVals[1];
        break;
    case NC_UBYTE:
        doubleMissValsRes[varNum][0] = (double) uByteMissVals[0];
        doubleMissValsRes[varNum][1] = (double) uByteMissVals[1];
        break;
    case NC_USHORT:
        doubleMissValsRes[varNum][0] = (double) uShortMissVals[0];
        doubleMissValsRes[varNum][1] = (double) uShortMissVals[1];
        break;
    default: /* NC_UINT */
        doubleMissValsRes[varNum][0] = (double) uIntMissVals[0];
        doubleMissValsRes[varNum][1] = (double) uIntMissVals[1];
        break;
    }

    /* Set the variable max/min to be [min, max] in `doubleMissValsRes */
    if (strcmp(attName, "valid_min") == 0) {
        doubleMissValsRes[varNum][1] = tempMaxMissVal;
    }
}

/**
@brief Gather values (if any) that will specify how to know values
are missing when reading input through nc files

@param[in] ncFileID Identifier of the file that contains the variable
with the attribute to read
@param[in] varID Identifier of the variable that has the attribute to read
@param[in] varNum Variable number within an input key
@param[in] inKey Current input key we are gathering missing information for
@param[out] missValFlags A list of flags for every variable of the input key
that specify the attribute-provided missing values
@param[out] doubleMissVals A list of values for every variable of the input key
that specify if a read-in value from nc files is missing
@param[out] LogInfo Holds information dealing with logfile output
*/
static void gather_missing_information(
    int ncFileID,
    int varID,
    int varNum,
    int inKey,
    Bool **missValFlags,
    double ***doubleMissVals,
    LOG_INFO *LogInfo
) {
    const int numMissAtts = 5;
    const char *missAttNames[] = {
        (char *) "missing_value",
        (char *) "_FillValue",
        (char *) "valid_max",
        (char *) "valid_min",
        (char *) "valid_range"
    };

    int attNum;
    Bool *hasMissFlag;
    size_t attSize;
    nc_type missAttType;

    for (attNum = 0; attNum < numMissAtts; attNum++) {
        hasMissFlag = &missValFlags[varNum][attNum + 1];

        att_exists(
            ncFileID,
            varID,
            (char *) missAttNames[attNum],
            &attSize,
            hasMissFlag,
            LogInfo
        );
        if (LogInfo->stopRun) {
            return;
        }

        if (*hasMissFlag) {
            missValFlags[varNum][0] = swTRUE;

            SW_NC_get_att_type(
                ncFileID,
                varID,
                (char *) missAttNames[attNum],
                &missAttType,
                LogInfo
            );
            if (LogInfo->stopRun) {
                return;
            }

            SW_NCIN_alloc_miss_vals(
                numVarsInKey[inKey], doubleMissVals, LogInfo
            );
            if (LogInfo->stopRun) {
                return;
            }

            read_miss_vals(
                ncFileID,
                varID,
                varNum,
                (char *) missAttNames[attNum],
                missAttType,
                *doubleMissVals,
                LogInfo
            );
            if (LogInfo->stopRun) {
                return;
            }
        }
    }
}

/**
@brief Understand the ordering of a variable's dimensions to use
later for understanding how to read information from input files

@param[in] ncFileID File identifier of the nc file being read
@param[in] varID Identifier of the nc variable to read
@param[in] isInDomDiscrete Is input domain discrete (site-based)?
    Otherwise, the input domain is gridded.
@param[in] varInfo Variable information for the variable we are
gathering dimension information from
@param[out] indices A list of indices that specify the order of the
dimensions in the variable header
@param[out] LogInfo Holds information dealing with logfile output
*/
static void get_variable_dim_order(
    int ncFileID,
    int varID,
    Bool isInDomDiscrete,
    char **varInfo,
    int *indices,
    LOG_INFO *LogInfo
) {
    char filePath[MAX_FILENAMESIZE] = "\0";
    char *fileName = (char *) "\0";
    char varName[MAX_LOG_SIZE] = "\0";

    int axisNum;
    int orderIndex = 0;
    const int maxNumDims = 5;
    int axisID;
    int readAxisID = 0;
    char *yDim = (strcmp(varInfo[INYDIM], "NA") == 0) ? varInfo[INYAXIS] :
                                                        varInfo[INYDIM];
    char *xDim = (strcmp(varInfo[INXDIM], "NA") == 0) ? varInfo[INXAXIS] :
                                                        varInfo[INXDIM];
    char *axisNames[] = {
        (isInDomDiscrete) ? varInfo[INSITENAME] : yDim,
        xDim,
        varInfo[INZAXIS],
        varInfo[INTAXIS],
        varInfo[INVAXIS]
    };
    int varDimIndex = 0;
    int dimIDs[] = {-1, -1, -1, -1, -1};
    int readVarDimIDs[] = {-1, -1, -1, -1, -1};
    Bool hasDim;

    /* Get the global dimension information (IDs if they exist) */
    for (axisNum = 0; axisNum < maxNumDims; axisNum++) {
        hasDim = SW_NC_dimExists(axisNames[axisNum], ncFileID);

        if (hasDim) {
            SW_NC_get_dim_identifier(
                ncFileID, axisNames[axisNum], &dimIDs[axisNum], LogInfo
            );
            if (LogInfo->stopRun) {
                return;
            }
        }
    }

    /* Get a list of dimension IDs from the current variable
       and compare that to the order of `axisNames` to specify
       what index a dimension should be placed when reading
       values from the variable, see `dimOrderInVar` within SW_NETCDF_IN
       for more information */
    if (nc_inq_vardimid(ncFileID, varID, readVarDimIDs) != NC_NOERR) {
        SW_NC_get_nc_filename_for_msg(ncFileID, &fileName, filePath, LogInfo);
        if (LogInfo->stopRun) {
            return;
        }

        SW_NC_get_nc_varname_for_msg(ncFileID, varID, varName, LogInfo);
        if (LogInfo->stopRun) {
            return;
        }

        LogError(
            LogInfo,
            LOGERROR,
            "Could not get dimension identifiers of '%s' in %s.",
            varName,
            fileName
        );
    }

    for (axisNum = 0; axisNum < maxNumDims; axisNum++) {
        axisID = dimIDs[axisNum];

        if (axisID > -1) {
            for (varDimIndex = 0; varDimIndex < maxNumDims; varDimIndex++) {
                readAxisID = readVarDimIDs[varDimIndex];

                if (readAxisID == axisID) {
                    indices[orderIndex] = varDimIndex;
                }
            }
        }

        orderIndex++;
    }
}

#if defined(SWNETCDF) && defined(SWUDUNITS)
/**
@brief Read the units of coordinate variables to convert from later
(if different than "m")

@param[in] ncFileID File identifier of the nc file being read
@param[in] yVarName Name of the y coordinate variable
@param[in] xVarName Name of the x coordinate variable
@param[out] varConv A list of two unit converters for the coordinate variables
(one for y and one for x)
@param[out] LogInfo Holds information dealing with logfile output
*/
static void get_proj_nc_units(
    int ncFileID,
    char *yVarName,
    char *xVarName,
    sw_converter_t *varConv[],
    LOG_INFO *LogInfo
) {
    int varNum;
    const int numVars = 2;
    char *varNames[] = {yVarName, xVarName};
    char *varUnit = NULL;
    const char *attName = "units";

    ut_system *system = NULL;
    ut_unit *unitFrom;
    ut_unit *unitTo;
    Bool convertible;

    /* silence udunits2 error messages */
    ut_set_error_message_handler(ut_ignore);

    /* Load unit system database */
    system = ut_read_xml(NULL);

    unitTo = ut_parse(system, "m", UT_UTF8);

    /* Get information about the projected variables so we
       can gather the attributes */
    for (varNum = 0; varNum < numVars; varNum++) {
        if (SW_NC_varExists(ncFileID, varNames[varNum])) {
            SW_NC_get_str_att_val(
                ncFileID, varNames[varNum], attName, &varUnit, LogInfo
            );
            if (LogInfo->stopRun) {
                return;
            }

            unitFrom = ut_parse(system, varUnit, UT_UTF8);
            convertible = (Bool) (ut_are_convertible(unitFrom, unitTo) != 0);

            if (convertible) {
                varConv[varNum] = ut_get_converter(unitFrom, unitTo);
            } else {
                LogError(
                    LogInfo,
                    LOGWARN,
                    "The coordinate variable '%s' is of a unit that is not "
                    "convertible from '%s'. The unit '%s' will be used.",
                    varNames[varNum],
                    "m",
                    varUnit
                );
                return;
            }

            ut_free(unitFrom);
        }
    }

    if (!isnull(varUnit)) {
        free((void *) varUnit);
        varUnit = NULL;
    }

    ut_free(unitTo);
    ut_free_system(system);
}
#endif /* SWNETCDF & SWUDUNITS */

/**
@brief Read the packing attributes `scale_factor` and `add_offset` of an
input variable

Each attribute is converted to double, whatever its numeric type in the
file (e.g., float or short). An attribute that is absent has its default
value (`scale_factor` = 1, `add_offset` = 0). An attribute must be numeric
and hold exactly one value (CF conventions).

@param[in] ncFileID Identifier of the open netCDF file
@param[in] varID Identifier of the variable
@param[in] varName Name of the variable (for messages)
@param[in] fileName Name of the file (for messages)
@param[out] scaleAdd Values of `scale_factor` (first element) and
    `add_offset` (second element)
@param[out] LogInfo Holds information on warnings and errors
*/
static void get_unpack_atts(
    int ncFileID,
    int varID,
    const char *varName,
    const char *fileName,
    double scaleAdd[],
    LOG_INFO *LogInfo
) {
    const int numUnpackAtts = 2;
    const double defaults[] = {1.0, 0.0};
    const char *unpackAttNames[] = {"scale_factor", "add_offset"};

    int attNum;
    size_t attSize = 0;
    Bool attExists = swFALSE;
    nc_type attType = NC_NAT;
    int result;

    for (attNum = 0; attNum < numUnpackAtts; attNum++) {
        scaleAdd[attNum] = defaults[attNum];

        att_exists(
            ncFileID,
            varID,
            unpackAttNames[attNum],
            &attSize,
            &attExists,
            LogInfo
        );
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }

        if (!attExists) {
            continue;
        }

        result =
            nc_inq_atttype(ncFileID, varID, unpackAttNames[attNum], &attType);
        if (result != NC_NOERR || attType == NC_CHAR || attType == NC_STRING) {
            LogError(
                LogInfo,
                LOGERROR,
                "Attribute '%s' of variable '%s' (%s) must be numeric.",
                unpackAttNames[attNum],
                varName,
                fileName
            );
            return; // Exit function prematurely due to error
        }

        /* Check the size after the type: the size of a text attribute is
           its number of characters, not its number of values */
        if (attSize != 1) {
            LogError(
                LogInfo,
                LOGERROR,
                "Attribute '%s' of variable '%s' (%s) must hold one value "
                "(found %zu).",
                unpackAttNames[attNum],
                varName,
                fileName,
                attSize
            );
            return; // Exit function prematurely due to error
        }

        /* Convert from any numeric type (an untyped read would copy the
           bytes of, e.g., a float into part of the double) */
        if (nc_get_att_double(
                ncFileID, varID, unpackAttNames[attNum], &scaleAdd[attNum]
            ) != NC_NOERR) {
            LogError(
                LogInfo,
                LOGERROR,
                "Could not read attribute '%s' of variable '%s' (%s).",
                unpackAttNames[attNum],
                varName,
                fileName
            );
            return; // Exit function prematurely due to error
        }
    }
}

#ifdef SWDEBUG
// since `get_unpack_atts` is static we cannot do unit tests unless
// we set it up as an externed function pointer
// NOLINTBEGIN(cppcoreguidelines-avoid-non-const-global-variables)
void (*test_get_unpack_atts)(int, int, const char *, const char *, double[], LOG_INFO *) =
    &get_unpack_atts;
// NOLINTEND(cppcoreguidelines-avoid-non-const-global-variables)
#endif

/**
@brief Before reading inputs, it is best to get certain information
to not have the need to query the information during the simulations
and being read many times; the information this function gathers is:
    - Variable identifiers
    - Variable types
    - Flags/values for having scale and add factor attribute per variable
    - Missing value specifiers
    - Size of the vertical dimension (number of soil layers) of each soil
      input

@param[in] SW_netCDFIn Constant netCDF input file information
@param[out] SW_PathInputs Struct of type SW_PATH_INPUTS which
holds basic information about input files and values
@param[out] LogInfo Holds information dealing with logfile output
*/
static void get_invar_information(
    SW_NETCDF_IN *SW_netCDFIn, SW_PATH_INPUTS *SW_PathInputs, LOG_INFO *LogInfo
) {
    int inKey;
    int *varID;
    int ncFileID = -1;
    int varNum;
    char ***inVarInfo;
    Bool **readInVars = SW_netCDFIn->readInVars;
    char **ncInFiles;
    char *fileName;
    char *varName;
    nc_type *varType;
    int startVar;
    Bool **missValFlags;
    size_t **numSoilVarLyrs = &SW_PathInputs->numSoilVarLyrs;
    unsigned int weathFileIndex = SW_PathInputs->weathStartFileIndex;
    Bool projCRS;

    ForEachNCInKey(inKey) {
        if (!readInVars[inKey][0] || inKey == eSW_InDomain) {
            if (inKey == eSW_InDomain) {
                inVarInfo = SW_netCDFIn->inVarInfo[eSW_InDomain];

                SW_netCDFIn->isInDomDiscrete[eSW_InDomain] =
                    (Bool) (strcmp(inVarInfo[0][INDOMTYPE], "s") == 0);
            }
            continue;
        }

        inVarInfo = SW_netCDFIn->inVarInfo[inKey];
        ncInFiles = SW_PathInputs->ncInFiles[inKey];
        startVar = 1;

        while (!readInVars[inKey][startVar + 1]) {
            startVar++;
        }

        projCRS =
            (Bool) (strcmp(
                        inVarInfo[startVar][INGRIDMAPPING], "latitude_longitude"
                    ) != 0);

        // Store flags if each input key has a site domain so this
        // information is not calculated repeatedly
        SW_netCDFIn->isInDomDiscrete[inKey] =
            (Bool) (strcmp(inVarInfo[startVar][INDOMTYPE], "s") == 0);

        SW_NCIN_alloc_sim_var_information(
            numVarsInKey[inKey],
            inKey,
            swTRUE,
            &SW_PathInputs->inVarIDs[inKey],
            &SW_PathInputs->inVarTypes[inKey],
            &SW_PathInputs->scaleAndAddFactVals[inKey],
            &SW_PathInputs->missValFlags[inKey],
            &SW_netCDFIn->dimOrderInVar[inKey],
            numSoilVarLyrs,
            LogInfo
        );
        if (LogInfo->stopRun) {
            return;
        }

        missValFlags = SW_PathInputs->missValFlags[inKey];

        for (varNum = startVar; varNum < numVarsInKey[inKey]; varNum++) {
            /* Check if this variable is not input by the user */
            if (!readInVars[inKey][varNum + 1]) {
                continue;
            }

            varID = &SW_PathInputs->inVarIDs[inKey][varNum];
            varName = inVarInfo[varNum][INNCVARNAME];
            varType = &SW_PathInputs->inVarTypes[inKey][varNum];

            if (inKey != eSW_InWeather) {
                fileName = ncInFiles[varNum];
            } else {
                fileName =
                    SW_PathInputs->ncWeatherInFiles[varNum][weathFileIndex];
            }

            if (inKey == eSW_InMarkov && !FileExists(fileName)) {
                continue;
            }

            /* Open file */
            SW_NC_open_mode(fileName, NC_NOWRITE, &ncFileID, LogInfo);
            if (LogInfo->stopRun) {
                return;
            }

            /* Get the variable identifier */
            SW_NC_get_var_identifier(ncFileID, varName, varID, LogInfo);
            if (LogInfo->stopRun) {
                goto closeFile;
            }

            /* Get variable type */
            get_var_type(ncFileID, *varID, varName, varType, LogInfo);
            if (LogInfo->stopRun) {
                goto closeFile;
            }

            /* Get scale and add factors (defaults if absent) */
            get_unpack_atts(
                ncFileID,
                *varID,
                varName,
                fileName,
                SW_PathInputs->scaleAndAddFactVals[inKey][varNum],
                LogInfo
            );
            if (LogInfo->stopRun) {
                goto closeFile;
            }

            /* Get missing value information (if any) */
            gather_missing_information(
                ncFileID,
                *varID,
                varNum,
                inKey,
                missValFlags,
                &SW_PathInputs->doubleMissVals[inKey],
                LogInfo
            );
            if (LogInfo->stopRun) {
                goto closeFile;
            }

            get_variable_dim_order(
                ncFileID,
                *varID,
                SW_netCDFIn->isInDomDiscrete[inKey],
                inVarInfo[varNum],
                SW_netCDFIn->dimOrderInVar[inKey][varNum],
                LogInfo
            );
            if (LogInfo->stopRun) {
                goto closeFile;
            }

            if (inKey == eSW_InSoil) {
                SW_NC_get_dimlen_from_dimname(
                    ncFileID,
                    inVarInfo[varNum][INZAXIS],
                    &(*numSoilVarLyrs)[varNum],
                    LogInfo
                );
                if (LogInfo->stopRun) {
                    goto closeFile;
                }
            }

#if defined(SWNETCDF) && defined(SWUDUNITS)
            if (projCRS && varNum == startVar) {
                get_proj_nc_units(
                    ncFileID,
                    inVarInfo[varNum][INYAXIS],
                    inVarInfo[varNum][INXAXIS],
                    SW_netCDFIn->projCoordConvs[inKey],
                    LogInfo
                );
                if (LogInfo->stopRun) {
                    goto closeFile;
                }
            }
#else
            (void) projCRS;
#endif

            nc_close(ncFileID);
            ncFileID = -1;
        }
    }

    SW_PathInputs->openInWeathFileID = (int *) Mem_Malloc(
        sizeof(int) * numVarsInKey[eSW_InWeather],
        "get_invar_information",
        LogInfo
    );
    checkJumpToLabel(LogInfo->stopRun, closeFile);

    for (varNum = 0; varNum < numVarsInKey[eSW_InWeather]; varNum++) {
        SW_PathInputs->openInWeathFileID[varNum] = -1;
    }

closeFile:
    if (ncFileID > -1) {
        nc_close(ncFileID);
    }
}

/**
@brief Read user-provided vegetation variable values

@important This function handles both defines SWNETCDF without
    SWMPI and SWNETCDF with SWMPI

@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
temporal/spatial information for a set of simulation runs
@param[in] vegConv A list of UDUNITS2 converters that were created
to convert input data to units the program can understand within the
"inVeg" input key
@param[in] tempVals An allocated space to store temporary input values
    for converting and setting into proper location
@param[out] inputs A list of structs of the type SW_RUN_INPUTS that
    will be filled with input
@param[out] SW_Runs A list of n active sites of comprehensive structs
of type SW_RUN containing all information in the simulation
@param[out] LogInfo Holds information on warnings and errors
*/
static void read_veg_inputs(
    SW_DOMAIN *SW_Domain,
    sw_converter_t **vegConv,
    double *tempVals,
    SW_RUN *SW_Runs,
    LOG_INFO *LogInfo
) {
    const size_t numSites = SW_Domain->nActiveSuidsProc;

    char ***inVarInfo = SW_Domain->netCDFInput.inVarInfo[eSW_InVeg];
    Bool *readInput = SW_Domain->netCDFInput.readInVars[eSW_InVeg];

    int varNum;
    int countVarsInVeg = numVarsInKey[eSW_InVeg];
    double *values = NULL;
    int fIndex = 1;
    int varID = -1;
    int ncFileID = -1;
    char *varName;
    nc_type varType;
    size_t count[4] = {0};
    size_t start[4] = {0};
    Bool varHasNotTime;
    Bool hasPFT;
    double scaleFactor;
    double addOffset;
    int **dimOrderInVar = SW_Domain->netCDFInput.dimOrderInVar[eSW_InVeg];
    double **scaleAddFactors =
        SW_Domain->SW_PathInputs.scaleAndAddFactVals[eSW_InVeg];
    Bool **missValFlags = SW_Domain->SW_PathInputs.missValFlags[eSW_InVeg];
    double **doubleMissVals =
        SW_Domain->SW_PathInputs.doubleMissVals[eSW_InVeg];
    int *varIDs = SW_Domain->SW_PathInputs.inVarIDs[eSW_InVeg];
    nc_type *varTypes = SW_Domain->SW_PathInputs.inVarTypes[eSW_InVeg];
    int latIndex;
    int lonIndex;
    int timeIndex;
    int pftIndex;
    int kVeg;
    int numSetVals;
    int vegVarGroupCase;
    size_t site;
    size_t writeIndex;
    size_t stride = 1;
    size_t inIdx;
    Bool useIndexFile = SW_Domain->netCDFInput.useIndexFile[eSW_InVeg];
    size_t *actSiteIdx = (useIndexFile) ? SW_Domain->actSiteIdx[eSW_InVeg] :
                                          SW_Domain->actSiteIdx[eSW_InDomain];
    size_t *helpSpatCount = SW_Domain->domCounts[eSW_InVeg];
    size_t *helpSpatStart = SW_Domain->domStartIndex[eSW_InVeg];

    char *fileName;

    while (!readInput[fIndex + 1]) {
        fIndex++;
    }

    for (varNum = fIndex; varNum < countVarsInVeg; varNum++) {
        if (!readInput[varNum + 1]) {
            continue;
        }

        /* Identify vegetation variable group and vegetation index */
        if (varNum == eiv_bareGroundfCover) {
            vegVarGroupCase = 0;
            kVeg = -1;

        } else if (varNum >= eiv_vegfCover[0] &&
                   varNum <= eiv_vegfCover[NVEGTYPES - 1]) {
            vegVarGroupCase = 1;
            kVeg = varNum - eiv_vegfCover[0];

        } else if (varNum >= eiv_vegLitter[0] &&
                   varNum <= eiv_vegLitter[NVEGTYPES - 1]) {
            vegVarGroupCase = 2;
            kVeg = varNum - eiv_vegLitter[0];

        } else if (varNum >= eiv_vegBiomass[0] &&
                   varNum <= eiv_vegBiomass[NVEGTYPES - 1]) {
            vegVarGroupCase = 3;
            kVeg = varNum - eiv_vegBiomass[0];

        } else if (varNum >= eiv_vegPctlive[0] &&
                   varNum <= eiv_vegPctlive[NVEGTYPES - 1]) {
            vegVarGroupCase = 4;
            kVeg = varNum - eiv_vegPctlive[0];

        } else if (varNum >= eiv_vegLAIconv[0] &&
                   varNum <= eiv_vegLAIconv[NVEGTYPES - 1]) {
            vegVarGroupCase = 5;
            kVeg = varNum - eiv_vegLAIconv[0];

        } else {
            vegVarGroupCase = -1;
            kVeg = -1;
        }

        varID = varIDs[varNum];
        varType = varTypes[varNum];
        varName = inVarInfo[varNum][INNCVARNAME];
        latIndex = dimOrderInVar[varNum][0];
        lonIndex = dimOrderInVar[varNum][1];
        timeIndex = dimOrderInVar[varNum][3];
        pftIndex = dimOrderInVar[varNum][4];

        start[0] = start[1] = start[2] = start[3] = 0;
        count[0] = count[1] = count[2] = count[3] = 0;
        start[latIndex] = helpSpatStart[0];
        count[latIndex] = helpSpatCount[0];

        if (lonIndex > -1) {
            start[lonIndex] = helpSpatStart[1];
            count[lonIndex] = helpSpatCount[1];
        }

        /* vegetation variables have time axis except cover */
        varHasNotTime = (Bool) (varNum == eiv_bareGroundfCover ||
                                (kVeg >= 0 && varNum == eiv_vegfCover[kVeg]));
        numSetVals = (varHasNotTime) ? 1 : MAX_MONTHS;
        if (!varHasNotTime && timeIndex > -1) {
            count[timeIndex] = MAX_MONTHS;
        }

        hasPFT = (Bool) (strcmp(inVarInfo[varNum][INVAXIS], "NA") != 0);
        if (hasPFT && pftIndex > -1) {
            start[pftIndex] = kVeg;
            count[pftIndex] = 1;
        }

        scaleFactor = scaleAddFactors[varNum][0];
        addOffset = scaleAddFactors[varNum][1];

        /* Read current vegetation input */
        fileName = SW_Domain->SW_PathInputs.ncInFiles[eSW_InVeg][varNum];

        SW_NC_open_mode(fileName, NC_NOWRITE, &ncFileID, LogInfo);
        checkReturn(LogInfo->stopRun);

        SW_NC_get_vals(
            ncFileID,
            &varID,
            varName,
            start,
            count,
            SW_NC_CONV_TO_DOUBLE,
            tempVals,
            LogInfo
        );
        checkJumpToLabel(LogInfo->stopRun, closeFile);

        stride = calc_read_offset(timeIndex, 4, count);

        for (site = 0; site < numSites; site++) {
            inIdx = actSiteIdx[site];

            /* Set values pointer to correct inputs.
                must match possVarNames[eSW_InVeg] (without spatial index) */
            switch (vegVarGroupCase) {
            case 0:
                values = &SW_Runs[site].RunIn.VegProdRunIn.bare_cov.fCover;
                break;

            case 1:
                values = &SW_Runs[site].RunIn.VegProdRunIn.veg.cov[kVeg].fCover;
                break;

            case 2:
                values = SW_Runs[site].RunIn.VegProdRunIn.veg.litter[kVeg];
                break;

            case 3:
                values = SW_Runs[site].RunIn.VegProdRunIn.veg.biomass[kVeg];
                break;

            case 4:
                values = SW_Runs[site].RunIn.VegProdRunIn.veg.pct_live[kVeg];
                break;

            case 5:
                values = SW_Runs[site].RunIn.VegProdRunIn.veg.lai_conv[kVeg];
                break;

            default:
                LogError(
                    LogInfo,
                    LOGERROR,
                    "Unknown case (%d) for vegetation varNum = %d",
                    vegVarGroupCase,
                    varNum
                );
                return; // Exit function prematurely due to error
                break;
            }

            if (!useIndexFile && lonIndex > -1 && lonIndex < latIndex) {
                /*
                    Transpose the site index if the spatial order is
                    not [lat, lon] but is instead [lon, lat]
                    */
                inIdx =
                    transpose_site_idx(inIdx, count[latIndex], count[lonIndex]);
            }

            /* Determine index for translating values */
            if (lonIndex > -1) {
                if (timeIndex > latIndex && timeIndex > lonIndex) {
                    writeIndex = inIdx * count[timeIndex];
                } else if (timeIndex < latIndex && timeIndex < lonIndex) {
                    writeIndex = inIdx;
                } else {
                    if (latIndex > lonIndex) {
                        writeIndex = (inIdx / count[latIndex]) *
                                         count[latIndex] * count[timeIndex] +
                                     (inIdx % count[latIndex]);
                    } else {
                        writeIndex = (inIdx / count[lonIndex]) *
                                         count[lonIndex] * count[timeIndex] +
                                     (inIdx % count[lonIndex]);
                    }
                }
            } else { // Site domain
                writeIndex =
                    (timeIndex > latIndex) ? (count[timeIndex] * inIdx) : inIdx;
            }

            set_read_vals(
                missValFlags[varNum],
                isnull(doubleMissVals) ? NULL : doubleMissVals[varNum],
                &tempVals[writeIndex],
                numSetVals,
                varType,
                scaleFactor,
                addOffset,
                vegConv[varNum],
                stride,
                swFALSE,
                values
            );
        }

        if (ncFileID > -1) {
            nc_close(ncFileID);
        }
    }

closeFile:
    if (ncFileID > -1) {
        nc_close(ncFileID);
    }
}

/** Derive missing soil properties from available properties and checks

The number of soil layers is inferred from the first n layers
with depth and width/thickness (if provided as input)
that are neither zero nor missing.

If \p hasConstSoilDepths, then the function checks that depth values are
consistent with the default soil depths (from text input "soils.in").

Otherwise (i.e., if not \p hasConstSoilDepths), missing properties are
calculated if possible
    - depth if width/thickness is provided as nc-input but not depth
    - width/thickness is provided as nc-input but not width/thickness
    - sand if clay and silt are provided but not sand
    - clay if sand and silt are provided but not clay
    - impermeability is set to 0 if not provided as nc-input
    - initial soil temperature is set to 0 if not provided as nc-input

The function also checks for consistency
    - between depth and width (if both provided as inputs)
    - between sand, silt, and clay (if all provided as nc-inputs)


@param[out] n_layers Number of layers of soil within the simulation run
@param[in,out] soilValues Array of pointers to soil variable arrays,
    see read_soil_inputs(), organized as #possVarNames[eSW_InSoil]
    (but without spatial index, transpiration coefficients, and SWRCp)
@param[in] readInVarsSoils Specifies which variables are to be read-in as
    soil inputs
@param[in] hasConstSoilDepths Specifies of all soil inputs provided
    by the user (if any) have the same depth profile
@param[in] depthsAllSoilLayers Depths of soil layers (cm),
    used if \p hasConstSoilDepths
@param[in] nMaxSoilLayers Largest number of soil layers across
    simulation domain
@param[out] LogInfo Holds information on warnings and errors
*/
static void derive_missing_soils(
    LyrIndex *n_layers,
    SW_SOIL_RUN_INPUTS *soilIn,
    const Bool *readInVarsSoils,
    Bool hasConstSoilDepths,
    const double depthsAllSoilLayers[],
    LyrIndex nMaxSoilLayers,
    double tempSilt[],
    LOG_INFO *LogInfo
) {
    Bool noDepth;
    Bool noWidth;
    double cumWidth = 0.;
    double sumTexture;
    Bool missingTexture;

    static const double toleranceSoilTexture = 1e-6;


    for (int slNum = 0; slNum < MAX_LAYERS; slNum++) {
        // Note: SW_SIT_init_run() will determine:
        //       n_evap_lyrs, n_transp_lyrs, deep_lyr
        // Here, determine new number of soil layers:
        //      soil layers end if depth or width is missing or 0
        noDepth =
            (hasConstSoilDepths || readInVarsSoils[eiv_soilLayerDepth + 1]) ?
                (Bool) (missing(soilIn->depths[slNum]) ||
                        ZRO(soilIn->depths[slNum])) :
                swFALSE;

        noWidth =
            (hasConstSoilDepths || readInVarsSoils[eiv_soilLayerWidth + 1]) ?
                (Bool) (missing(soilIn->width[slNum]) ||
                        ZRO(soilIn->width[slNum])) :
                swFALSE;

        if (noDepth || noWidth) {
            break;
        }

        (*n_layers)++;

        if (hasConstSoilDepths) {
            // Check that depth is consistent with depthsAllSoilLayers
            if (!EQ(soilIn->depths[slNum], depthsAllSoilLayers[slNum])) {
                LogError(
                    LogInfo,
                    LOGERROR,
                    "Depth (%f cm) of soil layer %d disagrees with "
                    "expected depth (%f cm).",
                    soilIn->depths[slNum],
                    slNum,
                    depthsAllSoilLayers[slNum]
                );
                return; // Exit function prematurely due to error
            }

        } else {
            // Calculate depth if width provided but not depth
            if (!readInVarsSoils[eiv_soilLayerDepth + 1] &&
                readInVarsSoils[eiv_soilLayerWidth + 1]) {
                if (slNum == 0) {
                    soilIn->depths[slNum] = soilIn->width[slNum];
                } else {
                    soilIn->depths[slNum] += soilIn->width[slNum];
                }
            }

            // Calculate width if depth provided but not width
            if (readInVarsSoils[eiv_soilLayerDepth + 1] &&
                !readInVarsSoils[eiv_soilLayerWidth + 1]) {
                if (slNum == 0) {
                    soilIn->width[slNum] = soilIn->depths[slNum];
                } else {
                    soilIn->width[slNum] =
                        soilIn->depths[slNum] - soilIn->depths[slNum - 1];
                }
            }

            // Calculate sand if clay and silt provided but not sand
            if (!readInVarsSoils[eiv_sand + 1] &&
                readInVarsSoils[eiv_silt + 1] &&
                readInVarsSoils[eiv_clay + 1]) {

                soilIn->fractionWeightMatric_sand[slNum] =
                    1 - (tempSilt[slNum] +
                         soilIn->fractionWeightMatric_clay[slNum]);
            }

            // Calculate clay if sand and silt provided but not clay
            if (readInVarsSoils[eiv_sand + 1] &&
                readInVarsSoils[eiv_silt + 1] &&
                !readInVarsSoils[eiv_clay + 1]) {
                soilIn->fractionWeightMatric_clay[slNum] =
                    1 - (tempSilt[slNum] +
                         soilIn->fractionWeightMatric_sand[slNum]);
            }

            // Set impermeability to 0 if not provided
            if (!readInVarsSoils[eiv_impermeability + 1]) {
                soilIn->impermeability[slNum] = 0.;
            }

            // Set avgLyrTempInit to 0 if not provided
            if (!readInVarsSoils[eiv_avgLyrTempInit + 1]) {
                soilIn->avgLyrTempInit[slNum] = 0.;
            }
        }

        // Check consistency between depth and width if both provided
        // (depth is provided by default if hasConstSoilDepths)
        if ((readInVarsSoils[eiv_soilLayerDepth + 1] || hasConstSoilDepths) &&
            readInVarsSoils[eiv_soilLayerWidth + 1]) {
            cumWidth += soilIn->width[slNum];

            if (!EQ(soilIn->depths[slNum], cumWidth)) {
                LogError(
                    LogInfo,
                    LOGERROR,
                    "Soil layer depth (%f cm) and width "
                    "(%f cm, cumulative = %f) are provided as inputs, "
                    "but they disagree in soil layer %d.",
                    soilIn->depths[slNum],
                    soilIn->width[slNum],
                    cumWidth,
                    slNum
                );
                return; // Exit function prematurely due to error
            }
        }

        // Check consistency between sand, silt, and clay if all provided
        if (readInVarsSoils[eiv_sand + 1] && readInVarsSoils[eiv_silt + 1] &&
            readInVarsSoils[eiv_clay + 1]) {

            missingTexture =
                (Bool) (missing(soilIn->fractionWeightMatric_sand[slNum]) ||
                        missing(tempSilt[slNum]) ||
                        missing(soilIn->fractionWeightMatric_clay[slNum]));

            if (missingTexture) {
                LogError(
                    LogInfo,
                    LOGERROR,
                    "Expected sand (%f), silt (%f) and clay (%f) as inputs "
                    "for soil layer %d but at least one is missing.",
                    missing(soilIn->fractionWeightMatric_sand[slNum]) ?
                        NAN :
                        soilIn->fractionWeightMatric_sand[slNum],
                    missing(tempSilt[slNum]) ? NAN : tempSilt[slNum],
                    missing(soilIn->fractionWeightMatric_clay[slNum]) ?
                        NAN :
                        soilIn->fractionWeightMatric_clay[slNum],
                    slNum + 1
                );
                return; // Exit function prematurely due to error
            }

            sumTexture = soilIn->fractionWeightMatric_sand[slNum] +
                         tempSilt[slNum] +
                         soilIn->fractionWeightMatric_clay[slNum];

            if (!EQ_w_tol(sumTexture, 1., toleranceSoilTexture)) {
                LogError(
                    LogInfo,
                    LOGERROR,
                    "Expected sand (%f), silt (%f) and clay (%f) as inputs "
                    "for soil layer %d but sum (%f) != 1.",
                    soilIn->fractionWeightMatric_sand[slNum],
                    tempSilt[slNum],
                    soilIn->fractionWeightMatric_clay[slNum],
                    slNum + 1,
                    sumTexture
                );
                return; // Exit function prematurely due to error
            }
        }
    }

    if (*n_layers > nMaxSoilLayers) {
        LogError(
            LogInfo,
            LOGERROR,
            "Number of soil layers (%d) is larger than "
            "domain-wide expected maximum number of soil layers (%d).",
            *n_layers,
            nMaxSoilLayers
        );
    }
}

/**
@brief Read inputs relating to the input key 'inSoil'

Uses soil information from the text input files if \p hasConstSoilDepths,
and replaces values of properties that are provided by nc-inputs.
Otherwise (i.e., if not \p hasConstSoilDepths), a new soil is created
from scratch and all information is obtained from nc-inputs.

See also derive_missing_soils() for determination of number of soil layers,
estimation of missing soil properties from available properties, and
consistency checks.

@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
    temporal/spatial information for a set of simulation runs
@param[in] hasConstSoilDepths Specifies of all soil inputs provided
    by the user (if any) have the same depth profile
@param[in] depthsAllSoilLayers Depths of soil layers (cm),
    used if \p hasConstSoilDepths
@param[in] soilConv A UDUNITS2 converter used to convert user-provided
    units to units that SW2 understands
@param[in] tempVals An allocated space to store temporary input values
    for converting and setting into proper location
@param[in] newSoilBuff A single (no SWMPI) or a list (SWMPI) of instances of
    SW_SOIL_RUN_INPUTS used as temporary storage when reading inputs
@param[out] SW_Runs A list of n active sites of comprehensive structs
of type SW_RUN containing all information in the simulation
@param[out] siteLogs A list of LOG_INFO of size [n active sites] that will
be returned with any site-specific errors/warnings
@param[out] mainLogInfo Holds information on warnings and errors
*/
static void read_soil_inputs(
    SW_DOMAIN *SW_Domain,
    Bool hasConstSoilDepths,
    const double depthsAllSoilLayers[],
    sw_converter_t **soilConv,
    double *tempVals,
    SW_SOIL_RUN_INPUTS *newSoilBuff,
    SW_RUN *SW_Runs,
    LOG_INFO *siteLogs,
    LOG_INFO *mainLogInfo
) {
    const Bool allocate = swTRUE;
    const Bool deallocate = swFALSE;

    const size_t numSites = SW_Domain->nActiveSuidsProc;
    const LyrIndex maxSoilLayers = SW_Domain->nMaxSoilLayers;

    char ***inVarInfo = SW_Domain->netCDFInput.inVarInfo[eSW_InSoil];
    Bool *readInputs = SW_Domain->netCDFInput.readInVars[eSW_InSoil];
    int **dimOrderInVar = SW_Domain->netCDFInput.dimOrderInVar[eSW_InSoil];

    int *varIDs = SW_Domain->SW_PathInputs.inVarIDs[eSW_InSoil];
    nc_type *varTypes = SW_Domain->SW_PathInputs.inVarTypes[eSW_InSoil];
    double **scaleAddFactors =
        SW_Domain->SW_PathInputs.scaleAndAddFactVals[eSW_InSoil];
    Bool **missValFlags = SW_Domain->SW_PathInputs.missValFlags[eSW_InSoil];
    double **doubleMissVals =
        SW_Domain->SW_PathInputs.doubleMissVals[eSW_InSoil];
    double *storePtr;
    double *tempSilt = NULL;

    int ncFileID = -1;
    int varID;
    size_t start[4] = {0}; /* Maximum of four dimensions */
    size_t count[4] = {0}; /* Maximum of four dimensions */
    Bool hasPFT;
    Bool isSwrcpVar;
    int numVarsInSoilKey = numVarsInKey[eSW_InSoil];
    char *varName;
    int vegIndex = 0;
    LyrIndex numLyrs;
    LyrIndex slIter;
    int latIndex;
    int lonIndex;
    int vertIndex;
    int pftWriteIndex;
    size_t site;
    size_t writeIndex;
    size_t input = 0;
    double *readPtr;
    size_t stride = 1;
    size_t inIdx;
    Bool useIndexFile = SW_Domain->netCDFInput.useIndexFile[eSW_InSoil];
    size_t *actSiteIdx = (useIndexFile) ? SW_Domain->actSiteIdx[eSW_InSoil] :
                                          SW_Domain->actSiteIdx[eSW_InDomain];
    size_t *helpSpatCount = SW_Domain->domCounts[eSW_InSoil];
    size_t *helpSpatStart = SW_Domain->domStartIndex[eSW_InSoil];
    double *nullPtr = NULL;

    double scaleFactor;
    double addOffset;

    int varNum;
    int fIndex = 1;

    char *fileName;

    SW_SOIL_RUN_INPUTS *soils = NULL;

    handle_silt_mem(
        allocate,
        maxSoilLayers,
        SW_Domain->nActiveSuidsProc,
        &tempSilt,
        mainLogInfo
    );
    checkReturn(mainLogInfo->stopRun);

    while (!readInputs[fIndex + 1]) {
        fIndex++;
    }

    /* Initialize soils */
    for (input = 0; input < numSites; input++) {
        SW_Runs[input].RunIn.SiteRunIn.n_layers = 0;

        if (!hasConstSoilDepths) {
            SW_SOIL_construct(&newSoilBuff[input]);
        }
    }

    for (varNum = fIndex; varNum < numVarsInSoilKey; varNum++) {
        if (!readInputs[varNum + 1] || (varNum == 1 && hasConstSoilDepths)) {
            continue;
        }

        latIndex = dimOrderInVar[varNum][0];
        lonIndex = dimOrderInVar[varNum][1];
        vertIndex = dimOrderInVar[varNum][2];
        pftWriteIndex = dimOrderInVar[varNum][4];
        hasPFT = (Bool) (pftWriteIndex > -1);
        varID = varIDs[varNum];
        varName = inVarInfo[varNum][INNCVARNAME];
        isSwrcpVar = (Bool) (varNum >= eiv_swrcpMS[0] &&
                             varNum <= eiv_swrcpMS[SWRC_PARAM_NMAX - 1]);

        /* Don't read more than the max simulated number of soil layers */
        numLyrs =
            MIN(SW_Domain->SW_PathInputs.numSoilVarLyrs[varNum],
                SW_Domain->nMaxSoilLayers);

        start[0] = start[1] = start[2] = start[3] = 0;
        count[0] = count[1] = count[2] = count[3] = 0;
        start[latIndex] = helpSpatStart[0];
        count[latIndex] = helpSpatCount[0];
        count[vertIndex] = numLyrs;

        if (lonIndex > -1) {
            start[lonIndex] = helpSpatStart[1];
            count[lonIndex] = helpSpatCount[1];
        }

        fileName = SW_Domain->SW_PathInputs.ncInFiles[eSW_InSoil][varNum];

        SW_NC_open_mode(fileName, NC_NOWRITE, &ncFileID, mainLogInfo);
        checkReturn(mainLogInfo->stopRun);

        scaleFactor = scaleAddFactors[varNum][0];
        addOffset = scaleAddFactors[varNum][1];

        if (numSites == 0) {
            // Reset "count" to avoid passing a non-zero count list
            // to `SW_NC_get_vals()` which would result in an error from
            // the following function call
            count[0] = 0;

            SW_NC_get_vals(
                ncFileID,
                &varID,
                varName,
                start,
                count,
                SW_NC_CONV_TO_DOUBLE,
                nullPtr,
                mainLogInfo
            );
            nc_close(ncFileID);
            ncFileID = -1;

            checkJumpToLabel(mainLogInfo->stopRun, freeMem);
        }
        for (site = 0; site < numSites; site++) {
            inIdx = actSiteIdx[site];
            soils = (hasConstSoilDepths) ? &SW_Runs[site].RunIn.SoilRunIn :
                                           &newSoilBuff[site];

            /* must match possVarNames[eSW_InSoil] (without spatial index)
             */
            double *values1D[] = {
                soils->depths,
                soils->width,
                soils->soilDensityInput,
                soils->fractionVolBulk_gravel,
                soils->fractionWeightMatric_sand,
                soils->fractionWeightMatric_clay,
                &tempSilt[maxSoilLayers * site],
                soils->fractionWeight_om,
                soils->impermeability,
                soils->avgLyrTempInit,
                soils->evap_coeff
            };

            double(*trans_coeff)[MAX_LAYERS] = soils->transp_coeff;
            double(*swrcpMS)[SWRC_PARAM_NMAX] = soils->swrcpMineralSoil;

            readPtr = tempVals;
            if (varNum >= eiv_transpCoeff[0] &&
                varNum <= eiv_transpCoeff[NVEGTYPES - 1]) {
                /* Set trans_coeff */
                vegIndex = varNum - eiv_transpCoeff[0];
                storePtr = (double *) trans_coeff[vegIndex];

            } else if (isSwrcpVar) {
                /* Set swrcp */
                storePtr = NULL; // Deal with separtely in iter loop
            } else {
                storePtr = values1D[varNum - 1];
            }

            if (hasPFT) {
                count[pftWriteIndex] = 1;
                start[pftWriteIndex] = vegIndex;
            }

            if (site == 0) {
                SW_NC_get_vals(
                    ncFileID,
                    &varID,
                    varName,
                    start,
                    count,
                    SW_NC_CONV_TO_DOUBLE,
                    readPtr,
                    mainLogInfo
                );
                nc_close(ncFileID);
                ncFileID = -1;
                checkJumpToLabel(mainLogInfo->stopRun, freeMem);
            }

            stride = calc_read_offset(vertIndex, 4, count);

            if (!useIndexFile && lonIndex > -1 && lonIndex < latIndex) {
                /*
                    Transpose the site index if the spatial order is
                    not [lat, lon] but is instead [lon, lat]
                    */
                inIdx =
                    transpose_site_idx(inIdx, count[latIndex], count[lonIndex]);
            }

            if (lonIndex > -1) {
                if (vertIndex > lonIndex && vertIndex > latIndex) {
                    writeIndex = inIdx * count[vertIndex];
                } else if (vertIndex < lonIndex && vertIndex < latIndex) {
                    writeIndex = inIdx;
                } else {
                    if (latIndex > lonIndex) {
                        writeIndex = (inIdx / count[latIndex]) *
                                         count[latIndex] * count[vertIndex] +
                                     (inIdx % count[latIndex]);
                    } else {
                        writeIndex = (inIdx / count[lonIndex]) *
                                         count[lonIndex] * count[vertIndex] +
                                     (inIdx % count[lonIndex]);
                    }
                }
            } else {
                writeIndex =
                    (latIndex > vertIndex) ? inIdx : inIdx * count[vertIndex];
            }

            set_read_vals(
                missValFlags[varNum],
                isnull(doubleMissVals) ? NULL : doubleMissVals[varNum],
                &readPtr[writeIndex],
                (int) numLyrs,
                varTypes[varNum],
                scaleFactor,
                addOffset,
                soilConv[varNum],
                stride,
                isSwrcpVar,
                (isSwrcpVar) ? &readPtr[writeIndex] : storePtr
            );

            /* Copy values of one SWRCp `k` from a temporary
                `array[soilLayers]` to the final `array[soilLayers][SWRCp_k]`
                */
            if (isSwrcpVar) {
                for (slIter = 0; slIter < numLyrs; slIter++) {
                    swrcpMS[slIter][varNum - eiv_swrcpMS[0]] =
                        readPtr[writeIndex + (stride * slIter)];
                }
            }
        }
    }

    for (input = 0; input < numSites; input++) {
        soils = (hasConstSoilDepths) ? &SW_Runs[input].RunIn.SoilRunIn :
                                       &newSoilBuff[input];

        /* Derive missing soil properties and check others */
        derive_missing_soils(
            &SW_Runs[input].RunIn.SiteRunIn.n_layers,
            soils,
            readInputs,
            hasConstSoilDepths,
            depthsAllSoilLayers,
            SW_Domain->nMaxSoilLayers,
            &tempSilt[input * maxSoilLayers],
            &siteLogs[input]
        );

        if (!hasConstSoilDepths) {
            memcpy(
                &SW_Runs[input].RunIn.SoilRunIn,
                &newSoilBuff[input],
                sizeof(SW_SOIL_RUN_INPUTS)
            );
        }
    }

freeMem:
    if (ncFileID > -1) {
        nc_close(ncFileID);
    }

    handle_silt_mem(
        deallocate,
        SW_Domain->nMaxSoilLayers,
        SW_Domain->nActiveSuidsProc,
        &tempSilt,
        mainLogInfo
    );
}

/**
@brief Compare the strings provided by the user contained in a PFT
variable against the expected values/order the program expects

@param[in] ncFileID File identifier of the nc file being read
@param[in] pftName Name of the PFT variable to test the values of
@param[out] LogInfo Holds information dealing with logfile output
*/
static void compare_pft_strings(
    int ncFileID, char *pftName, LOG_INFO *LogInfo
) {
    int varID;
    int pftStr;
    char *names[NVEGTYPES] = {NULL, NULL, NULL, NULL, NULL, NULL};

    char filePath[MAX_FILENAMESIZE] = "\0";
    char *fileName = (char *) "\0";
    char varName[MAX_LOG_SIZE] = "\0";

    SW_NC_get_var_identifier(ncFileID, pftName, &varID, LogInfo);
    if (LogInfo->stopRun) {
        return;
    }

    if (nc_get_var_string(ncFileID, varID, names) != NC_NOERR) {
        SW_NC_get_nc_filename_for_msg(ncFileID, &fileName, filePath, LogInfo);
        if (LogInfo->stopRun) {
            return;
        }

        SW_NC_get_nc_varname_for_msg(ncFileID, varID, varName, LogInfo);
        if (LogInfo->stopRun) {
            return;
        }

        LogError(
            LogInfo,
            LOGERROR,
            "Could not get the string values of '%s' (Variable: %s | File: "
            "%s).",
            pftName,
            varName,
            fileName
        );
        goto freeMem;
    }

    for (pftStr = 0; pftStr < NVEGTYPES; pftStr++) {
        if (Str_CompareI(names[pftStr], (char *) key2veg[pftStr]) != 0) {
            LogError(
                LogInfo,
                LOGERROR,
                "The values of the PFT-variable '%s' have an unexpected order: "
                "position %d has '%s' but expected '%s'.",
                pftName,
                pftStr,
                names[pftStr],
                key2veg[pftStr]
            );
            goto freeMem;
        }
    }

freeMem:
    for (pftStr = 0; pftStr < NVEGTYPES; pftStr++) {
        if (!isnull(names[pftStr])) {
            free(names[pftStr]);
            names[pftStr] = NULL;
        }
    }
}

/**
@brief Calculate information that is constant across the entire domain
when reading in values from a cache file, this includes the following
information

    - SW_MODEL_SIM
        * firstdoy
        * lastdoy
        * doy
        * year
        * yearIdxSpinSim
        * yearIdx
        * days_in_month
        * cum_monthdays

    - SW_VEGPROD_SIM
        * shortIndex
        * longIndex

@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
temporal/spatial information for a set of simulation runs
@param[in] nYearsDynShort Number of years over which short-term vegetation
predictors are summarized (as anomaly to long-term predictors)
@param[in] nYearsDynLong Number of years over which long-term vegetation
predictors are summarized
@param[in,out] SW_Runs A list of n active sites of comprehensive structs
of type SW_RUN containing all information in the simulation that will
be updated with the calculated information listed above
*/
static void calc_const_cache_info(
    SW_DOMAIN *SW_Domain,
    TimeInt nYearsDynShort,
    TimeInt nYearsDynLong,
    SW_RUN *SW_Runs
) {
    const TimeInt startSimYr = SW_Domain->startyr;

    SW_DOMAIN_CONST *SW_ConstInfo = &SW_Domain->SW_ConstInfo;
    SW_RUN *targetRun;

    TimeInt startDoy = SW_ConstInfo->ModelSim.doy;
    TimeInt restartYear = SW_ConstInfo->ModelSim.year;
    TimeInt startFirstDoy;
    TimeInt startLastDoy;
    TimeInt currSeason;
    TimeInt currMonth;

    TimeInt calc_days_in_month[MAX_MONTHS] = {0};
    TimeInt calc_cum_monthdays[MAX_MONTHS] = {0};

    TimeInt startYearIdx;
    int startSpinupYearIdx;

    TimeInt startLongIndex;
    TimeInt startShortIndex;

    size_t site;

    Bool firstDoy;
    Bool adjLongIndex;
    Bool adjShortIndex;

    Time_get_sim_doys(
        restartYear,
        startSimYr,
        SW_Domain->endyr,
        SW_Domain->firstSimDoy,
        SW_Domain->endend,
        &startFirstDoy,
        &startLastDoy
    );
    firstDoy = (Bool) (SW_ConstInfo->ModelSim.doy == startFirstDoy);

    Time_init_model(calc_days_in_month);
    Time_new_year(restartYear, calc_days_in_month, calc_cum_monthdays);

    startYearIdx = restartYear - startSimYr;
    startSpinupYearIdx =
        (int) (startYearIdx + SW_Domain->SW_SpinUp.duration) - 1;

    startLongIndex = (startSpinupYearIdx + 1 > (int) nYearsDynLong) ?
                         (startSpinupYearIdx + 1) - nYearsDynLong :
                         0;
    startShortIndex = (startSpinupYearIdx + 1 > (int) nYearsDynShort) ?
                          (startSpinupYearIdx + 1) - nYearsDynShort :
                          0;

    adjLongIndex = (Bool) (firstDoy && startLongIndex > 0);
    adjShortIndex = (Bool) (firstDoy && startShortIndex > 0);

    startLongIndex = adjLongIndex ? startLongIndex - 1 : startLongIndex;
    startShortIndex = adjShortIndex ? startShortIndex - 1 : startShortIndex;

    SW_ConstInfo->ModelSim.firstdoy = startFirstDoy;
    SW_ConstInfo->ModelSim.lastdoy = startLastDoy;
    SW_ConstInfo->ModelSim.yearIdx = startYearIdx;
    SW_ConstInfo->ModelSim.yearIdxSpinSim = startSpinupYearIdx;

    Mem_Copy(
        SW_ConstInfo->ModelSim.days_in_month,
        calc_days_in_month,
        sizeof(TimeInt) * MAX_MONTHS
    );
    Mem_Copy(
        SW_ConstInfo->ModelSim.cum_monthdays,
        calc_cum_monthdays,
        sizeof(TimeInt) * MAX_MONTHS
    );

    currMonth = doy2month(startDoy, calc_cum_monthdays);
    currSeason = SW_MDL_season_of_month(currMonth);

    for (site = 0; site < SW_Domain->nActiveSuidsProc; site++) {
        targetRun = &SW_Runs[site];

        targetRun->VegProdSim.longIndex = startLongIndex;
        targetRun->VegProdSim.shortIndex = startShortIndex;
        targetRun->ModelSim->season = currSeason;
    }

    // Output time step and file of the first write: see
    // SW_NCOUT_init_write_positions()
}

/**
@brief Write domain setting information to cache file

@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
    temporal/spatial information for a set of simulation runs
@param[in] cacheFileID Identifier of the open cache file
@param[in] firstVar Index of the first setting in cacheSetVarNames[] to write
    (all settings from there on are written)
@param[out] LogInfo Holds information dealing with logfile output
*/
static void write_settings_to_cache(
    SW_DOMAIN *SW_Domain, int cacheFileID, int firstVar, LOG_INFO *LogInfo
) {
    const char *nullName = NULL;

    int var;
    int varID = -1;

    size_t start = 0;
    size_t count = 1;

    TimeInt setToCache[] = {
        SW_Domain->startyr,
        SW_Domain->endyr,
        SW_Domain->startstart,
        SW_Domain->endend,
        SW_Domain->firstSimDoy,
        SW_Domain->SW_SpinUp.lastYear
    };

    for (var = firstVar; var < nSetCacheVars; var++) {
        SW_NC_get_var_identifier(
            cacheFileID, cacheSetVarNames[var], &varID, LogInfo
        );
        if (LogInfo->stopRun) {
            return;
        }

        SW_NC_write_vals(
            &varID,
            cacheFileID,
            nullName,
            &setToCache[var],
            &start,
            &count,
            LogInfo
        );
        if (LogInfo->stopRun) {
            return;
        }
    }
}

/**
@brief Create a dimension-variable pair for the time information
of markov weather generator coefficient information

@param[in] fileID Identifier of the open netCDF file
@param[in] dimName Name of the time dimension and dimension-variable
@param[in] timeSize Number of time values in the dimension
@param[in] deflateLevel Level of deflation used for the created variable
@param[out] timeDimID Identifier of the time dimension
@param[out] LogInfo Holds information on warnings and errors
*/
static void create_mkv_time_dimvar(
    int fileID,
    char *dimName,
    size_t timeSize,
    int deflateLevel,
    int *timeDimID,
    LOG_INFO *LogInfo
) {
    size_t fileTimeSize;
    int varID = -1;

    double *timeVals = NULL;
    size_t start = 0;
    size_t count;

    if (SW_NC_dimExists(dimName, fileID)) {
        SW_NC_get_dim_identifier(fileID, dimName, timeDimID, LogInfo);
        if (LogInfo->stopRun) {
            return;
        }

        SW_NC_get_dimlen_from_dimid(fileID, *timeDimID, &fileTimeSize, LogInfo);
        if (LogInfo->stopRun) {
            return;
        }

        // Time size can be different for prob and covar
        // If they are not in the same file, this should not be a problem
        // However, if they are, they will need to be reported as different
        // names
        if (timeSize != fileTimeSize) {
            LogError(
                LogInfo,
                LOGERROR,
                "Time size mismatch for time dimension %s (expected "
                "%zu but got %zu).",
                dimName,
                timeSize,
                fileTimeSize
            );

            return;
        }
    } else {
        SW_NC_create_netCDF_dim(dimName, timeSize, &fileID, timeDimID, LogInfo);
        if (LogInfo->stopRun) {
            return;
        }
    }

    if (!SW_NC_varExists(fileID, dimName)) {
        SW_NC_create_netCDF_var(
            &varID,
            dimName,
            timeDimID,
            &fileID,
            NC_DOUBLE,
            1,
            NULL,
            deflateLevel,
            LogInfo
        );
        if (LogInfo->stopRun) {
            return;
        }

        timeVals = (double *) Mem_Calloc(
            timeSize,
            sizeof(double),
            "SW_NCIN_create_mkv_wgen_coeff_files",
            LogInfo
        );
        if (LogInfo->stopRun) {
            return;
        }

        for (size_t timeVal = 0; timeVal < timeSize; timeVal++) {
            timeVals[timeVal] = (double) (timeVal + 1);
        }

        count = timeSize;
        SW_NC_write_vals(
            &varID, fileID, dimName, timeVals, &start, &count, LogInfo
        );
    }

    if (!isnull(timeVals)) {
        free((void *) timeVals);
    }
}

/* =================================================== */
/*             Global Function Definitions             */
/* --------------------------------------------------- */

/*
@brief Allocate temporary storage for reading inputs so all netCDF input
functions only need to use one buffer for all

    - Note: The number of elements that are allocated for are the
            maximum of any input key, which is currently weather,
            so the maximum storage will be <num sites> * MAX_DAYS;
            if this fact changes, this function will also need to be
            changed

@param[in] allocSoil Flag specifying if an array of SW_SOIL_RUN_INPUTS
instances should be allocated
@param[out] tempVals A list that holds the maximum amount of elements
of all input keys
@param[out] tempSoils A list that holds temporary storage for soils of
type SW_SOIL_RUN_INPUTS of size [num sites] (1 if not SWMPI)
@param[out] LogInfo Holds information dealing with logfile output
*/
void SW_NCIN_alloc_temp_instorage(
    Bool allocSoil,
    double **tempVals,
    SW_SOIL_RUN_INPUTS **tempSoils,
    LOG_INFO *LogInfo
) {
    size_t index;
    const size_t weathSize = MAX_DAYS;
    size_t maxTempVals = weathSize;

    *tempVals = (double *) Mem_Malloc(
        sizeof(double) * maxTempVals, "SW_NCIN_alloc_temp_instorage", LogInfo
    );
    if (LogInfo->stopRun) {
        return;
    }

    if (allocSoil) {
        *tempSoils = (SW_SOIL_RUN_INPUTS *) Mem_Malloc(
            sizeof(SW_SOIL_RUN_INPUTS) * maxTempVals,
            "SW_NCIN_alloc_temp_instorage",
            LogInfo
        );
        if (LogInfo->stopRun) {
            return;
        }
    }

    for (index = 0; index < maxTempVals; index++) {
        (*tempVals)[index] = 0.0;

        if (allocSoil) {
            memset(&(*tempSoils)[index], 0, sizeof(SW_SOIL_RUN_INPUTS));
        }
    }
}

/**
@brief Deallocate all temporary memory that was allocated before
simulations started

@param[out] tempVals A list that holds the maximum amount of elements
of all input keys
@param[out] tempSoils A list that holds temporary storage for soils of
type SW_SOIL_RUN_INPUTS of size [num sites] (1 if not SWMPI)
*/
void SW_NCIN_dealloc_temp_instorage(
    double **tempVals, SW_SOIL_RUN_INPUTS **tempSoils
) {
    if (!isnull(*tempVals)) {
        free((void *) *tempVals);
        *tempVals = NULL;
    }

    if (!isnull(*tempSoils)) {
        free((void *) *tempSoils);
        *tempSoils = NULL;
    }
}

/**
@brief Allocate space for values specifying how to detect if an input
through nc files are missing

@param[in] numVars Number of variables to allocate for within an input key
@param[out] doubleMissVals List to allocate space for to store the
missing values
@param[out] LogInfo Holds information dealing with logfile output
*/
void SW_NCIN_alloc_miss_vals(
    int numVars, double ***doubleMissVals, LOG_INFO *LogInfo
) {
    int varNum;
    int wkgVarNum;
    const size_t numVals = 2;

    if (isnull(*doubleMissVals)) {
        /*
            Allocate 2 values to store the maximum number of expected
            missing value specifying values
        */
        for (varNum = 0; varNum < numVars + 1; varNum++) {
            if (varNum > 0) {
                (*doubleMissVals)[varNum - 1] = (double *) Mem_Malloc(
                    sizeof(double) * numVals, "SW_NCIN_alloc_miss_vals", LogInfo
                );
            } else {
                *doubleMissVals = (double **) Mem_Malloc(
                    sizeof(double *) * numVars,
                    "SW_NCIN_alloc_miss_vals",
                    LogInfo
                );
            }
            if (LogInfo->stopRun) {
                return;
            }

            if (varNum > 0) {
                (*doubleMissVals)[varNum - 1][0] = 0.0;
                (*doubleMissVals)[varNum - 1][1] = 0.0;
            } else {
                for (wkgVarNum = 0; wkgVarNum < numVars; wkgVarNum++) {
                    (*doubleMissVals)[wkgVarNum] = NULL;
                }
            }
        }
    }
}

/**
@brief Allocate space for information pertaining to input variables
that will be used throughout simulations rather than gaining the same
information many times during said simulation runs

@param[in] numVars Number of variables to allocate for
@param[in] currKey Current input key being allocated for
@param[in] allocDimVars A flag specifying if the function should
    allocate dimension variable indices
@param[out] inVarIDs Identifiers of variables of a specific input
key within provide nc files
@param[out] inVarType Types of variables of a specific input
key within provide nc files
@param[out] scaleAndAddFactVals A list that contains values of the attributes
"scale_factor" and "add_offset" if both are present
@param[out] missValFlags A list of flags specifying the user-provided
information to specify a missing value in input files
@param[out] dimOrderInVar A list of indices specifying the order
    of dimensions for each variable
@param[out] numSoilVarLyrs A list holding the number of soil layers for
all soil input key variables
@param[out] LogInfo Holds information dealing with logfile output
*/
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
) {
    int varNum;
    size_t val;
    const size_t numFactVals = 2;

    *inVarIDs = (int *) Mem_Malloc(
        sizeof(int) * numVars, "SW_NCIN_alloc_sim_var_information", LogInfo
    );
    if (LogInfo->stopRun) {
        return;
    }
    *inVarType = (nc_type *) Mem_Malloc(
        sizeof(nc_type) * numVars, "SW_NCIN_alloc_sim_var_information", LogInfo
    );
    if (LogInfo->stopRun) {
        return;
    }

    *scaleAndAddFactVals = (double **) Mem_Malloc(
        sizeof(double *) * numVars, "SW_NCIN_alloc_sim_var_information", LogInfo
    );
    if (LogInfo->stopRun) {
        return;
    }

    for (varNum = 0; varNum < numVars; varNum++) {
        (*scaleAndAddFactVals)[varNum] = NULL;
    }

    *missValFlags = (Bool **) Mem_Malloc(
        sizeof(Bool *) * numVars, "SW_NCIN_alloc_sim_var_information", LogInfo
    );
    if (LogInfo->stopRun) {
        return;
    }
    for (varNum = 0; varNum < numVars; varNum++) {
        (*missValFlags)[varNum] = NULL;
    }

    if (allocDimVars) {
        SW_NCIN_allocDimVar(numVars, dimOrderInVar, LogInfo);
    }

    for (varNum = 0; varNum < numVars; varNum++) {
        (*scaleAndAddFactVals)[varNum] = (double *) Mem_Malloc(
            sizeof(double) * numFactVals,
            "SW_NCIN_alloc_sim_var_information",
            LogInfo
        );
        if (LogInfo->stopRun) {
            return;
        }

        (*missValFlags)[varNum] = (Bool *) Mem_Malloc(
            sizeof(Bool) * SIM_INFO_NFLAGS,
            "SW_NCIN_alloc_sim_var_information",
            LogInfo
        );
        if (LogInfo->stopRun) {
            return;
        }

        for (val = 0; val < SIM_INFO_NFLAGS; val++) {
            if (val < numFactVals) {
                (*scaleAndAddFactVals)[varNum][val] = SW_MISSING;
            }

            (*missValFlags)[varNum][val] = swFALSE;
        }

        (*inVarIDs)[varNum] = -1;
        (*inVarType)[varNum] = 0;
    }

    if (currKey == eSW_InSoil) {
        *numSoilVarLyrs = (size_t *) Mem_Malloc(
            sizeof(size_t) * numVars,
            "SW_NCIN_alloc_sim_var_information",
            LogInfo
        );
        if (LogInfo->stopRun) {
            return;
        }

        for (varNum = 0; varNum < numVars; varNum++) {
            (*numSoilVarLyrs)[varNum] = 0;
        }
    }
}

/**
@brief Allocate the dimension variable information for a key

@param[in] numVars Number of variables within key to allocate
@param[out] dimOrderInVar A list of indices specifying the order
    of dimensions for each variable
@param[out] LogInfo Holds information dealing with logfile output
*/
void SW_NCIN_allocDimVar(int numVars, int ***dimOrderInVar, LOG_INFO *LogInfo) {
    int varNum;
    int val;

    *dimOrderInVar = (int **) Mem_Malloc(
        sizeof(int *) * numVars, "SW_NCIN_allocDimVar", LogInfo
    );
    if (LogInfo->stopRun) {
        return;
    }

    for (varNum = 0; varNum < numVars; varNum++) {
        (*dimOrderInVar)[varNum] = NULL;
    }

    for (varNum = 0; varNum < numVars; varNum++) {
        (*dimOrderInVar)[varNum] = (int *) Mem_Malloc(
            sizeof(int) * MAX_NDIMS, "SW_NCIN_allocDimVar", LogInfo
        );
        if (LogInfo->stopRun) {
            return;
        }
    }

    for (varNum = 0; varNum < numVars; varNum++) {
        for (val = 0; val < MAX_NDIMS; val++) {
            (*dimOrderInVar)[varNum][val] = -1;
        }
    }
}

/**
@brief Mark a site/gridcell as completed (success/fail) in the progress file

@param[in] progFileID Identifier of the progress netCDF file
@param[in] progVarID Identifier of the progress variable within the progress
    netCDF
@param[in] start A list of calculated start values for when dealing
    with the netCDF library; simply ncSUID if SWMPI is not enabled
@param[in] count A list of count parts used for accessing/writing to
    netCDF files; simply {1, 0} or {1, 1} if SWMPI is not enabled
@param[in] mark A single (no SWMPI) or a list of success flags (SWMPI)
@param[in,out] LogInfo Holds information dealing with logfile output
*/
void SW_NCIN_set_progress(
    int progFileID,
    int progVarID,
    size_t start[],
    size_t count[],
    const signed char *mark,
    LOG_INFO *LogInfo
) {
    SW_NC_write_vals(
        &progVarID, progFileID, NULL, (void *) mark, start, count, LogInfo
    );
    nc_sync(progFileID);
}

/**
@brief Get the start day of the simulation based on the progress file

@param[in] cacheFileName Name of the program's generated cache file
@param[out] startDay Start day value read from progress file
@param[out] LogInfo Holds information dealing with logfile output
*/
void SW_NCIN_get_start_sim_day(
    char *cacheFileName, IntU *startDay, LOG_INFO *LogInfo
) {
    const char *nullName = NULL;
    const size_t *start = NULL;
    const size_t *count = NULL;

    int cacheFileID;
    int cacheVarID;

    SW_NC_open_mode(cacheFileName, NC_NOWRITE, &cacheFileID, LogInfo);
    checkReturn(LogInfo->stopRun);

    SW_NC_get_var_identifier(cacheFileID, CACHE_DAY, &cacheVarID, LogInfo);
    checkJumpToLabel(LogInfo->stopRun, closeFile);

    SW_NC_get_vals(
        cacheFileID,
        &cacheVarID,
        nullName,
        start,
        count,
        SW_NC_NO_CONV_TO_DOUBLE,
        (void *) startDay,
        LogInfo
    );

    if (!LogInfo->stopRun) {
        // Make this base1 for the program to understand, since "start_day"
        // (CACHE_DAY) is "days since ..." aka base0
        (*startDay)++;
    }

closeFile:
    nc_close(cacheFileID);
}

/**
@brief Get the settings a previous run used from the cache file

@param[in] cacheFileName Name of the program's generated cache file
@param[out] prevStartYr The recorded start year of the previous program run
@param[out] prevEndYr The recorded end year of the previous program run
@param[out] prevStartDoy The recorded start doy used in the previous program run
@param[out] prevEndDoy The recorded end doy used in the previous program run
@param[out] prevFirstSimDoy The recorded first simulated day of the first
    year used in the previous program run
@param[out] prevSpinupLastYr The recorded last sampled spin-up year of the
    previous program run (0 if none)
@param[out] LogInfo Holds information dealing with logfile output
*/
void SW_NCIN_get_prev_settings(
    char *cacheFileName,
    TimeInt *prevStartYr,
    TimeInt *prevEndYr,
    TimeInt *prevStartDoy,
    TimeInt *prevEndDoy,
    TimeInt *prevFirstSimDoy,
    TimeInt *prevSpinupLastYr,
    LOG_INFO *LogInfo
) {
    const char *nullName = NULL;
    const size_t *start = NULL;
    const size_t *count = NULL;

    int cacheFileID;
    int cacheVarID;
    int var;

    TimeInt *valsToStore[] = {
        prevStartYr,
        prevEndYr,
        prevStartDoy,
        prevEndDoy,
        prevFirstSimDoy,
        prevSpinupLastYr
    };

    SW_NC_open_mode(cacheFileName, NC_NOWRITE, &cacheFileID, LogInfo);
    checkReturn(LogInfo->stopRun);

    for (var = 0; var < nSetCacheVars; var++) {
        SW_NC_get_var_identifier(
            cacheFileID, cacheSetVarNames[var], &cacheVarID, LogInfo
        );
        checkJumpToLabel(LogInfo->stopRun, closeFile);

        SW_NC_get_vals(
            cacheFileID,
            &cacheVarID,
            nullName,
            start,
            count,
            SW_NC_NO_CONV_TO_DOUBLE,
            (void *) valsToStore[var],
            LogInfo
        );
        checkJumpToLabel(LogInfo->stopRun, closeFile);
    }

closeFile:
    nc_close(cacheFileID);
}

/**
@brief Create the progress variable if it does not exist yet

If the progress file does not exist, it is created from the domain file as
template. If the progress file exists without the progress variable (e.g.,
the progress file is the domain file), the variable is added to a copy of the
file. Either way, the file is written under a temporary name and receives its
final name only when the variable and its values are complete (see
`SW_NC_tmp_name()`): a kill, a crash, or a full disk does not leave a
progress file without the variable or its values, and an existing file
remains unchanged.

An existing progress file with the progress variable is checked against the
domain, unless it is the domain file (which the caller checks).

@param[in,out] SW_Domain Struct of type SW_DOMAIN holding constant
    temporal/spatial information for a set of simulation runs
@param[in,out] LogInfo Holds information dealing with logfile output
*/
void SW_NCIN_create_progress(SW_DOMAIN *SW_Domain, LOG_INFO *LogInfo) {

    SW_NETCDF_IN *SW_netCDFIn = &SW_Domain->netCDFInput;
    SW_PATH_INPUTS *SW_PathInputs = &SW_Domain->SW_PathInputs;

    char progDir[MAX_FILENAMESIZE] = "\0";
    const char *freq = "fx";
    const char *progStatusName =
        SW_netCDFIn->inVarInfo[eSW_InDomain][vNCprogStatus][INNCVARNAME];

    char **inDomFileNames = SW_Domain->SW_PathInputs.ncInFiles[eSW_InDomain];

    int *progStatusFileID = &SW_PathInputs->ncDomFileIDs[vNCprogStatus];
    const char *domFileName = inDomFileNames[vNCdom];
    const char *progStatusFileName = inDomFileNames[vNCprogStatus];
    int *progStatusVarID = &SW_netCDFIn->ncDomVarIDs[vNCprogStatus];
    int checkFileID = -1;
    int checkVarID = -1;
    char *tmpProgFileName = NULL;

    Bool progStatusFileIsDom =
        (Bool) (strcmp(progStatusFileName, domFileName) == 0);
    Bool progFileExists = FileExists(progStatusFileName);
    Bool progVarExists = swFALSE;

    /* If SWMPI is not enabled, then this is not used in
       `SW_NC_create_template()` */
    const Bool openInPar = swFALSE;

    if (progFileExists) {
        SW_NC_open(progStatusFileName, NC_NOWRITE, &checkFileID, LogInfo);
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }

        progVarExists =
            (Bool) (nc_inq_varid(checkFileID, progStatusName, &checkVarID) ==
                    NC_NOERR);

        if (progVarExists && !progStatusFileIsDom) {
            SW_NC_check(
                SW_Domain,
                &checkFileID,
                progStatusFileName,
                openInPar,
                NC_NOWRITE,
                LogInfo
            );
        }

        nc_close(checkFileID);

        if (progVarExists || LogInfo->stopRun) {
            return; // Nothing to create (or exit prematurely due to error)
        }
    }

#if defined(SOILWAT)
    if (LogInfo->printProgressMsg) {
        SW_MSG_ROOT("is creating progress tracker(s) ...", ROOT_PROC);
    }
#endif

    tmpProgFileName = SW_NC_tmp_name(progStatusFileName, LogInfo);
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }

    // A temporary file left by an earlier killed run is overwritten
    if (progFileExists) {
        // Add the progress variable to a copy of the existing file
        (void) CopyFile(progStatusFileName, tmpProgFileName, LogInfo);
        if (LogInfo->stopRun) {
            goto closeFile;
        }

        SW_NC_open(tmpProgFileName, NC_WRITE, progStatusFileID, LogInfo);
        if (LogInfo->stopRun) {
            goto closeFile;
        }

        nc_redef(*progStatusFileID);
    } else {
        DirName(progStatusFileName, progDir, LogInfo);
        if (LogInfo->stopRun) {
            goto closeFile;
        }

        if (!DirExists(progDir)) {
            MkDir(progDir, LogInfo);
            if (LogInfo->stopRun) {
                goto closeFile;
            }
        }

        // No need for various information when creating the progress netCDF
        // like start year, start time, base calendar year, layer depths
        // and period
        SW_NC_create_template(
            SW_Domain->isSimDomDiscrete,
            domFileName,
            tmpProgFileName,
            progStatusFileID,
            swFALSE,
            freq,
            openInPar,
            LogInfo
        );
        if (LogInfo->stopRun) {
            goto closeFile;
        }
    }

    create_prog_var(
        SW_Domain,
        progStatusFileID,
        progStatusVarID,
        progStatusName,
        swFALSE, // progVarExists
        LogInfo
    );
    if (LogInfo->stopRun) {
        goto closeFile;
    }

    nc_enddef(*progStatusFileID);

    fill_prog_status_netCDF_vals(SW_Domain, LogInfo);

closeFile:
    SW_NC_close_new_file(progStatusFileID, progStatusFileName, LogInfo);
    SW_NC_commit_tmp(tmpProgFileName, progStatusFileName, LogInfo);
    free(tmpProgFileName);
}

/**
@brief Identify soil profile information across simulation domain from netCDF

If \p hasConsistentSoilLayerDepths, then
    - \p nMaxSoilLayers is set equal to \p default_n_layers
    - \p depthsAllSoilLayers is set equal to \p default_depths
    - a warning is produced if any soil nc-input has fewer layers than
      \p nMaxSoilLayers

If not \p hasConsistentSoilLayerDepths, then
    - \p nMaxSoilLayers is set to the size of the vertical dimension of
      soil layer inputs or soil layer width/thickness (if provided)
    - an error is produced if any soil nc-input has fewer layers than
      \p nMaxSoilLayers

An error is produced if \p *nMaxSoilLayers > MAX_LAYERS.

@param[in] SW_netCDFIn Constant netCDF input file information
@param[out] hasConsistentSoilLayerDepths Flag indicating if all simulation
    run within domain have identical soil layer depths
    (though potentially variable number of soil layers)
@param[out] nMaxSoilLayers Largest number of soil layers across
    simulation domain
@param[out] depthsAllSoilLayers Lower soil layer depths [cm] if
    consistent across simulation domain
@param[in] numSoilVarLyrs An array with the number of soil layers for
    all soil input key variables
@param[in] default_n_layers Default number of soil layers
@param[in] default_depths Default values of soil layer depths [cm]
@param[out] LogInfo Holds information on warnings and errors
*/
void SW_NCIN_soilProfile(
    SW_NETCDF_IN *SW_netCDFIn,
    Bool hasConsistentSoilLayerDepths,
    LyrIndex *nMaxSoilLayers,
    double depthsAllSoilLayers[],
    const size_t numSoilVarLyrs[],
    LyrIndex default_n_layers,
    const double default_depths[],
    LOG_INFO *LogInfo
) {
    int varNum;
    Bool *readInVarsSoils = SW_netCDFIn->readInVars[eSW_InSoil];

    if (hasConsistentSoilLayerDepths) {
        /* Set maximum number of soil layers */
        *nMaxSoilLayers = default_n_layers;

        /* Set soil layer depths from default */
        memcpy(
            depthsAllSoilLayers,
            default_depths,
            sizeof(default_depths[0]) * default_n_layers
        );

        /* Note: read_soil_inputs() will check that input
           layerDepth and layerWidth are consistent with depthsAllSoilLayers
           for each site/gridcell
        */

    } else {
        /* Determine maximum number of soil layers */
        if (readInVarsSoils[eiv_soilLayerDepth + 1]) {
            *nMaxSoilLayers = numSoilVarLyrs[eiv_soilLayerDepth];

        } else if (readInVarsSoils[eiv_soilLayerWidth + 1]) {
            *nMaxSoilLayers = numSoilVarLyrs[eiv_soilLayerWidth];

        } else {
            LogError(
                LogInfo,
                LOGERROR,
                "User indicated that soil layer depth and width/thickness "
                "varies among sites/grid cells but neither depth "
                "nor width/thickness of soil layers is provided as input."
            );
            return; // Exit function prematurely due to error
        }
    }

    if (*nMaxSoilLayers > MAX_LAYERS) {
        LogError(
            LogInfo,
            LOGERROR,
            "Domain-wide maximum number of soil layers (%d) "
            "is larger than allowed (MAX_LAYERS = %d).",
            *nMaxSoilLayers,
            MAX_LAYERS
        );
        return; // Exit function prematurely due to error
    }

    /* Check that all soil nc-inputs have nVertical >= *nMaxSoilLayers */
    for (varNum = 1; varNum < numVarsInKey[eSW_InSoil]; varNum++) {
        if (readInVarsSoils[varNum + 1] &&
            *nMaxSoilLayers < numSoilVarLyrs[varNum]) {
            LogError(
                LogInfo,
                hasConsistentSoilLayerDepths ? LOGWARN : LOGERROR,
                "Expected %d soil layers but nc-input '%s' has only %zu "
                "layers.",
                *nMaxSoilLayers,
                possVarNames[eSW_InSoil][varNum],
                numSoilVarLyrs[varNum]
            );
            return; // Exit function prematurely due to error
        }
    }
}

/**
@brief Check if the domain file spatial dimension sizes are consistent
with that in domain.in

@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
    temporal/spatial information for a set of simulation runs
@param[out] LogInfo Holds information on warnings and errors
*/
void SW_NCIN_check_domain_dims(SW_DOMAIN *SW_Domain, LOG_INFO *LogInfo) {
    const Bool isDiscrete = SW_Domain->isSimDomDiscrete;
    const Bool primCRSIsGeo =
        SW_Domain->OutDom.netCDFOutput.primary_crs_is_geographic;
    const IntU nDims = isDiscrete ? 1 : 2;
    int domFileID = SW_Domain->SW_PathInputs.ncDomFileIDs[vNCdom];

    char *readinGeoYName = SW_Domain->OutDom.netCDFOutput.geo_YAxisName;
    char *readinGeoXName = SW_Domain->OutDom.netCDFOutput.geo_XAxisName;
    char *readinProjYName = SW_Domain->OutDom.netCDFOutput.proj_YAxisName;
    char *readinProjXName = SW_Domain->OutDom.netCDFOutput.proj_XAxisName;

    const char *YDimName = (primCRSIsGeo) ? readinGeoYName : readinProjYName;
    const char *XDimName = (primCRSIsGeo) ? readinGeoXName : readinProjXName;

    const char *dimNames[] = {
        isDiscrete ? SW_Domain->OutDom.netCDFOutput.siteName : YDimName,
        isDiscrete ? "" : XDimName
    };

    size_t dimSize[] = {0, 0};
    size_t expDimSize[] = {
        isDiscrete ? SW_Domain->nDimS : SW_Domain->nDimY,
        isDiscrete ? 0 : SW_Domain->nDimX
    };

    IntU dim = 0;

    for (dim = 0; dim < nDims; dim++) {
        SW_NC_get_dimlen_from_dimname(
            domFileID, dimNames[dim], &dimSize[dim], LogInfo
        );
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }

        if (dimSize[dim] != expDimSize[dim]) {
            LogError(
                LogInfo,
                LOGERROR,
                "Domain file dimension '%s' has size %zu but expected %zu "
                "from text domain input file.",
                dimNames[dim],
                dimSize[dim],
                expDimSize[dim]
            );
            return; // Exit function prematurely due to error
        }
    }
}

/**
@brief Create domain netCDF template if it does not already exists

@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
    temporal/spatial information for a set of simulation runs
@param[in] fileName File name of the domain template netCDF file;
    if NULL, then use the default domain template file name.
@param[out] LogInfo Holds information on warnings and errors

The file is created under a temporary name and receives its final name only
when it is complete (see `SW_NC_tmp_name()`); it is closed on return.
*/
void SW_NCIN_create_domain_template(
    SW_DOMAIN *SW_Domain, char *fileName, LOG_INFO *LogInfo
) {
    char domDir[MAX_FILENAMESIZE] = "\0";

    /* Get latitude/longitude names that were read-in from input file */
    char *readinGeoYName = SW_Domain->OutDom.netCDFOutput.geo_YAxisName;
    char *readinGeoXName = SW_Domain->OutDom.netCDFOutput.geo_XAxisName;

    int *domFileID = &SW_Domain->SW_PathInputs.ncDomFileIDs[vNCdom];
    char *domVarName =
        SW_Domain->netCDFInput.inVarInfo[eSW_InDomain][vNCdom][INNCVARNAME];
    int sDimID = 0;
    int YDimID = 0;
    int XDimID = 0;
    int domDims[2]; // Either [YDimID, XDimID] or [sDimID, 0]
    int nDomainDims;
    int *domVarID = &SW_Domain->netCDFInput.ncDomVarIDs[vNCdom];
    int YVarID = 0;
    int XVarID = 0;
    int sVarID = 0;
    int YBndsID = 0;
    int XBndsID = 0;
    char *tmpName = NULL;

    if (isnull(fileName)) {
        fileName = (char *) DOMAIN_TEMP;
    }

    if (FileExists(fileName)) {
        LogError(
            LogInfo,
            LOGERROR,
            "Could not create new domain template. "
            "This is due to the fact that it already "
            "exists. Please modify it and change the name."
        );
    } else if (!SW_Domain->OutDom.netCDFOutput.primary_crs_is_geographic &&
               is_wgs84(SW_Domain->crs_bbox)) {

        LogError(
            LogInfo,
            LOGERROR,
            "Projected CRS with a geographical bounding box detected."
        );
    }
    if (LogInfo->stopRun) {
        return;
    }

#if defined(SOILWAT)
    if (LogInfo->printProgressMsg) {
        SW_MSG_ROOT("is creating a domain template ...", 0);
    }
#endif

    DirName(fileName, domDir, LogInfo);
    if (LogInfo->stopRun) {
        return;
    }

    if (!DirExists(domDir)) {
        MkDir(domDir, LogInfo);
        if (LogInfo->stopRun) {
            return;
        }
    }

    tmpName = SW_NC_tmp_name(fileName, LogInfo);
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }

    // A temporary file left by an earlier killed run is overwritten
    if (nc_create(tmpName, NC_NETCDF4 | NC_CLOBBER, domFileID) != NC_NOERR) {
        *domFileID = -1;
        LogError(LogInfo, LOGERROR, "Failed to create new domain template.");
        goto closeFile;
    }

    if (SW_Domain->isSimDomDiscrete) {
        nDomainDims = 1;

        // Create s dimension/domain variables
        fill_domain_netCDF_s(
            SW_Domain,
            domFileID,
            &sDimID,
            &sVarID,
            &YVarID,
            &XVarID,
            SW_Domain->OutDom.netCDFOutput.deflateLevel,
            LogInfo
        );

        if (LogInfo->stopRun) {
            goto closeFile;
        }

        domDims[0] = sDimID;
        domDims[1] = 0;
    } else {
        nDomainDims = 2;

        fill_domain_netCDF_gridded(
            SW_Domain,
            domFileID,
            &YDimID,
            &XDimID,
            &YVarID,
            &XVarID,
            &YBndsID,
            &XBndsID,
            SW_Domain->OutDom.netCDFOutput.deflateLevel,
            LogInfo
        );

        if (LogInfo->stopRun) {
            goto closeFile;
        }

        domDims[0] = YDimID;
        domDims[1] = XDimID;
    }

    // Create domain variable
    fill_domain_netCDF_domain(
        domVarName,
        domVarID,
        domDims,
        readinGeoYName,
        readinGeoXName,
        SW_Domain->OutDom.netCDFOutput.proj_YAxisName,
        SW_Domain->OutDom.netCDFOutput.proj_XAxisName,
        *domFileID,
        nDomainDims,
        SW_Domain->OutDom.netCDFOutput.primary_crs_is_geographic,
        SW_Domain->OutDom.netCDFOutput.deflateLevel,
        LogInfo
    );
    if (LogInfo->stopRun) {
        goto closeFile;
    }

    fill_netCDF_with_invariants(
        &SW_Domain->OutDom.netCDFOutput,
        SW_Domain->isSimDomDiscrete,
        domFileID,
        swTRUE,
        LogInfo
    );
    if (LogInfo->stopRun) {
        goto closeFile;
    }

    nc_enddef(*domFileID);

    fill_domain_netCDF_vals(
        SW_Domain,
        *domFileID,
        *domVarID,
        sVarID,
        YVarID,
        XVarID,
        YBndsID,
        XBndsID,
        LogInfo
    );

closeFile:
    SW_NC_close_new_file(domFileID, fileName, LogInfo);
    SW_NC_commit_tmp(tmpName, fileName, LogInfo);
    free(tmpName);
}

/**
@brief Check if a site/grid cell is marked to be run in the progress netCDF

@param[in] progFileID Identifier of the progress netCDF file
@param[in] progVarID Identifier of the progress variable
@param[in] ncSUID Simulation unit identifier for which to read data from netCDFs
@param[in,out] LogInfo Holds information dealing with logfile output
*/
Bool SW_NCIN_check_progress(
    int progFileID, int progVarID, size_t ncSUID[], LOG_INFO *LogInfo
) {

    signed char progVal = 0;

    SW_NC_get_single_val(
        progFileID, &progVarID, "progress", ncSUID, (void *) &progVal, LogInfo
    );

    return (Bool) (!LogInfo->stopRun && progVal == PRGRSS_READY);
}

/**
@brief Read weather input from nc file(s) provided by the user and
store them for the next simulation run

@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
temporal/spatial information for a set of simulation runs
@param[out] SW_WeatherIn Struct of type SW_WEATHER_INPUTS holding all relevant
information pretaining to meteorological input data
have been created for the input key 'inWeather'
@param[in] weathConv A list of UDUNITS2 converters that were created
to convert input data to units the program can understand within the
"inWeather" input key
@param[in] yearIndex Index of the currently simulated year (base0) relative
to the first weather year
@param[in] year Year of weather to read-in
@param[in] readTempPPTOnly Specifies if, when reading the weather,
    we only read max/min temperature and ppt (used for estimating
    weather generator coefficients)
@param[in] tempVals A temporary buffer to store any weather variable in
@param[out] inputs A list of structs of the type SW_RUN_INPUTS that
will be filled with input
@param[in] siteLogs A list of LOG_INFO of size [n active sites] that will
be returned with any site-specific errors/warnings
@param[out] SW_Runs A list of n active sites of comprehensive structs
of type SW_RUN containing all information in the simulation
@param[out] mainLogInfo Holds information on warnings and errors
*/
static void read_weather_input(
    SW_DOMAIN *SW_Domain,
    SW_WEATHER_INPUTS *SW_WeatherIn,
    sw_converter_t **weathConv,
    TimeInt yearIndex,
    TimeInt year,
    Bool readTempPPTOnly,
    double *tempVals,
    LOG_INFO *siteLogs,
    SW_RUN *SW_Runs,
    LOG_INFO *mainLogInfo
) {
    const TimeInt nWeathYears = 1;

    unsigned int **weathStartEndYrs =
        SW_Domain->SW_PathInputs.ncWeatherInStartEndYrs;
    char ***inVarInfo = SW_Domain->netCDFInput.inVarInfo[eSW_InWeather];
    Bool *readInput = SW_Domain->netCDFInput.readInVars[eSW_InWeather];
    unsigned int numWeathFiles = SW_Domain->SW_PathInputs.ncNumWeatherInFiles;
    int varNum = 1;
    int openNum;
    size_t start[3] = {0}; /* Up to three dimensions per variable */
    size_t count[3] = {0}; /* Up to three dimensions per variable */
    int fIndex = 1;
    int varID = -1;
    int ncFileID = -1;
    int *weathFileID;
    char *varName;
    unsigned int weathFileIndex = 0;
    unsigned int prevFileIndex;
    unsigned int *numDaysInYears = SW_Domain->SW_PathInputs.numDaysInYear;
    nc_type *varTypes = SW_Domain->SW_PathInputs.inVarTypes[eSW_InWeather];
    double **scaleAddFactors =
        SW_Domain->SW_PathInputs.scaleAndAddFactVals[eSW_InWeather];
    Bool **missValFlags = SW_Domain->SW_PathInputs.missValFlags[eSW_InWeather];
    double **doubleMissVals =
        SW_Domain->SW_PathInputs.doubleMissVals[eSW_InWeather];
    int **dimOrderInVar = SW_Domain->netCDFInput.dimOrderInVar[eSW_InWeather];
    unsigned int *startWeathIndex =
        SW_Domain->SW_PathInputs.ncWeathYrStartIndex;
    double scaleFactor;
    double addOffset;
    int latIndex;
    int lonIndex;
    int timeIndex;
    size_t site;
    size_t stride = 1;
    size_t tempStart = 0;
    double ***tempWeatherHist = NULL;
    size_t writeIndex = 0;
    size_t inIdx;
    Bool spinup = SW_Domain->SW_SpinUp.spinup;
    Bool useIndexFile = SW_Domain->netCDFInput.useIndexFile[eSW_InWeather];
    size_t *actSiteIdx = (useIndexFile) ? SW_Domain->actSiteIdx[eSW_InWeather] :
                                          SW_Domain->actSiteIdx[eSW_InDomain];
    size_t *helpSpatCount = SW_Domain->domCounts[eSW_InWeather];
    size_t *helpSpatStart = SW_Domain->domStartIndex[eSW_InWeather];

    char *fileName;

    while (!readInput[fIndex + 1]) {
        fIndex++;
    }

    allocate_temp_weather(
        nWeathYears, SW_Domain->nActiveSuidsProc, &tempWeatherHist, mainLogInfo
    );
    checkJumpToLabel(mainLogInfo->stopRun, freeMem);

    for (varNum = fIndex; varNum < numVarsInKey[eSW_InWeather]; varNum++) {
        if (!readInput[varNum + 1] || (readTempPPTOnly && varNum > eiv_ppt)) {
            continue;
        }

        varID = SW_Domain->SW_PathInputs.inVarIDs[eSW_InWeather][varNum];
        latIndex = dimOrderInVar[varNum][0];
        lonIndex = dimOrderInVar[varNum][1];
        timeIndex = dimOrderInVar[varNum][3];

        weathFileIndex =
            (spinup) ? 0 : SW_Domain->SW_PathInputs.weathStartFileIndex;

        if (varNum == fIndex) {
            clear_hist_weather(
                SW_Domain->nActiveSuidsProc,
                NULL,
                tempWeatherHist[nWeathYears - 1]
            );
        }

        prevFileIndex = weathFileIndex;
        while (weathFileIndex < numWeathFiles &&
               weathStartEndYrs[weathFileIndex][1] < year) {

            SW_Domain->SW_PathInputs.weathStartFileIndex++;
            weathFileIndex++;
        }

        /* set_read_vals() recognizes NAN and nc-missingness as missing */
        tempVals[MAX_DAYS - 1] = NAN;

        varName = inVarInfo[varNum][INNCVARNAME];

        count[timeIndex] = numDaysInYears[yearIndex];
        start[timeIndex] = startWeathIndex[yearIndex];

        scaleFactor = scaleAddFactors[varNum][0];
        addOffset = scaleAddFactors[varNum][1];

        start[latIndex] = helpSpatStart[0];
        count[latIndex] = helpSpatCount[0];

        if (lonIndex > -1) {
            start[lonIndex] = helpSpatStart[1];
            count[lonIndex] = helpSpatCount[1];
        }

        weathFileID = &SW_Domain->SW_PathInputs.openInWeathFileID[fIndex];
        if (prevFileIndex != weathFileIndex ||
            (*weathFileID == -1 && varNum == fIndex)) {

            for (openNum = fIndex; openNum < numVarsInKey[eSW_InWeather];
                 openNum++) {
                if (!readInput[openNum + 1]) {
                    continue;
                }

                weathFileID =
                    &SW_Domain->SW_PathInputs.openInWeathFileID[openNum];

                if (*weathFileID > -1) {
                    nc_close(*weathFileID);
                    *weathFileID = -1;
                }

                fileName = SW_Domain->SW_PathInputs
                               .ncWeatherInFiles[openNum][weathFileIndex];

                SW_NC_open_mode(fileName, NC_NOWRITE, weathFileID, mainLogInfo);
                checkReturn(mainLogInfo->stopRun);
            }
        }

        ncFileID = SW_Domain->SW_PathInputs.openInWeathFileID[varNum];

        /* Read in an entire year's worth of weather data */
        SW_NC_get_vals(
            ncFileID,
            &varID,
            varName,
            start,
            count,
            SW_NC_CONV_TO_DOUBLE,
            tempVals,
            mainLogInfo
        );
        if (mainLogInfo->stopRun) {
            goto freeMem;
        }

        stride = calc_read_offset(timeIndex, 3, count);

        for (site = 0; site < SW_Domain->nActiveSuidsProc; site++) {
            inIdx = actSiteIdx[site];

            if (!useIndexFile && lonIndex > -1 && lonIndex < latIndex) {
                /*
                    Transpose the site index if the spatial order is
                    not [lat, lon] but is instead [lon, lat]
                    */
                inIdx =
                    transpose_site_idx(inIdx, count[latIndex], count[lonIndex]);
            }

            writeIndex = site * MAX_DAYS;

            if (lonIndex > -1) {
                if (timeIndex > latIndex && timeIndex > lonIndex) {
                    tempStart = inIdx * count[timeIndex];
                } else if (timeIndex < latIndex && timeIndex < lonIndex) {
                    tempStart = inIdx;
                } else {
                    if (latIndex > lonIndex) {
                        tempStart = (inIdx / count[latIndex]) *
                                        count[latIndex] * count[timeIndex] +
                                    (inIdx % count[latIndex]);
                    } else {
                        tempStart = (inIdx / count[lonIndex]) *
                                        count[lonIndex] * count[timeIndex] +
                                    (inIdx % count[lonIndex]);
                    }
                }
            } else { // Site domain
                tempStart =
                    (timeIndex > latIndex) ? count[timeIndex] * inIdx : inIdx;
            }

            set_read_vals(
                missValFlags[varNum],
                isnull(doubleMissVals) ? NULL : doubleMissVals[varNum],
                &tempVals[tempStart],
                count[timeIndex],
                varTypes[varNum],
                scaleFactor,
                addOffset,
                weathConv[varNum],
                stride,
                swFALSE,
                &tempWeatherHist[nWeathYears - 1][varNum - 1][writeIndex]
            );
        }

        start[timeIndex] += count[timeIndex];
    }

    for (site = 0; site < SW_Domain->nActiveSuidsProc; site++) {
        SW_WTH_setWeatherValues(
            SW_Domain->SW_ConstInfo.ModelSim.year,
            nWeathYears,
            SW_WeatherIn->dailyInputFlags,
            SW_WeatherIn->fixWeatherData,
            SW_WeatherIn->isRelHumidInputOverIce,
            tempWeatherHist,
            readTempPPTOnly,
            SW_Runs[site].RunIn.ModelRunIn.elevation,
            MAX_DAYS * site,
            SW_Runs[site].RunIn.weathRunAllHist,
            &siteLogs[site]
        );
    }

freeMem:
    deallocate_temp_weather(nWeathYears, &tempWeatherHist);
}

/**
@brief Validate the cache file the user is providing to make sure
it is compatible with the expected version

Call this before any value is read from an existing cache file, because the
variables of a cache file depend on its version
(see `SW_DOM_SimSet()`).

@param[in] cacheFileName Name of the cache file the program is reading
@param[out] LogInfo Holds information dealing with logfile output
*/
void SW_NCIN_validate_cache_version(
    const char *cacheFileName, LOG_INFO *LogInfo
) {
    IntU cacheVersion = 0;

    int cacheID;

    SW_NC_open(cacheFileName, NC_NOWRITE, &cacheID, LogInfo);
    if (LogInfo->stopRun) {
        return;
    }

    if (nc_get_att_uint(
            cacheID, NC_GLOBAL, CACHE_VERSION_NAME, &cacheVersion
        ) != NC_NOERR) {
        LogError(
            LogInfo,
            LOGERROR,
            "Cache file '%s' does not contain a version number.",
            cacheFileName
        );
        goto closeFile;
    }

    if (cacheVersion != CACHE_VERSION) {
        LogError(
            LogInfo,
            LOGERROR,
            "Cache file '%s' has version %u but needs version %u.",
            cacheFileName,
            cacheVersion,
            CACHE_VERSION
        );
    }

closeFile:
    nc_close(cacheID);
}

/**
@brief Helper function to allocate weather input file indices

@param[out] ncWeathYrStartIndex Start/end indices for the current
weather input file
@param[in] numStartEndIndices Number of start/end index pairs
@param[in] numDaysInYear A list of values specifying the number
of days within every year of the simulation
@param[in] numYears Number of years within the simulation
@param[out] LogInfo Holds information dealing with logfile output
*/
void SW_NCIN_alloc_weather_indices_years(
    unsigned int **ncWeathYrStartIndex,
    unsigned int numStartEndIndices,
    unsigned int **numDaysInYear,
    unsigned int numYears,
    LOG_INFO *LogInfo
) {
    unsigned int index;

    (*ncWeathYrStartIndex) = (unsigned int *) Mem_Malloc(
        sizeof(unsigned int) * numStartEndIndices,
        "SW_NCIN_alloc_weather_indices_years",
        LogInfo
    );
    if (LogInfo->stopRun) {
        return; /* Exit function prematurely due to error */
    }

    (*numDaysInYear) = (unsigned int *) Mem_Malloc(
        sizeof(unsigned int) * numYears,
        "SW_NCIN_alloc_weather_indices_years",
        LogInfo
    );
    if (LogInfo->stopRun) {
        return; /* Exit function prematurely due to error */
    }

    for (index = 0; index < numYears; index++) {
        (*numDaysInYear)[index] = 0;
    }
}

/**
@brief Read values from netCDF input files for available variables and copy
to SW_Run

@param[in,out] SW_Runs A list of n active sites of comprehensive structs
of type SW_RUN containing all information in the simulation
@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
    temporal/spatial information for a set of simulation runs
@param[in] readConstInfo A flag specifying if the function must only
read in inputs values that are constant across time
@param[in] callForEstWeathCoeff If a call to this function is for the
purpose of estimating weather generator coefficients
@param[in] year Year of weather to read-in
@param[in] yearIdx Year index relative to either the start of the
simulation or to the start of the estimated range start year
@param[in] tempVals A temporary buffer to store any variable in
@param[in] readTempPPTOnly Specifies if, when reading the weather,
    we only read max/min temperature and ppt (used for estimating
    weather generator coefficients)
@param[in] nActiveSites Number of active sites to simulate within a subdomain
@param[in] newSoils A single (no SWMPI) or a list (SWMPI) of instances of
    SW_SOIL_RUN_INPUTS used as temporary storage when reading inputs
@param[out] siteLogs A list of LOG_INFO of size [n active sites] that will
be returned with any site-specific errors/warnings
@param[out] mainLogInfo Holds information on warnings and errors
*/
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
) {
    const TimeInt nYearsWeathToEstStart =
        SW_Domain->SW_PathInputs.nYearsWeathToEstStart;
    const TimeInt nYearsWeathToStart =
        SW_Domain->SW_PathInputs.nYearsWeathToStart;
    const Bool useWeathGenOnly =
        SW_Domain->SW_ConstInfo.WeatherIn.use_weathergenerator_only;
    const Bool estWeathCoeff =
        SW_Domain->SW_ConstInfo.WeatherIn.estWeathGenCoeff;
    Bool **readInputs = SW_Domain->netCDFInput.readInVars;
    sw_converter_t ***convs = SW_Domain->netCDFInput.uconv;
    Bool readSpatial = readInputs[eSW_InSpatial][0];
    Bool readClimate = readInputs[eSW_InClimate][0];
    Bool readTopo = readInputs[eSW_InTopo][0];
    Bool readWeather = readInputs[eSW_InWeather][0];
    Bool readVeg = readInputs[eSW_InVeg][0];
    Bool readSoil = readInputs[eSW_InSoil][0];
    Bool readSite = readInputs[eSW_InSite][0];
    Bool readMarkov = readInputs[eSW_InMarkov][0];
    size_t inIndex = 0;
    Bool fatalError = swTRUE;
    Bool setWeathUsingClimate =
        (Bool) (SW_Domain->SW_ConstInfo.WeatherIn.use_cloudCoverMonthly ||
                SW_Domain->SW_ConstInfo.WeatherIn.use_humidityMonthly ||
                SW_Domain->SW_ConstInfo.WeatherIn.use_windSpeedMonthly);

    if (!readConstInfo && readWeather) {
        /* Daily weather of the current year (in the same order as in txt mode,
           see readAllWeather()): reset to missing because
           `weathRunAllHist[0]` is reused every year, then set monthly climate
           values (if used), then read daily inputs (unless all daily weather
           is generated) */
        for (inIndex = 0; inIndex < nActiveSites; inIndex++) {
            clear_hist_weather(
                1, &SW_Runs[inIndex].RunIn.weathRunAllHist[0], NULL
            );

            if (setWeathUsingClimate) {
                SW_WTH_setWeathUsingClimate(
                    &SW_Runs[inIndex].RunIn.weathRunAllHist[0],
                    SW_Domain->SW_ConstInfo.ModelSim.year,
                    SW_Domain->SW_ConstInfo.WeatherIn.use_cloudCoverMonthly,
                    SW_Domain->SW_ConstInfo.WeatherIn.use_humidityMonthly,
                    SW_Domain->SW_ConstInfo.WeatherIn.use_windSpeedMonthly,
                    SW_Domain->SW_ConstInfo.ModelSim.cum_monthdays,
                    SW_Domain->SW_ConstInfo.ModelSim.days_in_month,
                    SW_Runs[inIndex].RunIn.SkyRunIn.cloudcov,
                    SW_Runs[inIndex].RunIn.SkyRunIn.windspeed,
                    SW_Runs[inIndex].RunIn.SkyRunIn.r_humidity
                );
            }
        }

        if (!useWeathGenOnly || (callForEstWeathCoeff && estWeathCoeff)) {
            yearIdx += callForEstWeathCoeff ? nYearsWeathToEstStart :
                                              nYearsWeathToStart;

            read_weather_input(
                SW_Domain,
                &SW_Domain->SW_ConstInfo.WeatherIn,
                convs[eSW_InWeather],
                yearIdx,
                year,
                readTempPPTOnly,
                tempVals,
                siteLogs,
                SW_Runs,
                mainLogInfo
            );
        }
    }

    if (readConstInfo) {
        /* Inputs that are constant across time */
        if (readSpatial || readTopo || readClimate || readSite || readMarkov) {
            read_stcsm_inputs(
                SW_Domain,
                SW_Domain->domStartIndex,
                SW_Domain->domCounts,
                convs,
                tempVals,
                SW_Runs,
                siteLogs,
                mainLogInfo
            );
            checkJumpToLabel(mainLogInfo->stopRun, handleLogs);
        }

        if (readVeg) {
            read_veg_inputs(
                SW_Domain, convs[eSW_InVeg], tempVals, SW_Runs, mainLogInfo
            );
            checkJumpToLabel(mainLogInfo->stopRun, handleLogs);
        }

        if (readSoil) {
            read_soil_inputs(
                SW_Domain,
                SW_Domain->hasConsistentSoilLayerDepths,
                SW_Domain->depthsAllSoilLayers,
                convs[eSW_InSoil],
                tempVals,
                newSoils,
                SW_Runs,
                siteLogs,
                mainLogInfo
            );
        }
    }
    fatalError = mainLogInfo->stopRun;

handleLogs:
    SW_F_check_site_logs(fatalError, SW_Domain, siteLogs, mainLogInfo);
}

/**
@brief Additional checks on the netCDF input configuration

@param[in] SW_netCDFIn Constant netCDF input file information
@param[in] hasConsistentSoilLayerDepths Flag indicating if all simulation
    run within domain have identical soil layer depths
    (though potentially variable number of soil layers)
@param[in] inputsProvideSWRCp Are SWRC parameters obtained from
    input files (TRUE) or estimated with a PTF (FALSE)
@param[in] inputsProvideEvCo Are evaporation coefficients obtained from
    input files (TRUE) or estimated from soil properties (FALSE)
@param[in] inputsProvideTrCo Are transpiration coefficients obtained from
    input files (TRUE) or estimated from a rooting profile equation (FALSE)
@param[out] LogInfo Holds information on warnings and errors
*/
void SW_NCIN_check_input_config(
    SW_NETCDF_IN *SW_netCDFIn,
    Bool hasConsistentSoilLayerDepths,
    Bool inputsProvideSWRCp,
    Bool inputsProvideEvCo,
    Bool inputsProvideTrCo,
    LOG_INFO *LogInfo
) {
    /* Check inSoils for required inputs */
    checkRequiredSoils(
        SW_netCDFIn->readInVars[eSW_InSoil],
        hasConsistentSoilLayerDepths,
        inputsProvideSWRCp,
        inputsProvideEvCo,
        inputsProvideTrCo,
        LogInfo
    );
}

/**
@brief Check that all available netCDF input files are consistent with domain

@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
    temporal/spatial information for a set of simulation runs
@param[out] LogInfo Holds information on warnings and errors
*/
void SW_NCIN_check_input_files(SW_DOMAIN *SW_Domain, LOG_INFO *LogInfo) {
    int inKey;
    int var;
    int indexFileID = -1;
    int inFileID = -1;
    int *fileID;
    const int indexVar = 0;
    char *fileName;

    char **fileNames;
    char **varInfo;
    char **indexVarInfo;
    Bool **readInVars = SW_Domain->netCDFInput.readInVars;
    Bool *useIndexFile = SW_Domain->netCDFInput.useIndexFile;
    Bool fileIsIndex;
    Bool primCRSIsGeo;
    char *crsName;
    unsigned int weathFileIndex = SW_Domain->SW_PathInputs.weathStartFileIndex;
    const Bool openInPar = swFALSE;
    const int openMode = NC_NOWRITE;

    /* Check actual input files provided by the user */
    ForEachNCInKey(inKey) {
        if (readInVars[inKey][0] && inKey > eSW_InDomain) {
            indexVarInfo = SW_Domain->netCDFInput.inVarInfo[inKey][0];
            fileNames = SW_Domain->SW_PathInputs.ncInFiles[inKey];

            for (var = 0; var < numVarsInKey[inKey]; var++) {
                if (readInVars[inKey][var + 1] &&
                    (var > indexVar || (var == indexVar && useIndexFile[inKey])
                    )) {

                    fileIsIndex = (Bool) (var == indexVar);
                    fileID = (fileIsIndex) ? &indexFileID : &inFileID;
                    varInfo = SW_Domain->netCDFInput.inVarInfo[inKey][var];
                    primCRSIsGeo =
                        (Bool) (strcmp(
                                    varInfo[INGRIDMAPPING], "latitude_longitude"
                                ) == 0);

                    fileName = (inKey != eSW_InWeather || var == indexVar) ?
                                   fileNames[var] :
                                   SW_Domain->SW_PathInputs
                                       .ncWeatherInFiles[var][weathFileIndex];

                    if (inKey == eSW_InMarkov && !FileExists(fileName)) {
                        continue;
                    }

                    SW_NC_open_mode(fileName, openMode, fileID, LogInfo);
                    checkJumpToLabel(LogInfo->stopRun, freeMem);

                    /* Check the current input file either against the
                       domain (current file is an index file or the input
                       file's domain matches the programs domain exactly),
                       otherwise, compare the input file against the
                       provided index file */
                    if (fileIsIndex) {
                        SW_NC_check(
                            SW_Domain,
                            fileID,
                            fileNames[var],
                            openInPar,
                            openMode,
                            LogInfo
                        );
                    } else if (readInVars[inKey][1] && useIndexFile[inKey]) {
                        crsName = (primCRSIsGeo) ? varInfo[INCRSNAME] :
                                                   indexVarInfo[INCRSNAME];

                        /* index file exists */
                        check_input_file_against_index(
                            SW_Domain->netCDFInput.inVarInfo[inKey][var],
                            indexFileID,
                            inFileID,
                            crsName,
                            varInfo[INCRSNAME],
                            LogInfo
                        );
                    }
                    if (LogInfo->stopRun) {
                        goto freeMem;
                    }

                    if (strcmp(varInfo[INVAXIS], "NA") != 0) {
                        compare_pft_strings(
                            inFileID, varInfo[INVAXIS], LogInfo
                        );
                        checkJumpToLabel(LogInfo->stopRun, freeMem);
                    }

                    nc_close(inFileID);
                    inFileID = -1;
                }
            }

            nc_close(indexFileID);
            indexFileID = -1;
        }
    }

freeMem:
    if (inFileID > -1) {
        nc_close(inFileID);
    }

    if (indexFileID > -1) {
        nc_close(indexFileID);
    }

    free_tempcoords_close_files(NULL, 0);
}

/**
@brief Open netCDF file(s) that contain(s) domain and progress variables

These files are kept open during simulations
    * to read geographic coordinates from the domain
    * to identify and update progress

@param[in] rank The rank of the current process
@param[in,out] SW_netCDFIn Constant netCDF input file information
@param[in,out] SW_PathInputs Struct of type SW_PATH_INPUTS which
holds basic information about input files and values
@param[out] LogInfo Holds information on warnings and errors
*/
void SW_NCIN_open_dom_prog_files(
    int rank,
    SW_NETCDF_IN *SW_netCDFIn,
    SW_PATH_INPUTS *SW_PathInputs,
    LOG_INFO *LogInfo
) {
    Bool fileExists;
    char **inDomFileNames = SW_PathInputs->ncInFiles[eSW_InDomain];
    int *ncDomFileIDs = SW_PathInputs->ncDomFileIDs;

    int fileNum;
    int openType;
    int *fileID;
    char ***inDomVarInfo = SW_netCDFIn->inVarInfo[eSW_InDomain];
    char *fileName;
    char *domFile = inDomFileNames[vNCdom];
    char *progStatusFile = inDomFileNames[vNCprogStatus];
    char *varName;
    Bool progStatusDom = (Bool) (strcmp(domFile, progStatusFile) == 0);

    // Open the domain/progress netCDF
    for (fileNum = vNCdom; fileNum <= vNCprogStatus; fileNum++) {
        fileName = inDomFileNames[fileNum];
        fileID = &ncDomFileIDs[fileNum];
        varName = inDomVarInfo[fileNum][INNCVARNAME];

        fileExists = FileExists(fileName);

#if defined(SWMPI)
        MPI_Barrier(MPI_COMM_WORLD);
#endif

        if (fileExists) {
            // Close a file opened earlier (see `SW_NCIN_open_dom_temp()`)
            if (*fileID > -1) {
                nc_close(*fileID);
                *fileID = -1;
            }

            if (fileNum == vNCdom && progStatusDom) {
                // Opened once below as the progress file
                continue;
            }

            openType =
                ((fileNum == vNCdom && progStatusDom) || fileNum > vNCdom) ?
                    NC_WRITE :
                    NC_NOWRITE;
#if defined(SWMPI)
            if (fileNum > vNCdom) {
                SW_NC_open_par(fileName, openType, fileID, LogInfo);
            } else if (rank == ROOT_PROC) {
                SW_NC_open(fileName, openType, fileID, LogInfo);
            }
#else
            SW_NC_open(fileName, openType, fileID, LogInfo);
            (void) rank;
#endif
            checkReturn(LogInfo->stopRun);

            /*
              Get the ID for the domain variable and the progress variable
              (`SW_NCIN_create_progress()` created the progress variable
              if it was missing); a missing variable is an error
            */
            SW_NC_get_var_identifier(
                *fileID, varName, &SW_netCDFIn->ncDomVarIDs[fileNum], LogInfo
            );
            checkReturn(LogInfo->stopRun);
        }
    }

    /* If the progress variable is contained in the domain netCDF, then
       the file is opened once (as the progress file: for writing and, with
       SWMPI, for parallel access by all processes) and the domain uses
       the same identifier; opening the file twice fails (or, with SWMPI,
       hangs) */
    if (progStatusDom) {
        ncDomFileIDs[vNCdom] = ncDomFileIDs[vNCprogStatus];

        SW_NC_get_var_identifier(
            ncDomFileIDs[vNCdom],
            inDomVarInfo[vNCdom][INNCVARNAME],
            &SW_netCDFIn->ncDomVarIDs[vNCdom],
            LogInfo
        );
    }
}

/**
@brief Close all opened input netCDF files

@param[in] openInWeathFileIDs Current (potentially open) weather
input file IDs to be closed
*/
void SW_NCIN_close_in_files(int *openInWeathFileIDs) {
    int varNum;

    if (!isnull(openInWeathFileIDs)) {
        for (varNum = 0; varNum < numVarsInKey[eSW_InWeather]; varNum++) {
            if (openInWeathFileIDs[varNum] > -1) {
                nc_close(openInWeathFileIDs[varNum]);
                openInWeathFileIDs[varNum] = -1;
            }
        }
    }
}

/**
@brief Close all netCDF files that have been opened while the program ran

@param[in,out] SW_PathInputs Struct of type SW_PATH_INPUTS which
    holds basic information about input files and values
*/
void SW_NCIN_close_files(SW_PATH_INPUTS *SW_PathInputs) {
    int fileNum;
    int fileID;
    int *fileIDs = SW_PathInputs->ncDomFileIDs;
    int seenIDs[SW_NVARDOM] = {0};
    int seenIndex;
    Bool foundID;

    SW_NCIN_close_in_files(SW_PathInputs->openInWeathFileID);

    for (fileNum = 0; fileNum < SW_NVARDOM; fileNum++) {
        seenIndex = 0;
        foundID = swFALSE;
        fileID = fileIDs[fileNum];

        while (!foundID && seenIndex < fileNum) {
            foundID = (Bool) (seenIDs[seenIndex] == fileID);
            seenIndex++;
        }

        if (!foundID) {
            seenIDs[seenIndex] = fileID;
            nc_close(fileID);
        }
    }
}

/**
@brief Initializes pointers only pertaining to netCDF input information

@param[in,out] SW_netCDFIn Constant netCDF input file information
*/
void SW_NCIN_init_ptrs(SW_NETCDF_IN *SW_netCDFIn) {
    int k;
    int coordNum;
    int index;
    const int numCoords = 2;

    ForEachNCInKey(k) {
        SW_netCDFIn->inVarInfo[k] = NULL;
        SW_netCDFIn->units_sw[k] = NULL;
        SW_netCDFIn->uconv[k] = NULL;
        SW_netCDFIn->readInVars[k] = NULL;
        SW_netCDFIn->dimOrderInVar[k] = NULL;

        for (coordNum = 0; coordNum < numCoords; coordNum++) {
            SW_netCDFIn->projCoordConvs[k][coordNum] = NULL;
        }

        SW_netCDFIn->isInDomDiscrete[k] = swFALSE;
    }

    SW_netCDFIn->weathCalOverride = NULL;
    SW_netCDFIn->domXCoordsGeo = NULL;
    SW_netCDFIn->domYCoordsGeo = NULL;
    SW_netCDFIn->domXCoordsProj = NULL;
    SW_netCDFIn->domYCoordsProj = NULL;
    SW_netCDFIn->progVals = NULL;

    for (index = 0; index < SW_NSTRIDEINFO; index++) {
        SW_netCDFIn->weathStrideInfo[index] = -2;
    }
}

void SW_NCIN_deconstruct(SW_NETCDF_IN *SW_netCDFIn) {

    int k;
    int freeIndex;
    const int numFreeVals = 4;
    double **freeArray[] = {
        &SW_netCDFIn->domYCoordsGeo,
        &SW_netCDFIn->domXCoordsGeo,
        &SW_netCDFIn->domYCoordsProj,
        &SW_netCDFIn->domXCoordsProj
    };

    for (freeIndex = 0; freeIndex < numFreeVals; freeIndex++) {
        if (!isnull(*freeArray[freeIndex])) {
            free(*freeArray[freeIndex]);
            *freeArray[freeIndex] = NULL;
        }
    }

    ForEachNCInKey(k) { SW_NCIN_dealloc_inputkey_var_info(SW_netCDFIn, k); }
}

/**
@brief Deconstruct netCDF input variable information

@param[in,out] SW_netCDFIn Constant netCDF input file information
@param[in] key Category of input variables that is being deconstructed
*/
void SW_NCIN_dealloc_inputkey_var_info(SW_NETCDF_IN *SW_netCDFIn, int key) {
    int varNum;
    int varsInKey;
    int attNum;
    char *attStr;
    int coordNum;
    const int numCoords = 2;

    varsInKey = numVarsInKey[key];

    if (key == eSW_InWeather) {
        if (!isnull(SW_netCDFIn->weathCalOverride)) {
            for (varNum = 0; varNum < numVarsInKey[eSW_InWeather]; varNum++) {
                if (!isnull(SW_netCDFIn->weathCalOverride[varNum])) {
                    free((void *) SW_netCDFIn->weathCalOverride[varNum]);
                    SW_netCDFIn->weathCalOverride[varNum] = NULL;
                }
            }

            free((void *) SW_netCDFIn->weathCalOverride);
            SW_netCDFIn->weathCalOverride = NULL;
        }
    }

    if (!isnull(SW_netCDFIn->inVarInfo[key])) {
        for (varNum = 0; varNum < varsInKey; varNum++) {
            if (!isnull(SW_netCDFIn->inVarInfo[key][varNum])) {
                for (attNum = 0; attNum < NUM_INPUT_INFO; attNum++) {
                    attStr = SW_netCDFIn->inVarInfo[key][varNum][attNum];

                    if (!isnull(attStr)) {
                        free(
                            (void *) SW_netCDFIn->inVarInfo[key][varNum][attNum]
                        );
                        SW_netCDFIn->inVarInfo[key][varNum][attNum] = NULL;
                    }
                }

                free((void *) SW_netCDFIn->inVarInfo[key][varNum]);
                SW_netCDFIn->inVarInfo[key][varNum] = NULL;
            }
        }

        free((void *) SW_netCDFIn->inVarInfo[key]);
        SW_netCDFIn->inVarInfo[key] = NULL;
    }

    if (!isnull(SW_netCDFIn->units_sw[key])) {
        for (varNum = 0; varNum < varsInKey; varNum++) {
            if (!isnull((void *) SW_netCDFIn->units_sw[key][varNum])) {
                free((void *) SW_netCDFIn->units_sw[key][varNum]);
                SW_netCDFIn->units_sw[key][varNum] = NULL;
            }
        }

        free((void *) SW_netCDFIn->units_sw[key]);
        SW_netCDFIn->units_sw[key] = NULL;
    }

    if (!isnull(SW_netCDFIn->uconv[key])) {
        for (varNum = 0; varNum < varsInKey; varNum++) {
            if (!isnull(SW_netCDFIn->uconv[key][varNum])) {
#if defined(SWNETCDF) && defined(SWUDUNITS)
                cv_free(SW_netCDFIn->uconv[key][varNum]);
#else
                free((void *) SW_netCDFIn->uconv[key][varNum]);
#endif
                SW_netCDFIn->uconv[key][varNum] = NULL;
            }
        }

        free((void *) SW_netCDFIn->uconv[key]);
        SW_netCDFIn->uconv[key] = NULL;
    }

    if (!isnull((void *) SW_netCDFIn->readInVars[key])) {
        free((void *) SW_netCDFIn->readInVars[key]);
        SW_netCDFIn->readInVars[key] = NULL;
    }

    if (!isnull((void *) SW_netCDFIn->dimOrderInVar[key])) {
        for (varNum = 0; varNum < varsInKey; varNum++) {
            if (!isnull((void *) SW_netCDFIn->dimOrderInVar[key][varNum])) {
                free((void *) SW_netCDFIn->dimOrderInVar[key][varNum]);
                SW_netCDFIn->dimOrderInVar[key][varNum] = NULL;
            }
        }

        free((void *) SW_netCDFIn->dimOrderInVar[key]);
        SW_netCDFIn->dimOrderInVar[key] = NULL;
    }

    if (!isnull((void *) SW_netCDFIn->projCoordConvs[key])) {
        for (coordNum = 0; coordNum < numCoords; coordNum++) {
            if (!isnull((void *) SW_netCDFIn->projCoordConvs[key][coordNum])) {
#if defined(SWNETCDF) && defined(SWUDUNITS)
                cv_free(SW_netCDFIn->projCoordConvs[key][coordNum]);
#else
                free((void *) SW_netCDFIn->projCoordConvs[key][coordNum]);
#endif
                SW_netCDFIn->projCoordConvs[key][coordNum] = NULL;
            }
        }
    }
}

/**
@brief Deep copy a source instance of SW_NETCDF_IN into a destination instance

@param[in] nSites Number of sites to allocate/deep copy
@param[in] source_input Source input netCDF information to copy
@param[out] dest_input Destination input netCDF information to be copied
into from it's source counterpart
@param[out] LogInfo Holds information on warnings and errors
*/
void SW_NCIN_deepCopy(
    size_t nSites,
    SW_NETCDF_IN *source_input,
    SW_NETCDF_IN *dest_input,
    LOG_INFO *LogInfo
) {
    int k;
    int numVars;
    int varNum;
    int atNum;
    int dimNum;
    int coord;
    size_t nCoord;
    size_t site;

    const int nCoords = 4;

    double **allocDomInfoSrc[] = {
        &source_input->domYCoordsGeo,
        &source_input->domXCoordsGeo,
        &source_input->domYCoordsProj,
        &source_input->domXCoordsProj
    };

    double **allocDomInfoDest[] = {
        &dest_input->domYCoordsGeo,
        &dest_input->domXCoordsGeo,
        &dest_input->domYCoordsProj,
        &dest_input->domXCoordsProj
    };

    size_t allocDomInfoSizes[] = {
        source_input->domYCoordGeoSize,
        source_input->domXCoordGeoSize,
        source_input->domYCoordProjSize,
        source_input->domXCoordProjSize
    };

    memcpy(dest_input, source_input, sizeof(*dest_input));

    SW_NCIN_init_ptrs(dest_input);

    if (!isnull(source_input->progVals)) {
        dest_input->progVals = (signed char *) Mem_Malloc(
            sizeof(signed char) * nSites, "SW_NCIN_deepCopy", LogInfo
        );
        if (LogInfo->stopRun) {
            return;
        }

        for (site = 0; site < nSites; site++) {
            dest_input->progVals[site] = source_input->progVals[site];
        }
    }

    for (coord = 0; coord < nCoords; coord++) {
        if (!isnull(*(allocDomInfoSrc[coord]))) {
            *(allocDomInfoDest[coord]) = (double *) Mem_Malloc(
                sizeof(double) * allocDomInfoSizes[coord],
                "SW_NCIN_deepCopy",
                LogInfo
            );
            if (LogInfo->stopRun) {
                return;
            }

            for (nCoord = 0; nCoord < allocDomInfoSizes[coord]; nCoord++) {
                (*(allocDomInfoDest[coord]))[nCoord] =
                    (*(allocDomInfoSrc[coord]))[nCoord];
            }
        }
    }

    ForEachNCInKey(k) {
        numVars = numVarsInKey[k];

        SW_NCIN_alloc_inputkey_var_info(dest_input, k, LogInfo);
        if (LogInfo->stopRun) {
            return; /* Exit function prematurely due to error */
        }

        SW_NCIN_allocDimVar(numVars, &dest_input->dimOrderInVar[k], LogInfo);
        if (LogInfo->stopRun) {
            return; /* Exit function prematurely due to error */
        }

        if (k == eSW_InWeather) {
            if (!isnull(source_input->weathCalOverride)) {
                for (varNum = 0; varNum < numVars; varNum++) {
                    if (!isnull(source_input->weathCalOverride[varNum])) {
                        dest_input->weathCalOverride[varNum] = Str_Dup(
                            source_input->weathCalOverride[varNum], LogInfo
                        );

                        if (LogInfo->stopRun) {
                            return;
                        }
                    }
                }
            }
        }

        if (!isnull(source_input->inVarInfo[k])) {
            dest_input->readInVars[k][0] = source_input->readInVars[k][0];

            for (varNum = 0; varNum < numVars; varNum++) {
                dest_input->readInVars[k][varNum + 1] =
                    source_input->readInVars[k][varNum + 1];

                if (!isnull(source_input->inVarInfo[k][varNum])) {
                    for (atNum = 0; atNum < NUM_INPUT_INFO; atNum++) {

                        if (!isnull(source_input->inVarInfo[k][varNum][atNum]
                            )) {

                            dest_input->inVarInfo[k][varNum][atNum] = Str_Dup(
                                source_input->inVarInfo[k][varNum][atNum],
                                LogInfo
                            );
                            if (LogInfo->stopRun) {
                                return; /* Exit function prematurely due
                                            to error */
                            }
                        }
                    }
                }

                if (!isnull(source_input->units_sw[k][varNum])) {
                    dest_input->units_sw[k][varNum] =
                        Str_Dup(source_input->units_sw[k][varNum], LogInfo);
                    if (LogInfo->stopRun) {
                        return; // Exit function prematurely due
                                // to error
                    }
                }
            }
        }

        if (!isnull(source_input->dimOrderInVar[k])) {
            for (varNum = 0; varNum < numVars; varNum++) {
                if (!isnull(source_input->dimOrderInVar[k][varNum])) {
                    for (dimNum = 0; dimNum < MAX_NDIMS; dimNum++) {
                        dest_input->dimOrderInVar[k][varNum][dimNum] =
                            source_input->dimOrderInVar[k][varNum][dimNum];
                    }
                }
            }
        }
    }
    if (LogInfo->stopRun) {
        return;
    }

    SW_NCIN_create_units_converters(dest_input, LogInfo);
}

/*
@brief Read input netCDF variables that the user will provide

@param[in,out] SW_netCDFIn Constant netCDF input file information
@param[in] SW_netCDFOut Constant netCDF output file information
@param[in] SW_PathInputs Struct of type SW_PATH_INPUTS which
    holds basic information about input files and values
@param[out] LogInfo Holds information on warnings and errors
*/
void SW_NCIN_read_input_vars(
    SW_NETCDF_IN *SW_netCDFIn,
    SW_NETCDF_OUT *SW_netCDFOut,
    SW_PATH_INPUTS *SW_PathInputs,
    LOG_INFO *LogInfo
) {

    FILE *f;
    int lineno = 0;
    char *MyFileName;
    int scanRes;
    int infoIndex;
    int copyInfoIndex = 0;
    int index;
    int strInfoInd;
    char *tempPtr;
    char inbuf[LARGE_VALUE] = {'\0'};
    char input[NIN_VAR_INPUTS][MAX_ATTVAL_SIZE] = {"\0"};
    /* readLineFormat:
        (NIN_VAR_INPUTS - 1) times `%255[^\t]\t`
        followed by one final `%255[^\t]` without the tab at the end
        255 must be equal to MAX_ATTVAL_SIZE - 1 */
    const char *readLineFormat =
        "%255[^\t]\t%255[^\t]\t%255[^\t]\t%255[^\t]\t%255[^\t]\t%255[^\t]\t"
        "%255[^\t]\t%255[^\t]\t%255[^\t]\t%255[^\t]\t%255[^\t]\t%255[^\t]\t"
        "%255[^\t]\t%255[^\t]\t%255[^\t]\t%255[^\t]\t%255[^\t]\t%255[^\t]\t"
        "%255[^\t]\t%255[^\t]\t%255[^\t]\t%255[^\t]\t%255[^\t]\t%255[^\t]";

#if defined(SWDEBUG)
    /* 9 = length of each `%255[^\t]\t` specifier in readLineFormat */
    if ((NIN_VAR_INPUTS * 9 - 1) != strlen(readLineFormat)) {
        LogError(
            LogInfo,
            LOGERROR,
            "Programmer: SW_NCIN_read_input_vars(): "
            "NIN_VAR_INPUTS = %d must match the number of specifiers "
            "'%%255[^\\t]\\t' (estimated n = %d) in readLineFormat",
            NIN_VAR_INPUTS,
            (strlen(readLineFormat) + 1) / 9
        );
        return; // Exit prematurely due to error
    }
#endif

    int tempStrideInfo[SW_NSTRIDEINFO];

    const int keyInd = 0;
    const int SWVarNameInd = 1;
    const int SWUnitInd = 2;
    const int doInputInd = 3;
    const int ncFileNameInd = 4;
    const int ncVarNameInd = 5;
    const int ncVarUnitsInd = 6;
    const int ncDomTypeInd = 7;
    const int ncSiteNameInd = 8;
    const int ncCRSNameInd = 9;
    const int ncGridMapInd = 10;
    const int ncXAxisInd = 11;
    const int ncXDimInd = 12;
    const int ncYAxisInd = 13;
    const int ncYDimInd = 14;
    const int ncZAxisInd = 15;
    const int ncTAxisInd = 16;
    const int ncStYrInd = 17;
    const int ncStStartInd = 18;
    const int ncStEndInd = 19;
    const int ncStPatInd = 20;

    /* -2 indicates that the weather stride information has not been set yet */
    for (index = 0; index < SW_NSTRIDEINFO; index++) {
        SW_netCDFIn->weathStrideInfo[index] = -2;
    }
    const int ncCalendarInd = 21;
    const int ncVAxisInd = 22;
    const int userComInd = 23;

    int inKey = -1;
    int inVarNum = -1;
    int doInput = 0;
    int maxVarIter = 1;
    int varIter;

    Bool copyInfo = swFALSE;
    Bool isIndexFile = swFALSE;
    Bool isAllVegVar = swFALSE;

    /* Acceptable non-numerical values for stride year, stride start, and
       stride end, respectively */
    const char *accStrVal[SW_NSTRIDEINFO] = {"Inf", "NA", "NA"};
    char **varInfoPtr = NULL;

    MyFileName = SW_PathInputs->txtInFiles[eNCIn];
    f = OpenFile(MyFileName, "r", LogInfo);
    if (LogInfo->stopRun) {
        return; /* Exit function prematurely due to error */
    }

    SW_NCIN_alloc_input_var_info(SW_netCDFIn, LogInfo);
    if (LogInfo->stopRun) {
        return; /* Exit function prematurely due to error */
    }

    while (GetALine(f, inbuf, LARGE_VALUE, LogInfo)) {
        scanRes = sscanf(
            inbuf,
            readLineFormat,
            input[keyInd],
            input[SWVarNameInd],
            input[SWUnitInd],
            input[doInputInd],
            input[ncFileNameInd],
            input[ncVarNameInd],
            input[ncVarUnitsInd],
            input[ncDomTypeInd],
            input[ncSiteNameInd],
            input[ncCRSNameInd],
            input[ncGridMapInd],
            input[ncXAxisInd],
            input[ncXDimInd],
            input[ncYAxisInd],
            input[ncYDimInd],
            input[ncZAxisInd],
            input[ncTAxisInd],
            input[ncStYrInd],
            input[ncStStartInd],
            input[ncStEndInd],
            input[ncStPatInd],
            input[ncCalendarInd],
            input[ncVAxisInd],
            input[userComInd]
        );

        if (scanRes != NIN_VAR_INPUTS) {
            LogError(
                LogInfo,
                LOGERROR,
                "%s [row %d]: %d instead of %d columns found. "
                "Enter 'NA' if value should not have anything.",
                MyFileName,
                lineno + 1,
                scanRes,
                NIN_VAR_INPUTS
            );
            goto closeFile; /* Exit function prematurely due to error */
        }

        if (lineno == 0) {
            for (index = keyInd; index <= userComInd; index++) {
                tempPtr = (char *) expectedColNames[index];
                if (strcmp(input[index], tempPtr) != 0) {
                    LogError(
                        LogInfo,
                        LOGERROR,
                        "Column '%s' was found instead of '%s' in the "
                        "input file '%s'.",
                        input[index],
                        expectedColNames[index],
                        MyFileName
                    );
                    goto closeFile; /* Exit function prematurely due to error */
                }
            }
            lineno++;
            continue;
        }

        doInput = sw_strtoi(input[doInputInd], MyFileName, LogInfo);
        if (LogInfo->stopRun) {
            goto closeFile;
        }

        if (doInput) {
            get_2d_input_key(
                input[keyInd],
                input[SWVarNameInd],
                &inKey,
                &inVarNum,
                &isIndexFile,
                &isAllVegVar
            );

            if ((isIndexFile && inVarNum == KEY_NOT_FOUND) ||
                (inKey == eSW_NoInKey || inVarNum == KEY_NOT_FOUND)) {

                if (isIndexFile && inVarNum == KEY_NOT_FOUND) {
                    LogError(
                        LogInfo,
                        LOGERROR,
                        "Could not find a match for the index name '%s'.",
                        input[SWVarNameInd]
                    );
                } else {
                    LogError(
                        LogInfo,
                        LOGERROR,
                        "Could not determine what the variable '%s' is "
                        "within the key '%s'.",
                        input[SWVarNameInd],
                        input[keyInd]
                    );
                }

                goto closeFile;
            }

            /* Copy various information including the weather/input
               variable information.
               If the current variable has PFT-axis, loop through NVEGTYPES
               to copy the same information for the same variables across
               all vegetation types.
                   Assumption: contiguous arrangement of such variables
                   across NVEGTYPES.
               Error if a variable is repeated */
            maxVarIter = isAllVegVar ? NVEGTYPES : 1;

            for (varIter = 0; varIter < maxVarIter; varIter++) {
                copyInfoIndex = 0;

                /* Error if this input has been seen already */
                if (SW_netCDFIn->readInVars[inKey][inVarNum + 1]) {
                    LogError(
                        LogInfo,
                        LOGERROR,
                        "The SW2 input variable '%s' has more than one entry.",
                        input[SWVarNameInd]
                    );
                    goto closeFile;
                }

                /* Check to see if the key hasn't been input before and
                if correct, allocate file space for the key */
                if (!SW_netCDFIn->readInVars[inKey][0] &&
                    isnull(SW_PathInputs->ncInFiles[inKey])) {

                    SW_NCIN_alloc_file_information(
                        numVarsInKey[inKey],
                        inKey,
                        &SW_PathInputs->ncInFiles[inKey],
                        &SW_PathInputs->ncWeatherInFiles,
                        LogInfo
                    );
                    if (LogInfo->stopRun) {
                        /* Exit function prematurely due to error */
                        goto closeFile;
                    }
                }

                /* Handle weather-only information */
                if (inKey == eSW_InWeather && !isIndexFile) {
                    strInfoInd = SW_INSTRIDEYR;

                    /* Copy stride number of years, stride start year, and
                       stride end year */
                    for (index = ncStYrInd; index <= ncStEndInd; index++) {
                        if (strcmp(input[index], accStrVal[strInfoInd]) == 0) {
                            tempStrideInfo[strInfoInd] = -1;
                        } else {
                            tempStrideInfo[strInfoInd] =
                                sw_strtoi(input[index], MyFileName, LogInfo);

                            if (index == ncStYrInd &&
                                tempStrideInfo[strInfoInd] <= 0) {
                                LogError(
                                    LogInfo,
                                    LOGERROR,
                                    "The variable '%s' has stride years <= 0.",
                                    input[ncVarNameInd]
                                );
                                goto closeFile;
                            }
                        }
                        if (LogInfo->stopRun) {
                            /* Exit function prematurely due to error */
                            goto closeFile;
                        }

                        strInfoInd++;
                    }

                    /* If the stride informatoin has never been set before,
                       set it; once it's set, check to make sure that the
                       succeeding weather input variables have the same
                       stride start/end/number of years */
                    if (SW_netCDFIn->weathStrideInfo[0] == -2) {
                        for (index = 0; index < SW_NSTRIDEINFO; index++) {
                            SW_netCDFIn->weathStrideInfo[index] =
                                tempStrideInfo[index];
                        }
                    } else {
                        if (SW_netCDFIn->weathStrideInfo[SW_INSTRIDEYR] !=
                                tempStrideInfo[SW_INSTRIDEYR] ||
                            SW_netCDFIn->weathStrideInfo[SW_INSTRIDESTART] !=
                                tempStrideInfo[SW_INSTRIDESTART] ||
                            SW_netCDFIn->weathStrideInfo[SW_INSTRIDEEND] !=
                                tempStrideInfo[SW_INSTRIDEEND]) {

                            LogError(
                                LogInfo,
                                LOGERROR,
                                "Weather variable '%s' does not have the same "
                                "stride start year, end year, and/or length "
                                "as the other weather variable(s).",
                                input[ncVarNameInd]
                            );

                            /* Exit function prematurely due to error */
                            goto closeFile;
                        }
                    }

                    SW_netCDFIn->weathCalOverride[inVarNum] =
                        Str_Dup(input[ncCalendarInd], LogInfo);
                    if (LogInfo->stopRun) {
                        goto closeFile; /* Exit function prematurely due to
                                           error */
                    }
                }

                SW_netCDFIn->readInVars[inKey][inVarNum + 1] = swTRUE;

                /* Shortcut the flags in the first index to reduce checking
                   in the future */
                if (!isIndexFile) {
                    SW_netCDFIn->readInVars[inKey][0] = swTRUE;
                }

                /* Save file to input file list */
                SW_PathInputs->ncInFiles[inKey][inVarNum] =
                    Str_Dup(input[ncFileNameInd], LogInfo);
                if (LogInfo->stopRun) {
                    goto closeFile; /* Exit function prematurely due to error */
                }

                /* Copy variable unit for SW2 */
                if (strcmp(input[SWUnitInd], "NA") != 0 &&
                    strcmp(input[SWUnitInd], swInVarUnits[inKey][inVarNum]) !=
                        0) {

                    LogError(
                        LogInfo,
                        LOGWARN,
                        "Input column, 'SW2 units', value does not match "
                        "the units of SW2. The units '%s' will be "
                        "used instead of '%s' for the nc variable '%s'.",
                        swInVarUnits[inKey][inVarNum],
                        input[SWUnitInd],
                        input[ncVarNameInd]
                    );
                }

                SW_netCDFIn->units_sw[inKey][inVarNum] =
                    Str_Dup(swInVarUnits[inKey][inVarNum], LogInfo);
                if (LogInfo->stopRun) {
                    goto closeFile; /* Exit function prematurely due to error */
                }

                /* Copy other useful information that is not soley for
                weather or specifying if the weather variable is to be input
                */
                varInfoPtr = SW_netCDFIn->inVarInfo[inKey][inVarNum];
                for (infoIndex = SWUnitInd; infoIndex < userComInd;
                     infoIndex++) {
                    copyInfo = (Bool) (infoIndex != doInputInd &&
                                       infoIndex != ncStYrInd &&
                                       infoIndex != ncStStartInd &&
                                       infoIndex != ncStEndInd &&
                                       infoIndex != ncCalendarInd &&
                                       infoIndex != ncFileNameInd);

                    if (copyInfo) {
                        varInfoPtr[copyInfoIndex] =
                            Str_Dup(input[infoIndex], LogInfo);

                        if (LogInfo->stopRun) {
                            goto closeFile; /* Exit function prematurely due to
                                               error */
                        }

                        copyInfoIndex++;
                    }
                }

                if (inKey == eSW_InSoil && !isIndexFile) {
                    if (strcmp(input[ncZAxisInd], "NA") == 0) {
                        LogError(
                            LogInfo,
                            LOGERROR,
                            "Soil variable '%s' does not have a name for the "
                            "Z-axis where one is required.",
                            input[SWVarNameInd]
                        );
                        goto closeFile;
                    }
                }

                /* Increment variable number.
                   Assumption: contiguous arrangement of such variables
                   across NVEGTYPES. */
                inVarNum += 1;
            }

            if (isAllVegVar) {
                if (strcmp(input[ncVAxisInd], "NA") == 0) {
                    LogError(
                        LogInfo,
                        LOGERROR,
                        "The variable '%s' within the input key '%s' "
                        "has a value of 'NA' for the column 'ncVAxisName'.",
                        input[SWVarNameInd],
                        possInKeys[inKey]
                    );
                    goto closeFile; /* Exit function prematurely due to error */
                }
            } else if (inKey == eSW_InVeg || inKey == eSW_InSoil) {
                if (strcmp(input[ncVAxisInd], "NA") != 0) {
                    LogError(
                        LogInfo,
                        LOGERROR,
                        "The variable '%s' within the input key '%s' "
                        "has an unexpected value that is not 'NA' for "
                        "the column 'ncVAxisName'.",
                        input[SWVarNameInd],
                        possInKeys[inKey]
                    );
                    goto closeFile; /* Exit function prematurely due to error */
                }
            }
        }

        lineno++;
    }
    if (LogInfo->stopRun) {
        goto closeFile;
    }

    check_for_input_domain(SW_netCDFIn->readInVars[eSW_InDomain], LogInfo);
    if (LogInfo->stopRun) {
        goto closeFile;
    }

    /* Check columns of tsv input file */
    check_input_variables(
        SW_netCDFOut,
        SW_netCDFIn->inVarInfo,
        SW_netCDFIn->weathStrideInfo,
        SW_netCDFIn->readInVars,
        LogInfo
    );

closeFile: { CloseFile(&f, LogInfo); }
}

/**
@brief Wrapper function to allocate input request variables
and input variable information

@param[out] SW_netCDFIn Constant netCDF input file information
@param[out] LogInfo Holds information on warnings and errors
*/
void SW_NCIN_alloc_input_var_info(
    SW_NETCDF_IN *SW_netCDFIn, LOG_INFO *LogInfo
) {
    int key;

    ForEachNCInKey(key) {
        SW_NCIN_alloc_inputkey_var_info(SW_netCDFIn, key, LogInfo);
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }
    }
}

/*
@brief Allocate/initialize input information based on an input category

@param[out] SW_netCDFIn Constant netCDF input file information
@param[in] key Category of input information that is being initialized
@param[out] LogInfo Holds information on warnings and errors
*/
void SW_NCIN_alloc_inputkey_var_info(
    SW_NETCDF_IN *SW_netCDFIn, int key, LOG_INFO *LogInfo
) {

    if (key == eSW_InWeather) {
        alloc_overrideCalendars(
            &SW_netCDFIn->weathCalOverride, numVarsInKey[key], LogInfo
        );
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }
    }

    SW_NC_alloc_req(
        &SW_netCDFIn->readInVars[key], numVarsInKey[key] + 1, LogInfo
    );
    if (LogInfo->stopRun) {
        return; /* Exit function prematurely due to error */
    }

    SW_NC_alloc_vars(
        &SW_netCDFIn->inVarInfo[key], numVarsInKey[key], NUM_INPUT_INFO, LogInfo
    );
    if (LogInfo->stopRun) {
        return; /* Exit function prematurely due to error */
    }

    SW_NC_alloc_unitssw(
        &SW_netCDFIn->units_sw[key], numVarsInKey[key], LogInfo
    );
    if (LogInfo->stopRun) {
        return; /* Exit function prematurely due to error */
    }

    SW_NC_alloc_uconv(&SW_netCDFIn->uconv[key], numVarsInKey[key], LogInfo);
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }
}

/*
@brief Allocate/initialize all input file information

@param[in] numInVars Maximum number of variables within the given
input key
@param[in] key Category of input information that is being initialized
@param[out] inputFiles List of user-provided input files
@param[out] ncWeatherInFiles List of all weather input files
@param[out] LogInfo Holds information on warnings and errors
*/
void SW_NCIN_alloc_file_information(
    int numInVars,
    int key,
    char ***inputFiles,
    char ****ncWeatherInFiles,
    LOG_INFO *LogInfo
) {

    int varNum;

    /* Allocate/intiialize input and initialize index files */
    *inputFiles = (char **) Mem_Malloc(
        sizeof(char *) * numInVars, "alloc_input_files", LogInfo
    );
    if (LogInfo->stopRun) {
        return; /* Exit function prematurely due to error */
    }

    for (varNum = 0; varNum < numInVars; varNum++) {
        (*inputFiles)[varNum] = NULL;
    }

    if (key == eSW_InWeather) {
        alloc_weath_input_files(ncWeatherInFiles, numInVars, LogInfo);
    }
}

/**
Create unit converters for input variables

This function requires previous calls to
    - SW_NCIN_alloc_output_var_info() to initialize
      SW_NETCDF_IN.uconv[varIndex] to NULL
    - SW_NCIN_read_input_vars() to obtain user requested input units

@param[in,out] SW_netCDFIn Constant netCDF input file information
@param[out] LogInfo Holds information on warnings and errors
*/
void SW_NCIN_create_units_converters(
    SW_NETCDF_IN *SW_netCDFIn, LOG_INFO *LogInfo
) {
    int varIndex;
    int key;

#if defined(SWUDUNITS)
    ut_system *system;
    ut_unit *unitFrom;
    ut_unit *unitTo;

    /* silence udunits2 error messages */
    ut_set_error_message_handler(ut_ignore);

    /* Load unit system database */
    system = ut_read_xml(NULL);
#endif

    ForEachNCInKey(key) {
        if (!SW_netCDFIn->readInVars[key][0]) {
            continue;
        }

        for (varIndex = 0; varIndex < numVarsInKey[key]; varIndex++) {
            if (!SW_netCDFIn->readInVars[key][varIndex + 1] ||
                strcmp(
                    SW_netCDFIn->inVarInfo[key][varIndex][INVARUNITS], "NA"
                ) == 0) {
                continue; // Skip variable iteration
            }

#if defined(SWUDUNITS)
            if (!isnull(SW_netCDFIn->units_sw[key][varIndex])) {
                unitFrom = ut_parse(
                    system,
                    SW_netCDFIn->inVarInfo[key][varIndex][INVARUNITS],
                    UT_UTF8
                );
                unitTo = ut_parse(
                    system, SW_netCDFIn->units_sw[key][varIndex], UT_UTF8
                );

                /* If the input variable is shortwave radiation (daily or
                   mean monthly) or swrcp, the internal units should be NA */
                if (!((key == eSW_InWeather && varIndex == eiv_shortWaveRad) ||
                      (key == eSW_InClimate &&
                       varIndex == eiv_monthlyShortWaveRad) ||
                      (key == eSW_InSoil && varIndex >= eiv_swrcpMS[0] &&
                       varIndex <= eiv_swrcpMS[SWRC_PARAM_NMAX - 1]))) {

                    if (ut_are_convertible(unitFrom, unitTo)) {
                        // SW_netCDFIn.uconv[key][varIndex] was previously
                        // to NULL initialized
                        SW_netCDFIn->uconv[key][varIndex] =
                            ut_get_converter(unitFrom, unitTo);
                    }

                    if (isnull(SW_netCDFIn->uconv[key][varIndex])) {
                        // ut_are_convertible() is false or ut_get_converter()
                        // failed
                        LogError(
                            LogInfo,
                            LOGWARN,
                            "Units of variable '%s' cannot get converted from "
                            "internal '%s' to requested '%s'. "
                            "Input will use internal units.",
                            SW_netCDFIn->inVarInfo[key][varIndex][INNCVARNAME],
                            SW_netCDFIn->units_sw[key][varIndex],
                            SW_netCDFIn->inVarInfo[key][varIndex][INVARUNITS]
                        );

                        /* converter is not available: output in internal units
                         */
                        free(SW_netCDFIn->inVarInfo[key][varIndex][INVARUNITS]);
                        SW_netCDFIn->inVarInfo[key][varIndex][INVARUNITS] =
                            Str_Dup(
                                SW_netCDFIn->units_sw[key][varIndex], LogInfo
                            );
                    }
                }

                ut_free(unitFrom);
                ut_free(unitTo);
            }

#else
            /* udunits2 is not available: output in internal units */
            free(SW_netCDFIn->inVarInfo[key][varIndex][INVARUNITS]);
            if (!isnull(SW_netCDFIn->units_sw[key][varIndex])) {
                SW_netCDFIn->inVarInfo[key][varIndex][INVARUNITS] =
                    Str_Dup(SW_netCDFIn->units_sw[key][varIndex], LogInfo);
            }

            (void) eiv_shortWaveRad;
            (void) eiv_monthlyShortWaveRad;
#endif

            if (LogInfo->stopRun) {
                return; // Exit function prematurely due to error
            }
        }
    }


#if defined(SWUDUNITS)
    ut_free_system(system);
#endif
}

/**
@brief Allocate input file information for individual weather
variables

@param[out] outWeathFileNames List of all weather input files for a variable
@param[out] ncWeatherInStartEndYrs Start/end years of each weather input file
@param[in] numWeathIn Number of input weather files
@param[in] weathVar Weather variable index
@param[out] LogInfo Holds information on warnings and errors
*/
void SW_NCIN_alloc_weath_input_info(
    char ****outWeathFileNames,
    unsigned int ***ncWeatherInStartEndYrs,
    unsigned int numWeathIn,
    int weathVar,
    LOG_INFO *LogInfo
) {

    unsigned int inFileNum;

    (*outWeathFileNames)[weathVar] = (char **) Mem_Malloc(
        sizeof(char *) * numWeathIn, "SW_NCIN_alloc_weath_input_info", LogInfo
    );
    if (LogInfo->stopRun) {
        return; /* Exit function prematurely due to error */
    }

    for (inFileNum = 0; inFileNum < numWeathIn; inFileNum++) {
        (*outWeathFileNames)[weathVar][inFileNum] = NULL;
    }

    SW_NCIN_allocate_startEndYrs(ncWeatherInStartEndYrs, numWeathIn, LogInfo);
}

/**
@brief Allocate weather start and end years

@param[out] ncWeatherInStartEndYrs Start/end years of each weather input file
@param[in] numWeathIn Number of input weather files
@param[out] LogInfo Holds information on warnings and errors
*/
void SW_NCIN_allocate_startEndYrs(
    unsigned int ***ncWeatherInStartEndYrs,
    unsigned int numWeathIn,
    LOG_INFO *LogInfo
) {
    unsigned int inFileNum;

    if (isnull(*ncWeatherInStartEndYrs)) {
        (*ncWeatherInStartEndYrs) = (unsigned int **) Mem_Malloc(
            sizeof(unsigned int *) * numWeathIn,
            "SW_NCIN_allocate_startEndYrs",
            LogInfo
        );
        if (LogInfo->stopRun) {
            return; /* Exit function prematurely due to error */
        }

        for (inFileNum = 0; inFileNum < numWeathIn; inFileNum++) {
            (*ncWeatherInStartEndYrs)[inFileNum] = NULL;
        }

        for (inFileNum = 0; inFileNum < numWeathIn; inFileNum++) {
            (*ncWeatherInStartEndYrs)[inFileNum] = (unsigned int *) Mem_Malloc(
                sizeof(unsigned int) * 2,
                "SW_NCIN_allocate_startEndYrs",
                LogInfo
            );
            if (LogInfo->stopRun) {
                return; /* Exit function prematurely due to error */
            }
        }

        for (inFileNum = 0; inFileNum < numWeathIn; inFileNum++) {
            (*ncWeatherInStartEndYrs)[inFileNum][0] = 0;
            (*ncWeatherInStartEndYrs)[inFileNum][1] = 0;
        }
    }
}

/**
@brief Calculate information that will be used many times throughout
simulation runs so they do not need to be calculated again, more specifically,
storing the domain coordinates, if each input file key should use an
index file, and temporal indices for weather inputs

@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
temporal/spatial information for a set of simulation runs
@param[out] SW_WeatherIn Struct of type SW_WEATHER_INPUTS holding all relevant
information pretaining to meteorological input data
@param[out] LogInfo Holds information on warnings and errors
*/
void SW_NCIN_precalc_lookups(
    SW_DOMAIN *SW_Domain, SW_WEATHER_INPUTS *SW_WeatherIn, LOG_INFO *LogInfo
) {

    SW_NETCDF_IN *SW_netCDFIn = &SW_Domain->netCDFInput;
    const Bool *climateVarFlags = NULL;

    int domFileID = SW_Domain->SW_PathInputs.ncDomFileIDs[vNCdom];
    Bool primCRSIsGeo =
        SW_Domain->OutDom.netCDFOutput.primary_crs_is_geographic;
    char *domCoordVarNamesNonSite[4] = {
        SW_Domain->OutDom.netCDFOutput.geo_YAxisName,
        SW_Domain->OutDom.netCDFOutput.geo_XAxisName,
        SW_Domain->OutDom.netCDFOutput.proj_YAxisName,
        SW_Domain->OutDom.netCDFOutput.proj_XAxisName
    };

    TimeInt lastWeathYr = SW_Domain->endyr;

    if (SW_netCDFIn->readInVars[eSW_InWeather][0]) {
        if (SW_WeatherIn->estWeathGenCoeff &&
            SW_WeatherIn->estYrEnd > SW_Domain->endyr) {

            lastWeathYr = SW_WeatherIn->estYrEnd;

            // -1 represents "Inf" or "NA"
            if (SW_netCDFIn->weathStrideInfo[SW_INSTRIDEYR] == -1 &&
                SW_netCDFIn->weathStrideInfo[SW_INSTRIDEEND] == -1) {
                LogError(
                    LogInfo,
                    LOGWARN,
                    "The last year of the weather file is unknown and assumed "
                    "to be %u (last year used to estimate weather generator "
                    "coefficients); please provide a value for 'ncStrideEnd'.",
                    lastWeathYr
                );
            }
        }

        generate_weather_filenames(
            SW_Domain->SW_PathInputs.ncInFiles[eSW_InWeather],
            SW_netCDFIn->weathStrideInfo,
            SW_netCDFIn->inVarInfo[eSW_InWeather],
            SW_Domain->startyr,
            lastWeathYr,
            SW_netCDFIn->readInVars[eSW_InWeather],
            &SW_Domain->SW_PathInputs.ncWeatherInFiles,
            &SW_Domain->SW_PathInputs.ncWeatherInStartEndYrs,
            &SW_Domain->SW_PathInputs.ncNumWeatherInFiles,
            &SW_Domain->SW_PathInputs.weathStartFileIndex,
            LogInfo
        );
        checkReturn(LogInfo->stopRun);
    }

    if (SW_Domain->rank == ROOT_PROC) {
        read_domain_coordinates(
            SW_netCDFIn,
            domCoordVarNamesNonSite,
            SW_Domain->OutDom.netCDFOutput.siteName,
            domFileID,
            SW_Domain->isSimDomDiscrete,
            primCRSIsGeo,
            LogInfo
        );
        if (LogInfo->stopRun) {
            goto checkForFail; /* Exit prematurely due to error */
        }

        determine_indexfile_use(
            SW_netCDFIn,
            &SW_Domain->SW_PathInputs,
            SW_Domain->spatialTol,
            (Bool) (!primCRSIsGeo && !SW_Domain->isSimDomDiscrete),
            LogInfo
        );
        if (LogInfo->stopRun) {
            goto checkForFail; /* Exit prematurely due to error */
        }

        /* Mean monthly shortwave radiation not from nc: all sites use the
           (single) value set from the text input `climate.in` */
        climateVarFlags = SW_netCDFIn->readInVars[eSW_InClimate];

        if (SW_WeatherIn->use_shortWaveRadMonthly &&
            !(climateVarFlags[0] && climateVarFlags[eiv_monthlyShortWaveRad + 1]
            )) {
            LogError(
                LogInfo,
                LOGWARN,
                "Mean monthly shortwave radiation is used, but variable "
                "'shortWaveRad' of input group 'inClimate' is not read from "
                "netCDF; all sites use the values from 'climate.in'."
            );
        }
    }

checkForFail:
    checkReturn(LogInfo->stopRun);

#if defined(SWMPI)
    SW_MPI_Bcast(
        MPI_INT,
        SW_Domain->netCDFInput.useIndexFile,
        SW_NINKEYSNC,
        ROOT_PROC,
        MPI_COMM_WORLD
    );
#endif

    /* Precalculate temperature temporal nc indices */
    if (SW_netCDFIn->readInVars[eSW_InWeather][0]) {
#if defined(SWUDUNITS)
        calc_temporal_weather_indices(
            SW_netCDFIn,
            &SW_Domain->SW_PathInputs,
            SW_Domain->startyr,
            SW_Domain->endyr,
            SW_Domain->SW_ConstInfo.WeatherIn.estYrStart,
            SW_Domain->SW_ConstInfo.WeatherIn.estYrEnd,
            SW_Domain->endend,
            SW_Domain->SW_ConstInfo.WeatherIn.estWeathGenCoeff,
            LogInfo
        );
        checkReturn(LogInfo->stopRun);

        get_weather_flags(SW_netCDFIn, SW_WeatherIn, LogInfo);
        checkReturn(LogInfo->stopRun);
#else
        (void) SW_WeatherIn;

        LogError(
            LogInfo,
            LOGERROR,
            "SWUDUNITS is not enabled, so we cannot calculate temporal "
            "information."
        );
        return;
#endif
    }

    // Daily input flags are final (txt-based or nc-based weather inputs)
    if (SW_Domain->rank == ROOT_PROC) {
        SW_WTH_check_cloudCover_shortWaveRad(SW_WeatherIn, LogInfo);
    }

    get_invar_information(SW_netCDFIn, &SW_Domain->SW_PathInputs, LogInfo);
    checkReturn(LogInfo->stopRun);

#if defined(SWMPI)
    if (SW_Domain->rank == ROOT_PROC) {
#endif

        SW_NCIN_create_indices(SW_Domain, LogInfo);
#if defined(SWMPI)
    }
#endif
    checkReturn(LogInfo->stopRun);

    SW_NCIN_check_input_files(SW_Domain, LogInfo);
}

/**
@brief Identify the first active input file of an input key and the
information needed to read its spatial coordinates

@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
temporal/spatial information for a set of simulation runs
@param[in] k Input key (e.g., weather, `eSW_InWeather`)
@param[out] fIndex Position of the first active input variable of the key
in `inVarInfo[k]` (the index file is at position 0)
@param[out] fileName Name of the first active input file of the key
@param[out] yxVarNames Names of the latitude/y and longitude/x coordinate
variables of the input file
@param[out] yDimName Name of the y-dimension of the input file
@param[out] inPrimCRSIsGeo Specifies if the primary CRS of the input file is
geographic
*/
static void get_first_infile_coord_info(
    SW_DOMAIN *SW_Domain,
    int k,
    int *fIndex,
    char **fileName,
    char *yxVarNames[],
    char **yDimName,
    Bool *inPrimCRSIsGeo
) {
    SW_NETCDF_IN *SW_netCDFIn = &SW_Domain->netCDFInput;
    char **varInfo;

    /* Find the first input file within the key */
    *fIndex = 1;
    while (!SW_netCDFIn->readInVars[k][*fIndex + 1]) {
        (*fIndex)++;
    }

    varInfo = SW_netCDFIn->inVarInfo[k][*fIndex];

    yxVarNames[0] = varInfo[INYAXIS];
    yxVarNames[1] = varInfo[INXAXIS];
    *yDimName = varInfo[INYDIM];

    if (strcmp(*yDimName, "NA") == 0) {
        *yDimName = yxVarNames[0];
    }

    if (k == eSW_InWeather) {
        *fileName =
            SW_Domain->SW_PathInputs
                .ncWeatherInFiles[*fIndex]
                                 [SW_Domain->SW_PathInputs.weathStartFileIndex];
    } else {
        *fileName = SW_Domain->SW_PathInputs.ncInFiles[k][*fIndex];
    }

    *inPrimCRSIsGeo =
        (Bool) (strcmp(varInfo[INGRIDMAPPING], "latitude_longitude") == 0);
}

/**
@brief Select the domain coordinates that are used to compute the indices
of an input file

Indices of an input file with a geographic primary CRS are computed from
the geographic domain coordinates, i.e., latitude/longitude (primary
or auxiliary coordinates of the domain); otherwise, from the projected
domain coordinates, i.e., y/x.

@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
temporal/spatial information for a set of simulation runs
@param[in] inPrimCRSIsGeo Specifies if the primary CRS of the input file is
geographic
@param[out] coordNames Names of the latitude/y and longitude/x domain
coordinate variables
@param[out] coordVals Values of the latitude/y and longitude/x domain
coordinates (NULL if the domain does not provide them)
@param[out] numCoordVals Number of values of each of the two domain
coordinate variables
*/
static void get_index_domain_coords(
    SW_DOMAIN *SW_Domain,
    Bool inPrimCRSIsGeo,
    char *coordNames[],
    const double *coordVals[],
    size_t numCoordVals[]
) {
    SW_NETCDF_IN *SW_netCDFIn = &SW_Domain->netCDFInput;
    SW_NETCDF_OUT *SW_netCDFOut = &SW_Domain->OutDom.netCDFOutput;

    /* Geographic coordinates are 2-D (auxiliary) if the domain is gridded
       and its primary CRS is projected */
    Bool geoCoordsAre2D = (Bool) (!SW_netCDFOut->primary_crs_is_geographic &&
                                  !SW_Domain->isSimDomDiscrete);

    if (inPrimCRSIsGeo) {
        coordNames[0] = SW_netCDFOut->geo_YAxisName;
        coordNames[1] = SW_netCDFOut->geo_XAxisName;
        coordVals[0] = SW_netCDFIn->domYCoordsGeo;
        coordVals[1] = SW_netCDFIn->domXCoordsGeo;

        if (geoCoordsAre2D) {
            numCoordVals[0] = numCoordVals[1] =
                SW_netCDFIn->domYCoordGeoSize * SW_netCDFIn->domXCoordGeoSize;
        } else {
            numCoordVals[0] = SW_netCDFIn->domYCoordGeoSize;
            numCoordVals[1] = SW_netCDFIn->domXCoordGeoSize;
        }
    } else {
        coordNames[0] = SW_netCDFOut->proj_YAxisName;
        coordNames[1] = SW_netCDFOut->proj_XAxisName;
        coordVals[0] = SW_netCDFIn->domYCoordsProj;
        coordVals[1] = SW_netCDFIn->domXCoordsProj;
        numCoordVals[0] = SW_netCDFIn->domYCoordProjSize;
        numCoordVals[1] = SW_netCDFIn->domXCoordProjSize;
    }
}

/**
@brief Check that an existing index file was created for the current
simulation domain

An index file created by SOILWAT2 is a copy of the domain file
(see `SW_NC_create_template()`) with added index variables; thus, it
contains the domain coordinates that were used to compute the indices.
If the domain changed after the index file was created, then the
indices point to wrong sites/grid cells of the input file.

Coordinate values are compared within the spatial tolerance of the domain
(as are the coordinates of input files).
An index file that is not made by SOILWAT2 may lack the domain coordinates;
such a file cannot be checked and is used with a warning.

@param[in] indexFileID Identifier of the open index file
@param[in] indexName Name of the index file (used for messages)
@param[in] coordNames Names of the latitude/y and longitude/x domain
coordinate variables that were used to compute the indices
@param[in] coordVals Values of the latitude/y and longitude/x domain
coordinates (a NULL entry is not checked)
@param[in] numCoordVals Number of values of each of the two domain
coordinate variables
@param[in] spatialTol User-provided tolerance for comparing spatial
coordinates
@param[out] LogInfo Holds information on warnings and errors
*/
static void check_index_domain_coords(
    int indexFileID,
    const char *indexName,
    char *coordNames[],
    const double *coordVals[],
    const size_t numCoordVals[],
    double spatialTol,
    LOG_INFO *LogInfo
) {
    const int numCoordVars = 2;
    const int maxCoordDims = 2;
    int coordNum;
    int varID = -1;
    int nDims = 0;
    int dimIDs[2] = {-1, -1};
    int dimNum;
    size_t dimLen = 0;
    size_t numIndexVals;
    size_t valNum;
    Bool isMatch;
    double *indexVals = NULL;

    for (coordNum = 0; coordNum < numCoordVars; coordNum++) {
        if (isnull(coordVals[coordNum])) {
            continue;
        }

        if (nc_inq_varid(indexFileID, coordNames[coordNum], &varID) !=
            NC_NOERR) {
            LogError(
                LogInfo,
                LOGWARN,
                "Index file '%s' lacks the domain coordinate '%s' and "
                "cannot be checked against the domain.",
                indexName,
                coordNames[coordNum]
            );
            continue;
        }

        /* Number of values of the coordinate variable in the index file */
        isMatch =
            (Bool) (nc_inq_varndims(indexFileID, varID, &nDims) == NC_NOERR &&
                    nDims >= 1 && nDims <= maxCoordDims &&
                    nc_inq_vardimid(indexFileID, varID, dimIDs) == NC_NOERR);

        numIndexVals = 1;
        for (dimNum = 0; isMatch && dimNum < nDims; dimNum++) {
            SW_NC_get_dimlen_from_dimid(
                indexFileID, dimIDs[dimNum], &dimLen, LogInfo
            );
            if (LogInfo->stopRun) {
                return; /* Exit function prematurely due to error */
            }
            numIndexVals *= dimLen;
        }

        isMatch = (Bool) (isMatch && numIndexVals == numCoordVals[coordNum]);

        /* Values of the coordinate variable in the index file */
        if (isMatch) {
            indexVals = (double *) Mem_Malloc(
                sizeof(double) * numIndexVals,
                "check_index_domain_coords",
                LogInfo
            );
            if (LogInfo->stopRun) {
                return; /* Exit function prematurely due to error */
            }

            SW_NC_get_vals(
                indexFileID,
                &varID,
                coordNames[coordNum],
                NULL,
                NULL,
                SW_NC_CONV_TO_DOUBLE,
                indexVals,
                LogInfo
            );

            for (valNum = 0;
                 !LogInfo->stopRun && isMatch && valNum < numIndexVals;
                 valNum++) {
                isMatch = (Bool) EQ_w_tol(
                    indexVals[valNum], coordVals[coordNum][valNum], spatialTol
                );
            }

            free(indexVals);
            indexVals = NULL;

            if (LogInfo->stopRun) {
                return; /* Exit function prematurely due to error */
            }
        }

        if (!isMatch) {
            LogError(
                LogInfo,
                LOGERROR,
                "Index file '%s' is outdated: its domain coordinate '%s' "
                "differs from the domain file. Delete the index file to "
                "recreate it.",
                indexName,
                coordNames[coordNum]
            );
            return; /* Exit function prematurely due to error */
        }
    }
}

/**
@brief Read the values of an index variable of an existing index file

@param[in] indexFileID Identifier of the open index file
@param[in] indexName Name of the index file (used for messages)
@param[in] varName Name of the index variable
@param[in] domSizes Number of sites, or number of rows and columns of the
simulation domain (the index variable must have these dimension lengths,
in this order)
@param[in] nDomDims Number of dimensions of the simulation domain
(1 for sites, 2 for grid cells)
@param[out] indexVals Index values (allocated here, one per site or grid cell)
@param[out] madeBySOILWAT2 Specifies if SOILWAT2 created the index variable
(i.e., its attribute "comment" starts with `INDEX_COMMENT_PREFIX`)
@param[out] customMapping Specifies if the index variable declares a custom
mapping (i.e., its text attribute `INDEX_CUSTOM_MAPPING_ATT` is "yes")
@param[out] LogInfo Holds information on warnings and errors
*/
static void read_index_var(
    int indexFileID,
    const char *indexName,
    const char *varName,
    const size_t domSizes[],
    int nDomDims,
    unsigned int **indexVals,
    Bool *madeBySOILWAT2,
    Bool *customMapping,
    LOG_INFO *LogInfo
) {
    const size_t prefixLen = strlen(INDEX_COMMENT_PREFIX);

    int varID = -1;
    nc_type varType = NC_NAT;
    int nDims = 0;
    int dimIDs[2] = {-1, -1};
    int dimNum;
    const size_t start[2] = {0, 0};
    size_t dimLen = 0;
    size_t nVals = 1;
    size_t attLen = 0;
    nc_type attType = NC_NAT;
    char comment[MAX_FILENAMESIZE] = "\0";
    char customVal[5] = "\0";
    Bool isOK;

    if (nc_inq_varid(indexFileID, varName, &varID) != NC_NOERR) {
        LogError(
            LogInfo,
            LOGERROR,
            "Index file '%s' lacks the index variable '%s'.",
            indexName,
            varName
        );
        return; /* Exit function prematurely due to error */
    }

    /* Index values must be integers (they are read as unsigned int) */
    isOK = (Bool) (nc_inq_vartype(indexFileID, varID, &varType) == NC_NOERR &&
                   (varType == NC_BYTE || varType == NC_UBYTE ||
                    varType == NC_SHORT || varType == NC_USHORT ||
                    varType == NC_INT || varType == NC_UINT ||
                    varType == NC_INT64 || varType == NC_UINT64));

    if (!isOK) {
        LogError(
            LogInfo,
            LOGERROR,
            "The index variable '%s' of index file '%s' must be of an "
            "integer type.",
            varName,
            indexName
        );
        return; /* Exit function prematurely due to error */
    }

    /* Index values must have the dimension lengths of the simulation domain,
       in its order, as they are read later (check before allocating and
       reading) */
    isOK = (Bool) (nc_inq_varndims(indexFileID, varID, &nDims) == NC_NOERR &&
                   nDims == nDomDims &&
                   nc_inq_vardimid(indexFileID, varID, dimIDs) == NC_NOERR);

    for (dimNum = 0; isOK && dimNum < nDims; dimNum++) {
        isOK = (Bool) (nc_inq_dimlen(indexFileID, dimIDs[dimNum], &dimLen) ==
                           NC_NOERR &&
                       dimLen == domSizes[dimNum]);
        nVals *= dimLen;
    }

    if (!isOK) {
        LogError(
            LogInfo,
            LOGERROR,
            "The index variable '%s' of index file '%s' does not have the "
            "dimensions (lengths and order) of the simulation domain.",
            varName,
            indexName
        );
        return; /* Exit function prematurely due to error */
    }

    *indexVals = (unsigned int *) Mem_Malloc(
        sizeof(unsigned int) * nVals, "read_index_var", LogInfo
    );
    if (LogInfo->stopRun) {
        return; /* Exit function prematurely due to error */
    }

    /* Values that unsigned int cannot represent become `NC_FILL_UINT`
       (e.g., negative fill values of inactive sites or grid cells) */
    SW_NC_get_index_vals(
        indexFileID, varName, start, domSizes, nVals, *indexVals, LogInfo
    );
    if (LogInfo->stopRun) {
        return; /* Exit function prematurely due to error */
    }

    *madeBySOILWAT2 =
        (Bool) (nc_inq_attlen(indexFileID, varID, "comment", &attLen) ==
                    NC_NOERR &&
                attLen < MAX_FILENAMESIZE &&
                nc_get_att_text(indexFileID, varID, "comment", comment) ==
                    NC_NOERR);

    if (*madeBySOILWAT2) {
        comment[attLen] = '\0';
        *madeBySOILWAT2 =
            (Bool) (strncmp(comment, INDEX_COMMENT_PREFIX, prefixLen) == 0);
    }

    /* Value "yes" (a trailing null character is accepted) */
    *customMapping =
        (Bool) (nc_inq_att(
                    indexFileID,
                    varID,
                    INDEX_CUSTOM_MAPPING_ATT,
                    &attType,
                    &attLen
                ) == NC_NOERR &&
                attType == NC_CHAR && attLen >= 3 &&
                attLen < sizeof customVal &&
                nc_get_att_text(
                    indexFileID, varID, INDEX_CUSTOM_MAPPING_ATT, customVal
                ) == NC_NOERR);

    if (*customMapping) {
        customVal[attLen] = '\0';
        *customMapping = (Bool) (strcmp(customVal, "yes") == 0);
    }
}

/**
@brief Check the index values of an existing index file against the
simulation domain and the input file

Index values of active sites or grid cells must lie within the input, and
the input site or grid cell that they point to must match the site or grid
cell of the simulation domain (see `SW_DATA_isMatch()`); values of inactive
(masked) sites or grid cells are not checked. The check accepts the values
that SOILWAT2 creates; for a 2-D (curvilinear) geographic grid, it may also
accept a neighboring cell of a point near a cell corner.
A mismatch is an error, e.g., for an index file that SOILWAT2 created
(by an earlier version, or for a changed domain or input file), or for an
index file that a user provided with an unintended mapping; it is a warning
only if the index variables declare a custom mapping (text attribute
`INDEX_CUSTOM_MAPPING_ATT` with value "yes").

@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
temporal/spatial information for a set of simulation runs
@param[in] k Input key (e.g., weather, `eSW_InWeather`)
@param[in] isActive Specifies for each site or grid cell of the domain if it
is active (see `get_domain_active_points()`)
@param[in] indexFileID Identifier of the open index file
@param[in] indexName Name of the index file (used for messages)
@param[out] LogInfo Holds information on warnings and errors
*/
static void check_index_values(
    SW_DOMAIN *SW_Domain,
    int k,
    const Bool *isActive,
    int indexFileID,
    const char *indexName,
    LOG_INFO *LogInfo
) {
    SW_NETCDF_IN *SW_netCDFIn = &SW_Domain->netCDFInput;
    const int numCoordVars = 2;

    int fIndex;
    char *fileName;
    char *yxVarNames[2];
    char *yDimName;
    Bool inPrimCRSIsGeo;
    Bool isInDomDiscrete;
    const char *indexVarNames[2] = {"y_index", "x_index"};
    int numIndexVars;
    int varNum;
    Bool madeBySOILWAT2 = swFALSE;
    Bool varMadeBySOILWAT2 = swFALSE;
    Bool customMapping = swFALSE;
    Bool varCustomMapping = swFALSE;
    const char *provenance;
    const char *hint;

    const double *domYCoords;
    const double *domXCoords;
    size_t domSizes[2];
    Bool domCoordsAre2D;
    size_t nPoints;
    size_t point;

    unsigned int *indexVals[2] = {NULL, NULL};
    unsigned int indices[2] = {0, 0};
    double queryCoords[2] = {0., 0.};
    double firstMismatch[2] = {0., 0.};
    size_t nOutside = 0;
    size_t nMismatch = 0;

    int ncFileID = -1;
    size_t ySize = 0UL;
    size_t xSize = 0UL;
    size_t *dimSizes[] = {&ySize, &xSize};
    Bool has2DCoordVars = swFALSE;
    double *inputYVals = NULL;
    double *inputXVals = NULL;
    double **freeArr[] = {&inputYVals, &inputXVals};
    SW_KD_TREE tree;
    Bool hasTree = swFALSE;

    get_first_infile_coord_info(
        SW_Domain, k, &fIndex, &fileName, yxVarNames, &yDimName, &inPrimCRSIsGeo
    );

    isInDomDiscrete =
        (Bool) (strcmp(SW_netCDFIn->inVarInfo[k][fIndex][INDOMTYPE], "s") == 0);
    if (isInDomDiscrete) {
        indexVarNames[0] = "site_index";
    }
    numIndexVars = (isInDomDiscrete) ? 1 : 2;

    get_index_domain_points(
        SW_Domain,
        inPrimCRSIsGeo,
        &domYCoords,
        &domXCoords,
        domSizes,
        &domCoordsAre2D,
        LogInfo
    );
    if (LogInfo->stopRun) {
        return; /* Exit function prematurely due to error */
    }

    nPoints =
        (SW_Domain->isSimDomDiscrete) ? domSizes[0] : domSizes[0] * domSizes[1];

    for (varNum = 0; varNum < numIndexVars; varNum++) {
        read_index_var(
            indexFileID,
            indexName,
            indexVarNames[varNum],
            domSizes,
            (SW_Domain->isSimDomDiscrete) ? 1 : 2,
            &indexVals[varNum],
            &varMadeBySOILWAT2,
            &varCustomMapping,
            LogInfo
        );
        if (LogInfo->stopRun || isnull(indexVals[varNum])) {
            goto freeMem; /* Exit function prematurely due to error */
        }

        madeBySOILWAT2 = (Bool) (madeBySOILWAT2 || varMadeBySOILWAT2);
        customMapping = (Bool) (customMapping || varCustomMapping);
    }

    get_input_coordinates(
        SW_netCDFIn,
        &ncFileID,
        fileName,
        dimSizes,
        &has2DCoordVars,
        k,
        SW_Domain->spatialTol,
        &inputYVals,
        &inputXVals,
        yxVarNames,
        yDimName,
        swFALSE,
        inPrimCRSIsGeo,
        domCoordsAre2D,
        LogInfo
    );
    if (LogInfo->stopRun) {
        goto freeMem; /* Exit function prematurely due to error */
    }

    SW_DATA_create_tree(
        &tree,
        inputYVals,
        inputXVals,
        ySize,
        xSize,
        isInDomDiscrete,
        has2DCoordVars,
        inPrimCRSIsGeo,
        SW_Domain->spatialTol,
        SW_netCDFIn->projCoordConvs[k],
        swFALSE,
        LogInfo
    );
    hasTree = swTRUE;
    if (LogInfo->stopRun) {
        goto freeMem; /* Exit function prematurely due to error */
    }

    for (point = 0; point < nPoints; point++) {
        if (!isActive[point]) {
            continue;
        }

        indices[0] = indexVals[0][point];
        indices[1] = (isInDomDiscrete) ? 0 : indexVals[1][point];

        if (indices[0] >= tree.ySize ||
            (!isInDomDiscrete && indices[1] >= tree.xSize)) {
            nOutside++;
            continue;
        }

        get_domain_point(
            domYCoords,
            domXCoords,
            domSizes,
            SW_Domain->isSimDomDiscrete,
            domCoordsAre2D,
            point,
            queryCoords
        );

        if (!SW_DATA_isMatch(&tree, indices, queryCoords)) {
            if (nMismatch == 0) {
                firstMismatch[0] = queryCoords[0];
                firstMismatch[1] = queryCoords[1];
            }
            nMismatch++;
        }
    }

    if (nOutside > 0) {
        LogError(
            LogInfo,
            LOGERROR,
            "Index file '%s' is invalid: %zu of %zu index values lie outside "
            "the input (e.g., fill values).",
            indexName,
            nOutside,
            nPoints
        );
    } else if (nMismatch > 0) {
        if (customMapping) {
            provenance = " (custom mapping)";
            hint = "";
        } else if (madeBySOILWAT2) {
            provenance = " is outdated";
            hint = " Delete the index file to recreate it.";
        } else {
            provenance = " (not created by SOILWAT2)";
            hint = " Set attribute '" INDEX_CUSTOM_MAPPING_ATT
                   "' to \"yes\" if intended.";
        }

        LogError(
            LogInfo,
            (customMapping) ? LOGWARN : LOGERROR,
            "Index file '%s'%s: %zu of %zu sites/grid cells (e.g., [%f, %f]) "
            "do not match their input site/cell.%s",
            indexName,
            provenance,
            nMismatch,
            nPoints,
            firstMismatch[0],
            firstMismatch[1],
            hint
        );
    }

freeMem:
    if (hasTree) {
        SW_DATA_destroyTree(&tree);
    }

    free(indexVals[0]);
    free(indexVals[1]);
    free_tempcoords_close_files(freeArr, numCoordVars);

    if (ncFileID > -1) {
        nc_close(ncFileID);
    }
}

/**
@brief Check that an existing index file matches the current simulation
domain and input file

Checks the domain coordinates of the index file
(see `check_index_domain_coords()`) and its index values
(see `check_index_values()`).

@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
temporal/spatial information for a set of simulation runs
@param[in] k Input key (e.g., weather, `eSW_InWeather`)
@param[in] isActive Specifies for each site or grid cell of the domain if it
is active (see `get_domain_active_points()`)
@param[in] indexName Name of the existing index file
@param[out] LogInfo Holds information on warnings and errors
*/
static void check_existing_index_file(
    SW_DOMAIN *SW_Domain,
    int k,
    const Bool *isActive,
    char *indexName,
    LOG_INFO *LogInfo
) {
    int fIndex;
    int indexFileID = -1;
    char *fileName;
    char *yxVarNames[2];
    char *yDimName;
    Bool inPrimCRSIsGeo;
    char *domCoordNames[2];
    const double *domCoordVals[2];
    size_t numDomCoordVals[2];

    get_first_infile_coord_info(
        SW_Domain, k, &fIndex, &fileName, yxVarNames, &yDimName, &inPrimCRSIsGeo
    );

    get_index_domain_coords(
        SW_Domain, inPrimCRSIsGeo, domCoordNames, domCoordVals, numDomCoordVals
    );

    SW_NC_open(indexName, NC_NOWRITE, &indexFileID, LogInfo);
    if (LogInfo->stopRun) {
        return; /* Exit function prematurely due to error */
    }

    check_index_domain_coords(
        indexFileID,
        indexName,
        domCoordNames,
        domCoordVals,
        numDomCoordVals,
        SW_Domain->spatialTol,
        LogInfo
    );

    if (!LogInfo->stopRun) {
        check_index_values(
            SW_Domain, k, isActive, indexFileID, indexName, LogInfo
        );
    }

    nc_close(indexFileID);
}

/**
@brief Create index files as an interface between the domain that
the program uses and the domain provided in input netCDFs

@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
temporal/spatial information for a set of simulation runs
@param[out] LogInfo Holds information on warnings and errors
*/
void SW_NCIN_create_indices(SW_DOMAIN *SW_Domain, LOG_INFO *LogInfo) {
    SW_NETCDF_IN *SW_netCDFIn = &SW_Domain->netCDFInput;

    int k;
    int varIDs[2];
    char indexDir[MAX_FILENAMESIZE] = {'\0'};
    char *indexName = NULL;
    char *fileName;
    int dimIDs[2][2] = {{0}}; /* Up to two dims for two variables */
    Bool isInDomDiscrete = swFALSE;
    char *domYName = SW_Domain->OutDom.netCDFOutput.geo_YAxisName;
    char *domXName = SW_Domain->OutDom.netCDFOutput.geo_XAxisName;
    char *indexVarNames[2] = {NULL, NULL};
    char *yDimName;
    const int numAtts = 4;
    Bool inPrimCRSIsGeo;

    size_t ySize = 0UL;
    size_t xSize = 0UL;
    size_t *dimSizes[] = {&ySize, &xSize};

    int fIndex;
    int templateID = -1;
    char *tmpIndexName = NULL;
    int ncFileID = -1;
    char *frequency = (char *) "fx";
    const char *domFile =
        SW_Domain->SW_PathInputs.ncInFiles[eSW_InDomain][vNCdom];
    char *domVarName =
        SW_Domain->netCDFInput.inVarInfo[eSW_InDomain][0][INNCVARNAME];
    int indexVarNDims = 0;
    int numVarsToWrite = 0;
    Bool has2DCoordVars;

    char *yxVarNames[2];
    double *inputYVals = NULL;
    double *inputXVals = NULL;
    const double *useDomYVals;
    const double *useDomXVals;
    size_t domSizes[2];
    Bool domCoordsAre2D;

    double **freeArr[] = {&inputYVals, &inputXVals};
    const int numCoordVars = 2;

    char ***varInfo = NULL;
    Bool *isActive = NULL;

    /* If SWMPI is not enabled, then this is not used in
       `SW_NC_create_template()`; do not open index files for parallel
       access, only one rank should set these up */
    const Bool openInPar = swFALSE;

#if defined(SOILWAT)
    if (LogInfo->printProgressMsg) {
        SW_MSG_ROOT("is creating any necessary index files ...", 0);
    }
#endif

    ForEachNCInKey(k) {
        if (SW_netCDFIn->readInVars[k][0] && SW_netCDFIn->useIndexFile[k]) {
            indexVarNames[0] = indexVarNames[1] = NULL;
            has2DCoordVars = swFALSE;
            varIDs[0] = varIDs[1] = -1;

            indexName = SW_Domain->SW_PathInputs.ncInFiles[k][0];

            if (isnull(isActive)) {
                get_domain_active_points(SW_Domain, &isActive, LogInfo);
                if (LogInfo->stopRun) {
                    goto freeMem;
                }
            }

            if (FileExists(indexName)) {
                /* Reuse the index file if it matches the domain */
                check_existing_index_file(
                    SW_Domain, k, isActive, indexName, LogInfo
                );
                if (LogInfo->stopRun) {
                    goto freeMem;
                }
            } else {
                get_first_infile_coord_info(
                    SW_Domain,
                    k,
                    &fIndex,
                    &fileName,
                    yxVarNames,
                    &yDimName,
                    &inPrimCRSIsGeo
                );

                varInfo = SW_netCDFIn->inVarInfo[k];

                get_index_domain_points(
                    SW_Domain,
                    inPrimCRSIsGeo,
                    &useDomYVals,
                    &useDomXVals,
                    domSizes,
                    &domCoordsAre2D,
                    LogInfo
                );
                if (LogInfo->stopRun) {
                    goto freeMem;
                }

                DirName(fileName, indexDir, LogInfo);
                if (LogInfo->stopRun) {
                    goto freeMem;
                }

                if (!DirExists(indexDir)) {
                    MkDir(indexDir, LogInfo);
                    if (LogInfo->stopRun) {
                        goto freeMem;
                    }
                }

                SW_NC_open(fileName, NC_NOWRITE, &ncFileID, LogInfo);
                if (LogInfo->stopRun) {
                    goto freeMem;
                }

                /* Create the index file under a temporary name and rename it
                   when complete: a kill, a crash, or a full disk does not
                   leave an incomplete index file under the final name;
                   a temporary file left by an earlier killed run is
                   overwritten */
                tmpIndexName = SW_NC_tmp_name(indexName, LogInfo);
                if (LogInfo->stopRun) {
                    goto freeMem;
                }

                SW_NC_create_template(
                    SW_Domain->isSimDomDiscrete,
                    domFile,
                    tmpIndexName,
                    &templateID,
                    swTRUE,
                    frequency,
                    openInPar,
                    LogInfo
                );
                if (LogInfo->stopRun) {
                    goto freeMem;
                }

                isInDomDiscrete =
                    (Bool) (strcmp(varInfo[fIndex][INDOMTYPE], "s") == 0);

                get_index_vars_info(
                    ncFileID,
                    &indexVarNDims,
                    templateID,
                    domYName,
                    domXName,
                    dimIDs,
                    isInDomDiscrete,
                    varInfo[fIndex][INSITENAME],
                    indexVarNames,
                    domVarName,
                    &numVarsToWrite,
                    LogInfo
                );
                if (LogInfo->stopRun) {
                    goto freeMem;
                }

                create_index_vars(
                    varIDs,
                    numVarsToWrite,
                    indexVarNames,
                    dimIDs,
                    templateID,
                    indexVarNDims,
                    SW_Domain->OutDom.netCDFOutput.deflateLevel,
                    isInDomDiscrete,
                    numAtts,
                    k,
                    indexName,
                    domYName,
                    domXName,
                    LogInfo
                );
                if (LogInfo->stopRun) {
                    goto freeMem;
                }

                get_input_coordinates(
                    SW_netCDFIn,
                    &ncFileID,
                    NULL,
                    dimSizes,
                    &has2DCoordVars,
                    k,
                    SW_Domain->spatialTol,
                    &inputYVals,
                    &inputXVals,
                    yxVarNames,
                    yDimName,
                    swFALSE,
                    inPrimCRSIsGeo,
                    domCoordsAre2D,
                    LogInfo
                );
                if (LogInfo->stopRun) {
                    goto freeMem;
                }

                nc_close(ncFileID);
                ncFileID = -1;

                /* Create and query the KD-tree then write to the index file */
                nc_enddef(templateID);

                write_indices(
                    useDomYVals,
                    useDomXVals,
                    domSizes,
                    domCoordsAre2D,
                    isActive,
                    inputYVals,
                    inputXVals,
                    isInDomDiscrete,
                    SW_Domain->isSimDomDiscrete,
                    inPrimCRSIsGeo,
                    varIDs,
                    templateID,
                    indexVarNames,
                    indexName,
                    dimSizes,
                    has2DCoordVars,
                    SW_Domain->spatialTol,
                    SW_netCDFIn->projCoordConvs[k],
                    LogInfo
                );

                SW_NC_close_new_file(&templateID, indexName, LogInfo);
                SW_NC_commit_tmp(tmpIndexName, indexName, LogInfo);
                free(tmpIndexName);
                tmpIndexName = NULL;

                if (LogInfo->stopRun) {
                    goto freeMem;
                }

                free_tempcoords_close_files(freeArr, numCoordVars);
            }
        }
    }

freeMem:
    free_tempcoords_close_files(freeArr, numCoordVars);
    free(isActive);

    if (ncFileID > -1) {
        nc_close(ncFileID);
    }

    // Only after an error: remove an incomplete temporary index file
    if (templateID > -1) {
        nc_close(templateID);
    }

    if (!isnull(tmpIndexName)) {
        (void) remove(tmpIndexName);
        free(tmpIndexName);
    }
}

/**
@brief Allocate temporary storage for values when reading in netCDF inputs
using the theoretically most amount of values we could read in at once

@param[in] allocate A flag specifying if the arrays should be allocated
(swTRUE) or deallocated (swFALSE)
@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
temporal/spatial information for a set of simulation runs
@param[out] tempVals Pointer to be allocated for temporary storage for inputs
@param[out] newSoils A temporary list of SW_SOIL_RUN_INPUTS instances to
store input values
@param[out] LogInfo The main LOG_INFO instance for the program
*/
void SW_NCIN_handle_temp_inputs(
    Bool allocate,
    SW_DOMAIN *SW_Domain,
    double **tempVals,
    SW_SOIL_RUN_INPUTS **newSoils,
    LOG_INFO *LogInfo
) {
    char ***soilInfo = SW_Domain->netCDFInput.inVarInfo[eSW_InSoil];

    // Specifies the number of flags set in "enabledVars" that do not
    // only have spatial dimensions
    const int nVarCatsNonSpatial = 4;
    const int weatherVarCat = 0;

    const Bool weathEnabled =
        SW_Domain->netCDFInput.readInVars[eSW_InWeather][0];
    const Bool soilsEnabled = SW_Domain->netCDFInput.readInVars[eSW_InSoil][0];
    const Bool climateEnabled =
        SW_Domain->netCDFInput.readInVars[eSW_InClimate][0];
    const Bool vegEnabled = SW_Domain->netCDFInput.readInVars[eSW_InVeg][0];
    const Bool trc1Enabled =
        SW_Domain->netCDFInput.readInVars[eSW_InSoil][eiv_transpCoeff[0] + 1];
    const Bool trc2Enabled =
        SW_Domain->netCDFInput.readInVars[eSW_InSoil][eiv_transpCoeff[1] + 1];
    const Bool trc3Enabled =
        SW_Domain->netCDFInput.readInVars[eSW_InSoil][eiv_transpCoeff[2] + 1];
    const Bool trc4Enabled =
        SW_Domain->netCDFInput.readInVars[eSW_InSoil][eiv_transpCoeff[3] + 1];
    const Bool trc5Enabled =
        SW_Domain->netCDFInput.readInVars[eSW_InSoil][eiv_transpCoeff[4] + 1];
    const Bool trc6Enabled =
        SW_Domain->netCDFInput.readInVars[eSW_InSoil][eiv_transpCoeff[5] + 1];
    const Bool transpCoeffHasPFT =
        (Bool) (soilsEnabled &&
                ((trc1Enabled &&
                  strcmp(soilInfo[eiv_transpCoeff[0]][INZAXIS], "NA") != 0) ||
                 (trc2Enabled &&
                  strcmp(soilInfo[eiv_transpCoeff[1]][INZAXIS], "NA") != 0) ||
                 (trc3Enabled &&
                  strcmp(soilInfo[eiv_transpCoeff[2]][INZAXIS], "NA") != 0) ||
                 (trc4Enabled &&
                  strcmp(soilInfo[eiv_transpCoeff[3]][INZAXIS], "NA") != 0) ||
                 (trc5Enabled &&
                  strcmp(soilInfo[eiv_transpCoeff[4]][INZAXIS], "NA") != 0) ||
                 (trc6Enabled &&
                  strcmp(soilInfo[eiv_transpCoeff[5]][INZAXIS], "NA") != 0)));

    const Bool enabledVars[] = {
        /* Variable(s) that can contain time dimension (MAX_DAYS) */
        weathEnabled,

        /* Variable(s) that can contain a vertical dimension */
        soilsEnabled,

        /* Variable(s) that can contain time dimension (MAX_MONTHS) */
        climateEnabled,

        /* Variable(s) that can contain PFT dimension */
        (Bool) (vegEnabled || soilsEnabled)
    };
    const IntU varExtraDimSize[] = {
        /* Weather */
        MAX_DAYS,

        /* Soils */
        SW_Domain->nMaxSoilLayers,

        /* Climate */
        MAX_MONTHS,

        /* Vegetation and/or soilsEnabled */
        transpCoeffHasPFT ? SW_Domain->nMaxSoilLayers * NVEGTYPES : NVEGTYPES
    };

    int inKey;
    size_t nElem = 1;
    int varCat;
    size_t maxSites = 1;
    size_t numSites;
    Bool isSimDomDiscrete;
    size_t *countHelp;

    if (allocate) {
        ForEachNCInKey(inKey) {
            if (SW_Domain->netCDFInput.readInVars[inKey][0]) {
                countHelp = SW_Domain->domCounts[inKey];
                isSimDomDiscrete =
                    SW_Domain->netCDFInput.isInDomDiscrete[inKey];
                numSites = isSimDomDiscrete ? countHelp[0] :
                                              countHelp[0] * countHelp[1];

                if (numSites > maxSites) {
                    maxSites = numSites;
                }
            }
        }

        for (varCat = 0; varCat < nVarCatsNonSpatial; varCat++) {
            if (enabledVars[varCat]) {
                nElem = (varExtraDimSize[varCat] > nElem) ?
                            varExtraDimSize[varCat] :
                            nElem;

                if (varCat == weatherVarCat) {
                    // This is the largest calculation we will have
                    break;
                }
            }
        }

        nElem *= maxSites;

        *tempVals = (double *) Mem_Calloc(
            nElem, sizeof(double), "SW_NCIN_handle_temp_inputs", LogInfo
        );
        checkReturn(LogInfo->stopRun);

        if (!SW_Domain->hasConsistentSoilLayerDepths) {
            *newSoils = (SW_SOIL_RUN_INPUTS *) Mem_Malloc(
                sizeof(SW_SOIL_RUN_INPUTS) * SW_Domain->nActiveSuidsProc,
                "SW_NCIN_handle_temp_inputs",
                LogInfo
            );
        }
    } else {
        if (!isnull(*tempVals)) {
            free((void *) *tempVals);
        }

        if (!isnull(*newSoils)) {
            free((void *) *newSoils);
        }
    }
}

/**
@brief Create a cache file for intermediate values if the program were
to get stopped prematurely

@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
temporal/spatial information for a set of simulation runs
@param[in] sw_template Template SW_RUN for the function to use as a
reference for local versions of SW_RUN
@param[out] main_LogInfo The main LOG_INFO instance for the program
*/
void SW_NCIN_create_cache_file(
    SW_DOMAIN *SW_Domain, SW_RUN *sw_template, LOG_INFO *main_LogInfo
) {
    Bool primCRSIsGeo =
        SW_Domain->OutDom.netCDFOutput.primary_crs_is_geographic;
    char *readinGeoYName = SW_Domain->OutDom.netCDFOutput.geo_YAxisName;
    char *readinGeoXName = SW_Domain->OutDom.netCDFOutput.geo_XAxisName;
    char *readinProjYName = SW_Domain->OutDom.netCDFOutput.proj_YAxisName;
    char *readinProjXName = SW_Domain->OutDom.netCDFOutput.proj_XAxisName;
    char *siteName = SW_Domain->OutDom.netCDFOutput.siteName;

    char progTimeDate[MAX_FILENAMESIZE] = "\0";

    const Bool simDomDiscrete = SW_Domain->isSimDomDiscrete;
    const IntU vegEstabCount = sw_template->VegEstabIn.count;
    const char *freq = "fx";
    const Bool isInput = swTRUE;
    const Bool parOpen = swFALSE;
    const char *domFile =
        SW_Domain->SW_PathInputs.ncInFiles[eSW_InDomain][vNCdom];
    const int vegProdSimCat = 5;
    const Bool dynVegProd =
        (Bool) (SW_Domain->SW_ConstInfo.VegProdIn.veg_method ==
                VEG_METHOD_DYN_EST);
    const Bool maxDepthTemp =
        (Bool) (sw_template->SiteIn->methodMaxDepthSoilTemperature == 1);
    const int vegEstabAccu = nCacheCategories - 2;
    const int vegEstabOagg = nCacheCategories - 1;
    const int progDayCat = 0;
    const int numprogTimeAtts = 3;
    const int progTimeNumDims = 0;
    const char *timeAttNames[] = {"long_name", "units", "calendar"};
    const char *timeAttVals[] = {
        "next day of simulation to run", progTimeDate, "standard"
    };

    TimeInt days_in_month[MAX_MONTHS];
    TimeInt cum_days_in_month[MAX_MONTHS];
    TimeInt month = 0;
    TimeInt doy = SW_Domain->firstSimDoy;

    IntU cacheVersion = CACHE_VERSION;

    int cacheDimIDs[] = {-1, -1, -1, -1, -1, -1, -1};
    int dim;
    int category;
    int nVars;
    int var;
    size_t dimSize;
    int ysDimID;
    int xDimID;
    const char *YDimName = (primCRSIsGeo) ? readinGeoYName : readinProjYName;
    const char *XDimName = (primCRSIsGeo) ? readinGeoXName : readinProjXName;
    Bool handleCat;
    Bool progDayVar;
    TimeInt startDay = 0; // base0
    size_t *nullStartCount = NULL;

    char cacheDir[MAX_FILENAMESIZE] = "\0";
    const char *cacheName = SW_Domain->SW_PathInputs.txtInFiles[eNCCache];

    int varDimIDs[MAX_NUM_DIMS] = {0};
    size_t varChunks[MAX_NUM_DIMS] = {0};
    const int startDimIdx = simDomDiscrete ? 1 : 2;
    int dimIdx = 0;
    int dimID;
    int localDimIdx;
    int globalDimIdx;
    int att;
    int cacheFileID = -1;
    char *tmpCacheName = NULL;

    int varID = -1;

    char *cacheFileName = SW_Domain->SW_PathInputs.txtInFiles[eNCCache];

    /* Deflate level 1: the cache variables have fixed maximum sizes (e.g.,
       MAX_LAYERS, MAX_NSPECIES) and cover inactive sites (fill values), which
       compress well; the size of the cache file largely determines how long
       caching takes at the end of a stopped run */
    const int deflateLevel = 1;

    if (FileExists(cacheFileName)) {
        /* Backup check: SW_DOM_SimSet() checks the version before it
           reads from the cache file */
        SW_NCIN_validate_cache_version(cacheFileName, main_LogInfo);

        return;
    }

#if defined(SOILWAT)
    if (main_LogInfo->printProgressMsg) {
        SW_MSG_ROOT("is creating a cache file ...", ROOT_PROC);
    }
#endif

    Time_init_model(days_in_month);
    Time_new_year(SW_Domain->startyr, days_in_month, cum_days_in_month);

    while (month < MAX_MONTHS && doy > days_in_month[month]) {
        doy -= days_in_month[month];
        month++;
    }

    // Fill progress time variable with start date
    (void) snprintf(
        progTimeDate,
        MAX_FILENAMESIZE,
        "days since %4u-%02u-%02u 00:00:00",
        SW_Domain->startyr,
        month + 1,
        doy
    );

    varChunks[0] = SW_Domain->spaceChunk[0];
    varChunks[1] = simDomDiscrete ? 0 : SW_Domain->spaceChunk[1];

    DirName(cacheName, cacheDir, main_LogInfo);
    if (main_LogInfo->stopRun) {
        return;
    }

    if (!DirExists(cacheDir)) {
        MkDir(cacheDir, main_LogInfo);
        if (main_LogInfo->stopRun) {
            return;
        }
    }

    /* Create the cache file under a temporary name and rename it when
       complete: a kill, a crash, or a full disk does not leave an incomplete
       cache file under the final name; a temporary file left by an earlier
       killed run is overwritten */
    tmpCacheName = SW_NC_tmp_name(cacheFileName, main_LogInfo);
    if (main_LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }

    SW_NC_create_template(
        SW_Domain->isSimDomDiscrete,
        domFile,
        tmpCacheName,
        &cacheFileID,
        isInput,
        freq,
        parOpen,
        main_LogInfo
    );
    if (main_LogInfo->stopRun) {
        goto closeFile;
    }

    if (nc_del_att(cacheFileID, NC_GLOBAL, "Conventions") != NC_NOERR) {
        LogError(
            main_LogInfo,
            LOGERROR,
            "Could not delete 'Conventions' attribute from cache file."
        );
        goto closeFile;
    }

    if (nc_put_att_uint(
            cacheFileID,
            NC_GLOBAL,
            CACHE_VERSION_NAME,
            NC_UINT,
            1,
            &cacheVersion
        ) != NC_NOERR) {
        LogError(
            main_LogInfo,
            LOGERROR,
            "Could not write '%s' attribute to cache file.",
            CACHE_VERSION_NAME
        );
        goto closeFile;
    }

    SW_NC_get_dim_identifier(
        cacheFileID,
        simDomDiscrete ? siteName : YDimName,
        &ysDimID,
        main_LogInfo
    );
    if (main_LogInfo->stopRun) {
        goto closeFile;
    }

    if (!simDomDiscrete) {
        SW_NC_get_dim_identifier(cacheFileID, XDimName, &xDimID, main_LogInfo);
        if (main_LogInfo->stopRun) {
            goto closeFile;
        }
    }

    varDimIDs[dimIdx] = ysDimID;
    dimIdx++;

    if (!simDomDiscrete) {
        varDimIDs[dimIdx] = xDimID;
        dimIdx++;
    }

    for (dim = 0; dim < nCacheDims; dim++) {
        dimSize = cacheDimSizes[dim];
        if (cacheDimSizes[dim] == 0) {
            dimSize =
                (dim == eiv_long_dyn) ?
                    n_cache_dyn_years(
                        SW_Domain->SW_ConstInfo.VegProdIn.nYearsDynamicLong
                    ) :
                    vegEstabCount;
        }

        if (dim != eiv_vegestab_count || sw_template->VegEstabIn.use) {
            SW_NC_create_netCDF_dim(
                cacheDimNames[dim],
                dimSize,
                &cacheFileID,
                &cacheDimIDs[dim],
                main_LogInfo
            );
            if (main_LogInfo->stopRun) {
                goto closeFile;
            }
        }
    }

    for (category = 0; category < nCacheCategories; category++) {
        progDayVar = (Bool) (category == progDayCat);
        handleCat =
            (Bool) (category != vegProdSimCat && category != vegEstabAccu &&
                    category != vegEstabOagg);
        handleCat = (Bool) (handleCat || (category == vegProdSimCat &&
                                          (dynVegProd || maxDepthTemp)));
        handleCat =
            (Bool) (handleCat ||
                    ((category == vegEstabAccu || category == vegEstabOagg) &&
                     sw_template->VegEstabIn.use));

        nVars = nCacheVarsInCats[category];
        for (var = 0; var < nVars && handleCat; var++) {
            if (category == vegProdSimCat &&
                !cache_vegprodsim_var_selected(
                    cacheVarNames[category][var], dynVegProd, maxDepthTemp
                )) {
                continue;
            }

            dimIdx = startDimIdx;
            globalDimIdx = 0;

            if (!progDayVar) {
                varDimIDs[0] = ysDimID;
                if (!simDomDiscrete) {
                    varDimIDs[1] = xDimID;
                }

                while (cacheVarDims[category][var][globalDimIdx] > -1) {
                    localDimIdx = cacheVarDims[category][var][globalDimIdx];
                    dimID = cacheDimIDs[localDimIdx];
                    varDimIDs[dimIdx] = dimID;

                    varChunks[dimIdx] = cacheDimSizes[localDimIdx];

                    globalDimIdx++;
                    dimIdx++;
                }
            }

            SW_NC_create_netCDF_var(
                &varID,
                cacheVarNames[category][var],
                varDimIDs,
                &cacheFileID,
                cacheVarTypes[category][var],
                (progDayVar) ? progTimeNumDims : globalDimIdx + startDimIdx,
                (progDayVar) ? NULL : varChunks,
                deflateLevel,
                main_LogInfo
            );
            if (main_LogInfo->stopRun) {
                goto closeFile;
            }

            if (progDayVar) {
                for (att = 0; att < numprogTimeAtts; att++) {
                    SW_NC_write_string_att(
                        timeAttNames[att],
                        timeAttVals[att],
                        varID,
                        cacheFileID,
                        main_LogInfo
                    );
                    if (main_LogInfo->stopRun) {
                        goto closeFile;
                    }
                }

                nc_enddef(cacheFileID);

                SW_NC_write_vals(
                    &varID,
                    cacheFileID,
                    cacheVarNames[category][var],
                    &startDay,
                    nullStartCount,
                    nullStartCount,
                    main_LogInfo
                );
                if (main_LogInfo->stopRun) {
                    goto closeFile;
                }

                nc_redef(cacheFileID);
            }
        }
    }

    /** Previous/current run information to compare to next run if necessary */
    for (var = 0; var < nSetCacheVars; var++) {
        SW_NC_create_netCDF_var(
            &varID,
            cacheSetVarNames[var],
            NULL, // no dimensions
            &cacheFileID,
            cacheSetVarTypes[var],
            0,    // no dimensions
            NULL, // no chunks
            deflateLevel,
            main_LogInfo
        );
        if (main_LogInfo->stopRun) {
            goto closeFile;
        }
    }

    write_settings_to_cache(SW_Domain, cacheFileID, 0, main_LogInfo);

closeFile:
    SW_NC_close_new_file(&cacheFileID, cacheFileName, main_LogInfo);
    SW_NC_commit_tmp(tmpCacheName, cacheFileName, main_LogInfo);
    free(tmpCacheName);
}

/**
@brief Write data to cache files for storage in between program runs

This function chooses a more memory-efficent tradeoff with time in the
approach to the resetting of values. Instead of allocating, say, an array
for each combination of dimensions (i.e., different max sizes), one
maximum-length array is created for integer, double, and unsigned integer
values at the cost of having to reset values within said arrays for each read.
To make it more time-efficent, `reset_temp_vals()` will only reset
inactive sites within the arrays to fill values, where the values controlled
by active sites are guarenteed to be overwritten.

A stop request (see SW_CTL_stop_requested()) ends the reading early, between
variables, without an error: the values of the simulation runs are then
incomplete, and the caller must not simulate a day with them (the next call of
SW_CTL_stop_requested() returns swTRUE as well).

Writing goes to a copy of the cache file (name with suffix `.tmp`), which
replaces the cache file with `rename()` only after all variables have been
written and the copy has been closed. A kill during the write (SIGKILL after
a too-short grace period, crash, full disk) therefore leaves the cache file
of the previous complete write; a leftover temporary file is overwritten by
the next write. The write needs disk space for the second copy of the file.

@param[in] read Specifies if the function is to read inputs (swTRUE) or write
cache values to file (swFALSE)
@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
temporal/spatial information for a set of simulation runs
@param[in] sw_template Template SW_RUN for the function to use as a
reference for local versions of SW_RUN
@param[in] SW_Runs A list of SW_RUN instances of size "nActiveSites" that
will be used for holding all information for the simulation
@param[in] siteLogs A list of LOG_INFO of size [n active sites] that will
be returned with any site-specific errors/warnings
@param[out] main_LogInfo The main LOG_INFO instance for the program
*/
void SW_NCIN_handle_cache_vals(
    Bool read,
    SW_DOMAIN *SW_Domain,
    SW_RUN *sw_template,
    SW_RUN *SW_Runs,
    LOG_INFO *siteLogs,
    LOG_INFO *main_LogInfo
) {
    const int progDayCat = 0;
    const Bool allocate = swTRUE;
    const Bool deallocate = swFALSE;
    const Bool isSimDomDiscrete = SW_Domain->isSimDomDiscrete;
    const char *cacheFileName = SW_Domain->SW_PathInputs.txtInFiles[eNCCache];
    const size_t nTotalSites = SW_Domain->nSitesInSubDom;
    const int vegProdSimCat = 5;
    const int vegEstabAccu = nCacheCategories - 2;
    const int vegEstabOagg = nCacheCategories - 1;
    const Bool dynVegProd =
        (Bool) (SW_Domain->SW_ConstInfo.VegProdIn.veg_method ==
                VEG_METHOD_DYN_EST);
    const Bool maxDepthTemp =
        (Bool) (sw_template->SiteIn->methodMaxDepthSoilTemperature == 1);
    const IntU vegEstabCount = sw_template->VegEstabIn.count;
    Bool finishedYear;

    int cacheFileID = -1;
    int *tempInt = NULL;
    double *tempDoubles = NULL;
    IntU *tempIntU = NULL;
    uint64_t *tempIntU64 = NULL;
    TimeInt endProgDay;
    Bool progDayCatSel;
    /* Annual vegetation history arrays hold spinup and simulation years
       of the current run (see `SW_VPD_init_run_mem()`) */
    const size_t nYearsDynHist = (size_t) SW_Domain->endyr -
                                 SW_Domain->startyr + 1 +
                                 SW_Domain->SW_SpinUp.duration;
    size_t vegReadWrite = 0;
    size_t site;

    int cacheCat;
    int cacheVar;
    int nCacheVars;
    int varType;
    int cacheVarID;
    char *varName;

    size_t intElem = 0;
    size_t doubleElem = 0;
    size_t intUElem = 0;
    size_t intU64Elem = 0;
    int startNDims = 0;

    Bool handleCat;
    Bool hasPd;
    size_t numElem;

    void *writePtr = NULL;

    /* Writing goes to a temporary copy that replaces the cache file only
       after a complete write: a kill during the write leaves the cache file
       of the previous complete write (see SW_NCIN_handle_cache_vals()) */
    char *tmpCacheName = NULL;
    const char *openCacheName = cacheFileName;

#if defined(SOILWAT)
    if (main_LogInfo->printProgressMsg) {
        if (read) {
            SW_MSG_ROOT(
                "is retrieving cached simulation values ...", SW_Domain->rank
            );
        } else {
            SW_MSG_ROOT(
                "is caching intermediate simulation values ...", SW_Domain->rank
            );
        }
    }
#endif

    if (!read) {
        tmpCacheName = SW_NC_tmp_name(cacheFileName, main_LogInfo);
        checkReturn(main_LogInfo->stopRun);

        // A temporary file left by an earlier killed run is overwritten
        if (SW_Domain->rank == ROOT_PROC) {
            (void) CopyFile(cacheFileName, tmpCacheName, main_LogInfo);
        }
        checkJumpToLabel(main_LogInfo->stopRun, removeTmp);

        openCacheName = tmpCacheName;
    }

    SW_NC_open_mode(openCacheName, NC_WRITE, &cacheFileID, main_LogInfo);
    checkJumpToLabel(main_LogInfo->stopRun, freeMem);

    if (!read) {
        // Spin-up ran after the cache file was created
        write_settings_to_cache(
            SW_Domain, cacheFileID, cacheSetVarSpinupLastYr, main_LogInfo
        );
        checkJumpToLabel(main_LogInfo->stopRun, freeMem);
    }

    find_largest_type_size(
        vegEstabCount,
        SW_Domain->SW_ConstInfo.VegProdIn.nYearsDynamicLong,
        SW_Domain->nSitesInSubDom,
        &intElem,
        &doubleElem,
        &intUElem,
        &intU64Elem
    );

    handle_temp_cache_mem(
        allocate,
        intElem,
        doubleElem,
        intUElem,
        intU64Elem,
        &tempInt,
        &tempDoubles,
        &tempIntU,
        &tempIntU64,
        main_LogInfo
    );
    checkJumpToLabel(main_LogInfo->stopRun, freeMem);

    if (read) {
        calc_const_cache_info(
            SW_Domain,
            sw_template->VegProdIn->nYearsDynamicShort,
            sw_template->VegProdIn->nYearsDynamicLong,
            SW_Runs
        );
    }

    for (site = 0; site < SW_Domain->nActiveSuidsProc; site++) {
        if (SW_Runs[site].VegProdSim.longIndex > vegReadWrite) {
            vegReadWrite = SW_Runs[site].VegProdSim.longIndex;
        }
    }

    finishedYear =
        (Bool) ((!read && SW_Domain->SW_ConstInfo.ModelSim.doy ==
                              SW_Domain->SW_ConstInfo.ModelSim.lastdoy + 1) ||
                (read && SW_Domain->SW_ConstInfo.ModelSim.doy == 1));
    for (cacheCat = 0; cacheCat < nCacheCategories; cacheCat++) {
        progDayCatSel = (Bool) (cacheCat == progDayCat);
        handleCat =
            (Bool) ((cacheCat != vegProdSimCat || dynVegProd || maxDepthTemp) &&
                    ((cacheCat != vegEstabAccu && cacheCat != vegEstabOagg) ||
                     vegEstabCount > 0));

        nCacheVars = nCacheVarsInCats[cacheCat];
        for (cacheVar = 0; cacheVar < nCacheVars && handleCat; cacheVar++) {
            if (cacheCat == vegProdSimCat &&
                !cache_vegprodsim_var_selected(
                    cacheVarNames[cacheCat][cacheVar], dynVegProd, maxDepthTemp
                )) {
                continue;
            }

            size_t start[MAX_NUM_DIMS] = {0};
            size_t count[MAX_NUM_DIMS] = {0};
            startNDims = 1;
            cacheVarID = -1;

            /* A stop request ends the reading between variables (with SWMPI,
               all processes check at the same variable); the simulation then
               stops before its first day, which leaves the cache file
               unchanged (see SW_NCIN_write_cache()); writing is never
               interrupted */
            if (read && SW_CTL_stop_requested()) {
                goto freeMem;
            }

            varType = cacheVarTypes[cacheCat][cacheVar];
            varName = (char *) cacheVarNames[cacheCat][cacheVar];

            start[startNDims - 1] = SW_Domain->domStartIndex[eSW_InDomain][0];
            count[startNDims - 1] = SW_Domain->domCounts[eSW_InDomain][0];

            if (!isSimDomDiscrete) {
                start[startNDims] = SW_Domain->domStartIndex[eSW_InDomain][1];
                count[startNDims] = SW_Domain->domCounts[eSW_InDomain][1];

                startNDims++;
            }

#if defined(SWMPI)
            SW_NC_get_var_identifier(
                cacheFileID, varName, &cacheVarID, main_LogInfo
            );
            checkJumpToLabel(main_LogInfo->stopRun, freeMem);

            SW_NC_toggle_par_access(
                cacheFileID, cacheVarID, NC_COLLECTIVE, main_LogInfo
            );
            checkJumpToLabel(main_LogInfo->stopRun, freeMem);
#endif

            switch (varType) {
            case NC_INT:
                writePtr = (void *) tempInt;
                break;
            case NC_DOUBLE:
                writePtr = (void *) tempDoubles;
                break;
            case NC_UINT64:
                writePtr = (void *) tempIntU64;
                break;
            default: /* NC_UINT */
                writePtr = (void *) tempIntU;
                break;
            }

            numElem = 1;
            hasPd = swFALSE;
            set_cache_count(
                startNDims,
                cacheCat,
                cacheVar,
                vegEstabCount,
                SW_Domain->SW_ConstInfo.VegProdIn.nYearsDynamicLong,
                &hasPd,
                &numElem,
                count
            );

            if (read) {
                SW_NC_get_vals(
                    cacheFileID,
                    &cacheVarID,
                    varName,
                    start,
                    count,
                    SW_NC_NO_CONV_TO_DOUBLE,
                    writePtr,
                    main_LogInfo
                );
                checkJumpToLabel(main_LogInfo->stopRun, freeMem);
            }

            if (!progDayCatSel) {
                rearrange_cache_values(
                    (Bool) !read,
                    SW_Runs,
                    siteLogs,
                    cacheCat,
                    cacheVar,
                    finishedYear,
                    vegReadWrite,
                    nYearsDynHist,
                    SW_Domain->nActiveSuidsProc,
                    nTotalSites,
                    SW_Domain->actSiteIdx[eSW_InDomain],
                    hasPd ? SW_OUTNPERIODS : 1,
                    numElem,
                    tempDoubles,
                    tempIntU,
                    tempInt,
                    tempIntU64
                );
            }

            if (!read) {
                if (progDayCatSel) {
                    determine_next_sim_day(SW_Domain, &endProgDay);

                    writePtr = (void *) &endProgDay;
                }

                SW_NC_write_vals(
                    &cacheVarID,
                    cacheFileID,
                    varName,
                    writePtr,
                    progDayCatSel ? NULL : start,
                    progDayCatSel ? NULL : count,
                    main_LogInfo
                );

                /* Sync after every write (as for output files): without it,
                   HDF5 metadata of many variables accumulate until HDF5
                   flushes them within a collective write, in which some
                   processes then wait in MPI-IO and others in a barrier
                   (deadlock); called by all processes, also after an error
                   of this process */
                nc_sync(cacheFileID);

                checkJumpToLabel(main_LogInfo->stopRun, freeMem);
            }
        }
    }

freeMem:
    handle_temp_cache_mem(
        deallocate,
        intElem,
        doubleElem,
        intUElem,
        intU64Elem,
        &tempInt,
        &tempDoubles,
        &tempIntU,
        &tempIntU64,
        main_LogInfo
    );

    if (read) {
        if (cacheFileID >= 0) {
            nc_close(cacheFileID);
        }
    } else {
        SW_NC_close_new_file(&cacheFileID, tmpCacheName, main_LogInfo);

        /* All processes have closed the temporary file (collective);
           replace the cache file only if all processes wrote their values */
        checkJumpToLabel(main_LogInfo->stopRun, removeTmp);

        if (SW_Domain->rank == ROOT_PROC) {
            SW_NC_commit_tmp(tmpCacheName, cacheFileName, main_LogInfo);
        }
        checkJumpToLabel(main_LogInfo->stopRun, removeTmp);
    }

removeTmp:
    if (!isnull(tmpCacheName)) {
        if (SW_Domain->rank == ROOT_PROC) {
            // Fails (ignored) after a successful rename: nothing to remove
            (void) remove(tmpCacheName);
        }
        free((void *) tmpCacheName);
    }
}

/**
@brief Wrapper function to determine if cache values are to be written, if so,
write the values; determine if we write the values based on the following
conditions (all must be true, each process has their own result)

    1) We didn't fail before running simulations
    2) We aren't failing because all sites failed
    3) The simulations were not fully completed

This is all or nothing, meaning if a single process writes out cache values,
then all processes with participate, but if no processes have anything to
store, then no writing will be done

After a program-level error during the simulation, SW_CTL_RunSimSet() does
not call this function: the cache file stays as it was at the start of the
run (SW_NCIN_handle_cache_vals() requires that `stopRun` is not set).

A run that simulated no day (e.g., a stop request during setup, spin-up, or
the reading of the cache file) does not write the cache file, which is still
valid: a restart continues from the state that it read from the cache file,
and a fresh run (no day simulated before) starts again with the spin-up
(see SW_CTL_run_spinup()). This saves the time of the writing, which
dominates the time from a stop request to the end of the program.

@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
temporal/spatial information for a set of simulation runs
@param[in] sw_template Template SW_RUN for the function to use as a
reference for local versions of SW_RUN
@param[in] SW_Runs A list of SW_RUN instances of size "nActiveSites" that
will be used for holding all information for the simulation
@param[in] siteLogs A list of LOG_INFO of size [n active sites] that will
be returned with any site-specific errors/warnings
@param[in] cacheAtEnd Specifies if the program made it to the running of
simulations portion of the program
@param[in] failedBeforeSim Specifies if the program failed before running
simulations
@param[in] simulatedDays Specifies if the run simulated at least one day
(the same on all processes)
@param[out] main_LogInfo The main LOG_INFO instance for the program
*/
void SW_NCIN_write_cache(
    SW_DOMAIN *SW_Domain,
    SW_RUN *sw_template,
    SW_RUN *SW_Runs,
    LOG_INFO *siteLogs,
    Bool cacheAtEnd,
    Bool failedBeforeSim,
    Bool simulatedDays,
    LOG_INFO *main_LogInfo
) {
    const Bool readCache = swFALSE;

    SW_DOMAIN_CONST *SW_ConstInfo = &SW_Domain->SW_ConstInfo;

    Bool allCache;
    Bool simComplete;
    size_t site = 0;
    IntU nFailedSites = 0;
    Bool progRestarted = SW_ConstInfo->ModelSim.progRestarted;

#if defined(SWMPI)
    const int numReduceElem = 1;
#endif

    for (site = 0; site < SW_Domain->nActiveSuidsProc; site++) {
        nFailedSites += (siteLogs[site].stopRun) ? 1 : 0;
    }

    // Simulations are complete if the last day of the last year was simulated
    // (`doy` is the next day to simulate)
    simComplete =
        (Bool) (SW_ConstInfo->ModelSim.year == SW_Domain->endyr &&
                SW_ConstInfo->ModelSim.doy > SW_ConstInfo->ModelSim.lastdoy);

    allCache =
        (Bool) (cacheAtEnd && nFailedSites < SW_Domain->nActiveSuidsProc &&
                (!simComplete || SW_Domain->OutDom.netCDFOutput.enableExpSimTime
                ));

#if defined(SWMPI)
    // Determine if any process needs to write out cache values
    SW_MPI_Allreduce(
        &allCache, &cacheAtEnd, numReduceElem, MPI_INT, MPI_MAX, MPI_COMM_WORLD
    );
#else
    cacheAtEnd = allCache;
#endif

    if (cacheAtEnd && !failedBeforeSim) {
        if (simulatedDays) {
            SW_NCIN_handle_cache_vals(
                readCache,
                SW_Domain,
                sw_template,
                SW_Runs,
                siteLogs,
                main_LogInfo
            );
        }
    } else if (SW_Domain->rank == ROOT_PROC &&
               (!failedBeforeSim || !progRestarted)) {
        (void) remove(SW_Domain->SW_PathInputs.txtInFiles[eNCCache]);
    }
}

/**
@brief Update progress information, namely the spatial status information

@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
temporal/spatial information for a set of simulation runs
@param[in] setComp A flag specifying if we should overwrite the progress status
values to state the site is complete
@param[out] main_LogInfo The main LOG_INFO instance for the program
*/
void SW_NCIN_update_progress_status(
    SW_DOMAIN *SW_Domain, Bool setComp, LOG_INFO *main_LogInfo
) {
    const TimeInt lastDoy = SW_Domain->endend;
    const size_t nDaysInLastYr = Time_get_lastdoy_y(SW_Domain->endyr);
    const size_t nDaysLastYr =
        (lastDoy < nDaysInLastYr) ? lastDoy : nDaysInLastYr;
    const size_t nTotSites = SW_Domain->nSitesInSubDom;

    const char *nullVarName = NULL;

    int progStatusFileID = SW_Domain->SW_PathInputs.ncDomFileIDs[vNCprogStatus];
    int progStatusVarID = SW_Domain->netCDFInput.ncDomVarIDs[vNCprogStatus];

    size_t site;

    Bool runComp = swFALSE;

    // Calculate the maximum number of days a site has reached
    if (SW_Domain->nActiveSuidsProc > 0 && setComp) {
        for (site = 0; site < SW_Domain->nActiveSuidsProc; site++) {
            runComp =
                (Bool) (runComp || (SW_Domain->SW_ConstInfo.ModelSim.year ==
                                        SW_Domain->endyr &&
                                    SW_Domain->SW_ConstInfo.ModelSim.doy ==
                                        nDaysLastYr + 1));
        }
    }

    if (runComp && setComp) {
        for (site = 0; site < nTotSites; site++) {
            if (SW_Domain->netCDFInput.progVals[site] == PRGRSS_READY) {
                SW_Domain->netCDFInput.progVals[site] = PRGRSS_DONE;
            }
        }
    }

    SW_NC_write_vals(
        &progStatusVarID,
        progStatusFileID,
        nullVarName,
        SW_Domain->netCDFInput.progVals,
        SW_Domain->domStartIndex[eSW_InDomain],
        SW_Domain->domCounts[eSW_InDomain],
        main_LogInfo
    );
}

/**
@brief Temporarily open the domain file so that progress files can use
the information inside when being created

@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
    temporal/spatial information for a set of simulation runs; returned with
    updated variable and file IDs
@param[out] LogInfo Holds information on warnings and errors
*/
void SW_NCIN_open_dom_temp(SW_DOMAIN *SW_Domain, LOG_INFO *LogInfo) {
    char *domFileName =
        SW_Domain->SW_PathInputs.ncInFiles[eSW_InDomain][vNCdom];
    char *domVarName =
        SW_Domain->netCDFInput.inVarInfo[eSW_InDomain][vNCdom][INNCVARNAME];

    int *domFileID = &SW_Domain->SW_PathInputs.ncDomFileIDs[vNCdom];
    int *domVarID = &SW_Domain->netCDFInput.ncDomVarIDs[vNCdom];

    SW_NC_open(domFileName, NC_NOWRITE, domFileID, LogInfo);
    if (LogInfo->stopRun) {
        return;
    }

    SW_NC_get_var_identifier(*domFileID, domVarName, domVarID, LogInfo);
}

/**
@brief Calculate the total dynamically-allocated space within
SW_NETCDF_IN

@param[in] netCDFInputs Constant netCDF input file information
@param[in] SW_PathInputs Struct of type SW_PATH_INPUTS which
holds basic information about input files and values
@param[in] nSites Total number of active sites within the process'
subdomain
@param[in] startDoy First output day of the first year (StartDoy)

@return Calculated total dynamically-allocated storage used by
SW_NETCDF_IN
*/
size_t SW_NCIN_calc_dyn_mem(
    SW_NETCDF_IN *netCDFInputs,
    SW_PATH_INPUTS *SW_PathInputs,
    size_t nSites,
    TimeInt startDoy
) {
    const IntU nDomCoords = 4;
    const IntU nWeathFiles = SW_PathInputs->ncNumWeatherInFiles;
    const TimeInt nWeathYears =
        SW_PathInputs->ncWeatherInStartEndYrs[nWeathFiles - 1][0] -
        SW_PathInputs->ncWeatherInStartEndYrs[0][0] + 1;

    size_t totNCInSize = 0;
    size_t strLen;

    size_t *domCoordSizes[] = {
        &netCDFInputs->domYCoordGeoSize,
        &netCDFInputs->domXCoordGeoSize,
        &netCDFInputs->domYCoordProjSize,
        &netCDFInputs->domXCoordProjSize
    };

    char ***weathFileNames = SW_PathInputs->ncWeatherInFiles;

    int inKey;
    IntU domCoord;
    IntU file;
    int var;
    int att;
    int numVars;

#if !defined(SWUDUNITS)
    int projIndex;
#endif

    /* NOTE:
       Udunits2 structs will not be accounted for as they have a more
       complex structure we cannot access
    */

    // SW_NETCDF_IN memory
    ForEachNCInKey(inKey) {
        // readInVars
        totNCInSize += (numVarsInKey[inKey] * sizeof(Bool));

        if (netCDFInputs->readInVars[inKey][0]) {
            for (var = 0; var < numVarsInKey[inKey]; var++) {
                if (netCDFInputs->readInVars[inKey][var + 1]) {
                    // Variable dimension order
                    totNCInSize += (sizeof(int *) + sizeof(int) * MAX_NDIMS);

                    // Calendar override
                    if (inKey == eSW_InWeather && var > 0) {
                        strLen =
                            strlen(netCDFInputs->weathCalOverride[var]) + 1;
                        totNCInSize += (strLen * sizeof(char));
                    }

#if !defined(SWUDUNITS)
                    // Input unit converters
                    if (!isnull(netCDFInputs->uconv[inKey][var])) {
                        totNCInSize += sizeof(sw_converter_t);
                    }
#endif

                    // Variable units
                    if (!isnull(netCDFInputs->units_sw[inKey][var])) {
                        strLen = strlen(netCDFInputs->units_sw[inKey][var]);
                        totNCInSize += (strLen + 1) * sizeof(char);
                    }
                }
            }

#if !defined(SWUDUNITS)
            // Translated projected coordinate converters
            for (projIndex = 0; projIndex < NC_DIMS; projIndex++) {
                if (!isnull(netCDFInputs->projCoordConvs[inKey][projIndex])) {
                    totNCInSize += sizeof(sw_converter_t);
                }
            }
#endif
        } else {
            if (inKey == eSW_InWeather) {
                // Pointers for strings are still allocated, but a string
                // is never allocated
                totNCInSize += (numVarsInKey[eSW_InWeather] * sizeof(char *));
            }
        }

        for (var = 0; var < numVarsInKey[inKey]; var++) {
            // Ignore the "comment" attribute
            for (att = 0; att < NUM_INPUT_INFO - 1; att++) {
                if (netCDFInputs->readInVars[inKey][var + 1]) {
                    // Input variable information strings
                    strLen =
                        strlen(netCDFInputs->inVarInfo[inKey][var][att]) + 1;
                    totNCInSize += (strLen * sizeof(char));
                }
            }
        }
    }

    // Domain coordinate variable names
    for (domCoord = 0; domCoord < nDomCoords; domCoord++) {
#if defined(SWMPI)
        SW_MPI_Bcast(
            MPI_UNSIGNED_LONG,
            domCoordSizes[domCoord],
            1,
            ROOT_PROC,
            MPI_COMM_WORLD
        );
#endif
        if (*(domCoordSizes[domCoord]) > 0) {
            totNCInSize += (*(domCoordSizes[domCoord]) * sizeof(double));
        }
    }

    // Progress values
    totNCInSize += (nSites * sizeof(double));

    // SW_PATH_INPUTS sizes

    // "ncWeatherInStartEndYrs" + "ncWeathYrStartIndex" values
    totNCInSize +=
        (size_t) (sizeof(unsigned int) * (nWeathFiles + nWeathYears) *
                  numVarsInKey[eSW_InWeather]);

    // "numDaysInYear" values
    totNCInSize += (nWeathYears * sizeof(unsigned int));

    // "openInWeathFileID" values
    totNCInSize += (sizeof(int) * numVarsInKey[eSW_InWeather]);

    ForEachNCInKey(inKey) {
        numVars = numVarsInKey[inKey];
        if (netCDFInputs->readInVars[inKey][0]) {
            // "inVarIDs" values
            totNCInSize += (sizeof(int) * numVars);

            // "inVarTypes" values
            totNCInSize += (sizeof(int) * numVars);

            // "scaleAndAddFactVals" values
            totNCInSize += (sizeof(double *) * numVars);
            totNCInSize += (sizeof(double) * numVars * 2);

            // "missValFlags" values
            totNCInSize += (sizeof(Bool *) * numVars);
            totNCInSize += (sizeof(double) * numVars * SIM_INFO_NFLAGS);

            // "doubleMissVals" values
            totNCInSize += (sizeof(double *) * numVars);
            totNCInSize += (sizeof(double) * numVars * 2);

            if (inKey == eSW_InSoil) {
                // "numSoilVarLyrs" values
                totNCInSize += (numVars * sizeof(size_t));
            }
        }

        if (!isnull(SW_PathInputs->ncInFiles[inKey])) {
            // ncInFile single pointers
            totNCInSize += (sizeof(char *) * numVars);

            for (var = 0; var < numVars; var++) {
                if (!isnull(SW_PathInputs->ncInFiles[inKey][var])) {
                    // ncInFile strings
                    strLen = strlen(SW_PathInputs->ncInFiles[inKey][var]) + 1;
                    totNCInSize += (sizeof(char) * strLen);
                }
            }
        }

        // "ncWeatherInFiles" strings
        if (inKey == eSW_InWeather) {
            if (!isnull(weathFileNames)) {
                totNCInSize += (sizeof(char **) * numVars);

                for (var = 0; var < numVars; var++) {
                    if (!isnull(weathFileNames[var])) {
                        totNCInSize += (sizeof(char *) * nWeathFiles);

                        for (file = 0; file < nWeathFiles; file++) {
                            if (!isnull(weathFileNames[var][file])) {
                                strLen = strlen(weathFileNames[var][file]);
                                totNCInSize += (sizeof(char) * (strLen + 1));
                            }
                        }
                    }
                }
            }
        }
    }

    /* Temporary copy of one year of weather per site while weather of days
       before StartDoy is filled from netCDF
       (see fill_weather_blocks() of SW_Control.c) */
    if (netCDFInputs->readInVars[eSW_InWeather][0] && startDoy > 1) {
        totNCInSize += (nSites * sizeof(SW_WEATHER_HIST));
    }

    return totNCInSize;
}

/**
@brief Check the required coverage attributes of one Markov file.

@param[in] fileName Existing Markov netCDF input file
@param[in] startYear Requested first estimation year
@param[in] endYear Requested last estimation year
@param[out] LogInfo Logging state updated on file or attribute errors
*/
static void check_mkv_file_time_coverage(
    const char *fileName, TimeInt startYear, TimeInt endYear, LOG_INFO *LogInfo
) {
    const char *attNames[] = {"time_coverage_start", "time_coverage_end"};
    const size_t nTestAtts = sizeof attNames / sizeof attNames[0];
    const TimeInt expected[] = {startYear, endYear};
    int fileID = -1;
    int status;
    nc_type attType;
    size_t attLen;
    unsigned int value;

    SW_NC_open(fileName, NC_NOWRITE, &fileID, LogInfo);
    checkReturn(LogInfo->stopRun);

    for (size_t i = 0; i < nTestAtts; i++) {
        status = nc_inq_att(fileID, NC_GLOBAL, attNames[i], &attType, &attLen);
        if (status == NC_ENOTATT) {
            LogError(
                LogInfo,
                LOGERROR,
                "Required global attribute '%s' is missing in Markov file "
                "'%s'.",
                attNames[i],
                fileName
            );
            break;
        }
        if (status != NC_NOERR) {
            LogError(
                LogInfo,
                LOGERROR,
                "Cannot read global attribute '%s' in Markov file '%s'.",
                attNames[i],
                fileName
            );
            break;
        }
        if (attLen != 1 ||
            (attType != NC_BYTE && attType != NC_UBYTE && attType != NC_SHORT &&
             attType != NC_USHORT && attType != NC_INT && attType != NC_UINT &&
             attType != NC_INT64 && attType != NC_UINT64)) {

            LogError(
                LogInfo,
                LOGERROR,
                "Global attribute '%s' in Markov file '%s' must have one "
                "integer value.",
                attNames[i],
                fileName
            );
            break;
        }

        status = nc_get_att_uint(fileID, NC_GLOBAL, attNames[i], &value);
        if (status != NC_NOERR) {
            LogError(
                LogInfo,
                LOGERROR,
                "Cannot read global attribute '%s' in Markov file '%s' as a "
                "unsigned integer.",
                attNames[i],
                fileName
            );
            break;
        }
        if (value != expected[i]) {
            LogError(
                LogInfo,
                LOGERROR,
                "Global attribute '%s' in Markov file '%s' is %u. "
                "The requested estimation years are %u to %u.",
                attNames[i],
                fileName,
                value,
                startYear,
                endYear
            );
            break;
        }
    }

    status = nc_close(fileID);
    if (status != NC_NOERR && !LogInfo->stopRun) {
        LogError(
            LogInfo,
            LOGERROR,
            "Cannot close Markov file '%s': %s.",
            fileName,
            nc_strerror(status)
        );
    }
}

/**
@brief Check the coverage attributes of all Markov coefficient files.

@param[in] SW_Domain Input paths and requested estimation years
@param[out] LogInfo Logging state updated on file or attribute errors
*/
void SW_NCIN_check_mkv_time_coverage(SW_DOMAIN *SW_Domain, LOG_INFO *LogInfo) {
    char **files = SW_Domain->SW_PathInputs.ncInFiles[eSW_InMarkov];
    TimeInt startYear = SW_Domain->SW_ConstInfo.WeatherIn.estYrStart;
    TimeInt endYear = SW_Domain->SW_ConstInfo.WeatherIn.estYrEnd;

    for (IntU var = 1; var < numVarsInKey[eSW_InMarkov]; var++) {
        check_mkv_file_time_coverage(files[var], startYear, endYear, LogInfo);
        if (LogInfo->stopRun) {
            return;
        }
    }
}

/**
@brief Create netCDF input files for estimated weather-generator coefficients.

Creates one file per Markov coefficient variable, including its time and
spatial dimensions, variable metadata, and fill value.

@param[in] SW_Domain Domain state and paths used to create input files
@param[in,out] LogInfo Logging state updated on file or metadata errors
*/
void SW_NCIN_create_mkv_wgen_coeff_files(
    SW_DOMAIN *SW_Domain, LOG_INFO *LogInfo
) {
    const IntU nVars = numVarsInKey[eSW_InMarkov];
    const IntU probLastIndex = 4;
    const Bool simDomIsDiscrete = SW_Domain->isSimDomDiscrete;
    const int nSpatialDims = simDomIsDiscrete ? 1 : 2;
    const int nVarDims = nSpatialDims + 1; // + time
    const TimeInt estRangeStart = SW_Domain->SW_ConstInfo.WeatherIn.estYrStart;
    const TimeInt estRangeEnd = SW_Domain->SW_ConstInfo.WeatherIn.estYrEnd;
    const IntU nNewGlobAtts = 3;
    double fillVal = NC_FILL_DOUBLE;
    char dirName[MAX_FILENAMESIZE];
    char *freqStr;
    TimeInt coverageStart = estRangeStart;
    TimeInt coverageEnd = estRangeEnd;
    double wetThresholdmm = SW2_WET_LIMIT_CM * 10;

    char **fileNames = SW_Domain->SW_PathInputs.ncInFiles[eSW_InMarkov];

    int fileID = -1;
    int varID;
    char *varName;
    char *yName;
    char *xName;
    char *dimName;
    Bool isProbVar;
    size_t timeSize;

    const char *attNames[] = {"units", "long_name", "comment"};
    const char *attVals[][3] = {
        {SW_Domain->netCDFInput.inVarInfo[eSW_InMarkov][1][INVARUNITS],
         (char *) possVarNames[eSW_InMarkov][1],
         "probability that a day is wet if the previous day was wet"},
        {SW_Domain->netCDFInput.inVarInfo[eSW_InMarkov][2][INVARUNITS],
         (char *) possVarNames[eSW_InMarkov][2],
         "probability that a day is wet if the previous day was dry"},
        {SW_Domain->netCDFInput.inVarInfo[eSW_InMarkov][3][INVARUNITS],
         (char *) possVarNames[eSW_InMarkov][3],
         "average amount of precipitation if a day is wet"},
        {SW_Domain->netCDFInput.inVarInfo[eSW_InMarkov][4][INVARUNITS],
         (char *) possVarNames[eSW_InMarkov][4],
         "standard deviation of the amount of precipitation if a day is wet"},
        {SW_Domain->netCDFInput.inVarInfo[eSW_InMarkov][5][INVARUNITS],
         (char *) possVarNames[eSW_InMarkov][5],
         "average daily maximum air temperature"},
        {SW_Domain->netCDFInput.inVarInfo[eSW_InMarkov][6][INVARUNITS],
         (char *) possVarNames[eSW_InMarkov][6],
         "average daily minimum air temperature"},
        {SW_Domain->netCDFInput.inVarInfo[eSW_InMarkov][7][INVARUNITS],
         (char *) possVarNames[eSW_InMarkov][7],
         "variance of daily maximum air temperature"},
        {SW_Domain->netCDFInput.inVarInfo[eSW_InMarkov][8][INVARUNITS],
         (char *) possVarNames[eSW_InMarkov][8],
         "covariance between daily maximum air temperature and daily minimum "
         "air temperature"},
        {SW_Domain->netCDFInput.inVarInfo[eSW_InMarkov][9][INVARUNITS],
         (char *) possVarNames[eSW_InMarkov][9],
         "variance of daily minimum air temperature"},
        {SW_Domain->netCDFInput.inVarInfo[eSW_InMarkov][10][INVARUNITS],
         (char *) possVarNames[eSW_InMarkov][10],
         "difference in average daily maximum air temperature between wet days "
         "and all days"},
        {SW_Domain->netCDFInput.inVarInfo[eSW_InMarkov][11][INVARUNITS],
         (char *) possVarNames[eSW_InMarkov][11],
         "difference in average daily maximum air temperature between dry days "
         "and all days"},
        {SW_Domain->netCDFInput.inVarInfo[eSW_InMarkov][12][INVARUNITS],
         (char *) possVarNames[eSW_InMarkov][12],
         "difference in average daily minimum air temperature between wet days "
         "and all days"},
        {SW_Domain->netCDFInput.inVarInfo[eSW_InMarkov][13][INVARUNITS],
         (char *) possVarNames[eSW_InMarkov][13],
         "difference in average daily minimum air temperature between dry days "
         "and all days"}
    };
    const size_t nStrAtts = sizeof attNames / sizeof attNames[0];

    // At most [y, x, t]
    int dimIDs[3] = {-1, -1, -1};
    int probTimeID;
    int covarTimeID;

    char *newGlobAttNames[] = {
        (char *) "time_coverage_start",
        (char *) "time_coverage_end",
        (char *) "wet_day_threshold_mm"
    };

    int newGlobAttTypes[] = {NC_UINT, NC_UINT, NC_DOUBLE};
    void *newGlobAttVals[] = {
        (void *) &coverageStart, (void *) &coverageEnd, (void *) &wetThresholdmm
    };

    for (IntU var = 1; var < nVars; var++) {
        if (FileExists(fileNames[var])) {
            SW_NC_open(fileNames[var], NC_WRITE, &fileID, LogInfo);
        } else {
            DirName(fileNames[var], dirName, LogInfo);
            if (LogInfo->stopRun) {
                return;
            }

            if (!DirExists(dirName)) {
                MkDir(dirName, LogInfo);
                if (LogInfo->stopRun) {
                    return;
                }
            }

            freqStr = (var <= probLastIndex) ? (char *) "day" : (char *) "week";
            SW_NC_create_template(
                SW_Domain->isSimDomDiscrete,
                SW_Domain->SW_PathInputs.ncInFiles[eSW_InDomain][0],
                fileNames[var],
                &fileID,
                swTRUE,
                freqStr,
                swFALSE,
                LogInfo
            );
            if (LogInfo->stopRun) {
                goto closeFile;
            }

            for (IntU att = 0; att < nNewGlobAtts; att++) {
                SW_NC_write_att(
                    newGlobAttNames[att],
                    newGlobAttVals[att],
                    NC_GLOBAL,
                    fileID,
                    1,
                    newGlobAttTypes[att],
                    LogInfo
                );
                if (LogInfo->stopRun) {
                    goto closeFile;
                }
            }
        }
        if (LogInfo->stopRun) {
            goto closeFile;
        }

        isProbVar = (Bool) (var <= probLastIndex);
        timeSize = isProbVar ? MAX_DAYS : MAX_WEEKS;
        dimName = SW_Domain->netCDFInput.inVarInfo[eSW_InMarkov][var][INTAXIS];

        create_mkv_time_dimvar(
            fileID,
            dimName,
            timeSize,
            1,
            isProbVar ? &probTimeID : &covarTimeID,
            LogInfo
        );
        if (LogInfo->stopRun) {
            goto closeFile;
        }

        yName = SW_Domain->netCDFInput.inVarInfo[eSW_InMarkov][var][INYAXIS];
        xName = SW_Domain->netCDFInput.inVarInfo[eSW_InMarkov][var][INXAXIS];
        for (int spatDim = 0; spatDim < nSpatialDims; spatDim++) {
            if (simDomIsDiscrete) {
                dimName = SW_Domain->OutDom.netCDFOutput.siteName;
            } else {
                dimName = (spatDim == 0) ? yName : xName;
            }

            SW_NC_get_dim_identifier(
                fileID, dimName, &dimIDs[spatDim], LogInfo
            );
            if (LogInfo->stopRun) {
                goto closeFile;
            }
        }

        varName =
            SW_Domain->netCDFInput.inVarInfo[eSW_InMarkov][var][INNCVARNAME];
        dimIDs[nSpatialDims] = isProbVar ? probTimeID : covarTimeID;
        if (!SW_NC_varExists(fileID, varName)) {
            SW_NC_create_netCDF_var(
                &varID,
                varName,
                dimIDs,
                &fileID,
                NC_DOUBLE,
                nVarDims,
                NULL,
                1,
                LogInfo
            );
            if (LogInfo->stopRun) {
                goto closeFile;
            }

            for (size_t att = 0; att < nStrAtts; att++) {
                SW_NC_write_string_att(
                    attNames[att], attVals[var - 1][att], varID, fileID, LogInfo
                );
                if (LogInfo->stopRun) {
                    goto closeFile;
                }
            }

            SW_NC_write_att(
                "_FillValue", &fillVal, varID, fileID, 1, NC_DOUBLE, LogInfo
            );
            if (LogInfo->stopRun) {
                goto closeFile;
            }
        }


        nc_close(fileID);
        fileID = -1;
    }

closeFile:
    if (fileID > -1) {
        nc_close(fileID);
    }
}

/**
@brief Store estimated weather-generator coefficients in netCDF input files.

Writes the coefficients for active sites without errors to the corresponding
Markov variable files so that they can be read as future weather-generator
inputs. Failed sites retain the netCDF fill value.

@param[in] SW_Domain Domain state, input file paths, and site indexing
@param[in] SW_Runs Array of simulation runs containing estimated coefficients
@param[in] siteLogs Site-specific logging states
@param[in,out] LogInfo Logging state updated on file or write errors
*/
void SW_NCIN_store_est_wgen_coeffs(
    SW_DOMAIN *SW_Domain,
    SW_RUN *SW_Runs,
    const LOG_INFO *siteLogs,
    LOG_INFO *LogInfo
) {
    const Bool simDomDiscrete = SW_Domain->isSimDomDiscrete;
    const IntU nVars = numVarsInKey[eSW_InMarkov];
    const IntU lastProbVar = 4;
    const size_t nSpatDims = simDomDiscrete ? 1 : 2;
    const IntU pptAvgIndex = 3;
    const IntU pptSDIndex = 4;

    int fileID = -1;
    const size_t domSize =
        SW_Domain->domCounts[eSW_InDomain][0] *
        (simDomDiscrete ? 1 : SW_Domain->domCounts[eSW_InDomain][1]);
    size_t nSites = SW_Domain->nActiveSuidsProc;
    size_t *siteIndices = SW_Domain->actSiteIdx[eSW_InDomain];
    size_t offset;
    size_t timeSize;
    char *fileName;
    char *varName;

    int varID;

    size_t start[3] = {0};
    size_t count[3] = {0};

    double *writeVals = (double *) Mem_Malloc(
        sizeof(double) * MAX_DAYS * domSize,
        "SW_NCIN_store_est_wgen_coeffs",
        LogInfo
    );
    checkReturn(LogInfo->stopRun);

    for (IntU var = 1; var < nVars; var++) {
        varID = -1;

        fileName = SW_Domain->SW_PathInputs.ncInFiles[eSW_InMarkov][var];
        varName =
            SW_Domain->netCDFInput.inVarInfo[eSW_InMarkov][var][INNCVARNAME];

        SW_NC_open_mode(fileName, NC_WRITE, &fileID, LogInfo);
        checkJumpToLabel(LogInfo->stopRun, closeFile);

        timeSize = (var <= lastProbVar) ? MAX_DAYS : MAX_WEEKS;

        start[0] = SW_Domain->domStartIndex[eSW_InDomain][0];
        count[0] = SW_Domain->domCounts[eSW_InDomain][0];

        if (!simDomDiscrete) {
            start[1] = SW_Domain->domStartIndex[eSW_InDomain][1];
            count[1] = SW_Domain->domCounts[eSW_InDomain][1];
        }

        start[nSpatDims] = 0;
        count[nSpatDims] = timeSize;

        for (size_t val = 0; val < MAX_DAYS * domSize; val++) {
            writeVals[val] = NC_FILL_DOUBLE;
        }

        for (size_t site = 0; site < nSites; site++) {
            if (siteLogs[site].stopRun) {
                continue;
            }

            const double *const vals[] = {
                SW_Runs[site].MarkovIn.wetprob,
                SW_Runs[site].MarkovIn.dryprob,
                SW_Runs[site].MarkovIn.avg_ppt,
                SW_Runs[site].MarkovIn.std_ppt,
                SW_Runs[site].MarkovIn.wTempMax,
                SW_Runs[site].MarkovIn.wTempMin,
                SW_Runs[site].MarkovIn.tMaxVar,
                SW_Runs[site].MarkovIn.tMaxMinCovar,
                SW_Runs[site].MarkovIn.tMinVar,
                SW_Runs[site].MarkovIn.cfxw,
                SW_Runs[site].MarkovIn.cfxd,
                SW_Runs[site].MarkovIn.cfnw,
                SW_Runs[site].MarkovIn.cfnd
            };

            offset = timeSize * siteIndices[site];

            for (size_t timeUnit = 0; timeUnit < timeSize; timeUnit++) {
                writeVals[offset + timeUnit] = vals[var - 1][timeUnit];

                if (var == pptAvgIndex || var == pptSDIndex) {
                    // cm to mm
                    writeVals[offset + timeUnit] *= 10;
                }
            }
        }

#if defined(SWMPI)
        SW_NC_get_var_identifier(fileID, varName, &varID, LogInfo);
        checkJumpToLabel(LogInfo->stopRun, closeFile);

        SW_NC_toggle_par_access(fileID, varID, NC_COLLECTIVE, LogInfo);
        checkJumpToLabel(LogInfo->stopRun, closeFile);
#endif

        SW_NC_write_vals(
            &varID, fileID, varName, writeVals, start, count, LogInfo
        );
        checkJumpToLabel(LogInfo->stopRun, closeFile);

        nc_close(fileID);
        fileID = -1;
    }

closeFile:
    if (fileID > -1) {
        nc_close(fileID);
    }

    if (!isnull(writeVals)) {
        free((void *) writeVals);
    }
}
