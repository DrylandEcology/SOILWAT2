/* =================================================== */
/*                INCLUDES / DEFINES                   */
/* --------------------------------------------------- */
#include "include/SW_netCDF_Output.h"   // for SW_NCOUT_read_out_vars, ...
#include "include/filefuncs.h"          // for LogError, FileExists, sw_strtod
#include "include/generic.h"            // for swFALSE, swTRUE, Bool, isnull
#include "include/myMemory.h"           // for Str_Dup, Mem_Malloc, sw_memc...
#include "include/SW_Control.h"         // for SW_CTL_stop_requested
#include "include/SW_datastructs.h"     // for LOG_INFO, eSW_Estab, SW_NETC...
#include "include/SW_Defines.h"         // for MAX_FILENAMESIZE, OutPeriod
#include "include/SW_Files.h"           // for eNCInAtt, eNCOutVars
#include "include/SW_Model.h"           // for SW_MDL_season_of_month
#include "include/SW_netCDF_General.h"  // for SW_NC_write_vals, SW_NC_crea...
#include "include/SW_Output.h"          // for ForEachOutKey, SW_ESTAB, pd2...
#include "include/SW_Output_outarray.h" // for iOUTnc
#include "include/SW_VegProd.h"         // for key2veg
#include "include/Times.h"              // for isleapyear, Time_get_lastdoy_y
#include <ctype.h>                      // for tolower
#include <math.h>                       // for NAN, ceil, isnan, nearbyint
#include <netcdf.h>                     // for NC_NOERR, nc_close, NC_DOUBLE
#include <stdio.h>                      // for size_t, NULL, snprintf, sscanf
#include <stdlib.h>                     // for free, strtod
#include <string.h>                     // for strcmp, strlen, strstr, memcpy

#if defined(SWUDUNITS)
#include <udunits2.h> // for cv_free, cv_convert_double
#endif

#if defined(SWMPI)
#include "include/SW_MPI.h"
#include <netcdf_par.h> // for NC_NOERR, nc_close, NC_DOUBLE
#endif


/* =================================================== */
/*                   Local Defines                     */
/* --------------------------------------------------- */

/** Number of columns in 'Input_nc/SW2_netCDF_output_variables.tsv' */
#define NOUT_VAR_INPUTS 16

#define MAX_ATTVAL_SIZE 256

/** Maximum number of characters in a PFT name */
#define MAX_PFT_NAME_LENGTH 8

// Indices to second dimension of `outputVarInfo[varIndex][attIndex]`
#define DIM_INDEX 0 // unused
#define VARNAME_INDEX 1
#define LONGNAME_INDEX 2
#define COMMENT_INDEX 3
#define UNITS_INDEX 4
#define OUTPUT_TYPE 5
#define SCALE_FACTOR 6
#define ADD_OFFSET 7
#define CELLMETHOD_INDEX 8

/** Relative position of coordinate values at left boundary of cells */
#define COORDS_AT_LEFTBOUND (-1)

/** Relative position of coordinate values at midpoint of cells */
#define COORDS_AT_MIDPOINT 0

/** Relative position of coordinate values at right boundary of cells */
#define COORDS_AT_RIGHTBOUND 1

/** Number of string members of `SW_NETCDF_OUT` (see `get_str_members()`) */
#define NUM_NCOUT_STRS 20

const unsigned int outTimes[] = {
    MAX_DAYS - 1, MAX_WEEKS, MAX_MONTHS, MAX_SEASONS, 1
};

static const char *const expectedColNames[] = {
    "SW2 output group",
    "SW2 variable",
    "SW2 txt output",
    "SW2 units",
    "XY+Dim",
    "Do output?",
    "netCDF variable name",
    "netCDF long_name",
    "netCDF comment",
    "netCDF units",
    "Output type",
    "Scale factor",
    "Add offset",
    "Active output period(s)",
    "netCDF cell_methods",
    "User comment"
};

static const char *const SWVarUnits[SW_OUTNKEYS][SW_OUTNMAXVARS] = {
    {NULL},                                           /* WTHR */
    {"degC", "degC", "degC", "degC", "degC", "degC"}, /* TEMP */
    {"cm", "cm", "cm", "cm", "cm"},                   /* PRECIP */
    {"cm"},                                           /* SOILINFILT */
    {"cm", "cm", "cm", "cm"},                         /* RUNOFF */
    {NULL},                                           /* ALLH2O */
    {"cm cm-1"},                                      /* VWCBULK */
    {"cm cm-1"},                                      /* VWCMATRIC */
    {"cm"},                                           /* SWCBULK */
    {"cm"},                                           /* SWABULK */
    {"cm"},                                           /* SWAMATRIC */
    {"cm"},                                           /* SWA */
    {"-1bar"},                                        /* SWPMATRIC */
    {"cm"},                                           /* SURFACEWATER */
    {"cm", "cm"},                                     /* TRANSP */
    {"cm"},                                           /* EVAPSOIL */
    {"cm", "cm", "cm", "cm"},                         /* EVAPSURFACE */
    {"cm", "cm", "cm"},                               /* INTERCEPTION */
    {"cm"},                                           /* LYRDRAIN */
    {"cm", "cm"},                                     /* HYDRED */
    {NULL},                                           /* ET */
    {"cm", "cm", "cm", "cm", "cm", "cm"},             /* AET */
    {"cm", "MJ m-2", "MJ m-2", "MJ m-2", "MJ m-2"},   /* PET */
    {"1"},                                            /* WETDAY */
    {"cm", "cm"},                                     /* SNOWPACK */
    {"cm"},                                           /* DEEPSWC */
    {"degC", "degC", "degC"},                         /* SOILTEMP */
    {"1"},                                            /* FROZEN */
    {NULL},                                           /* ALLVEG */
    {"1"},                                            /* ESTABL */
    {"1", "1"},                                       /* CO2EFFECTS */

    /* BIOMASS */
    {"1", "1", "g m-2", "g m-2", "g m-2", "g m-2", "g m-2", "m m-2"},

    /* DERIVEDSUM */
    {"cm", "degC day", "degC day", "degC day", "degC day", "days"},

    /* DERIVEDAVG */
    {"cm", "cm", "cm", "cm", "cm"},

    /* ENERGYAVG */
    {"1"}
};

static const char *const possKeys[SW_OUTNKEYS][SW_OUTNMAXVARS] = {
    {NULL}, // WTHR
    {"TEMP__temp_max",
     "TEMP__temp_min",
     "TEMP__temp_avg",
     "TEMP__surfaceMax",
     "TEMP__surfaceMin",
     "TEMP__surfaceAvg"},

    {"PRECIP__ppt",
     "PRECIP__rain",
     "PRECIP__snow",
     "PRECIP__snowmelt",
     "PRECIP__snowloss"},

    {"SOILINFILT__soil_inf"},

    {"RUNOFF__net",
     "RUNOFF__surfaceRunoff",
     "RUNOFF__snowRunoff",
     "RUNOFF__surfaceRunon"},

    {NULL}, // ALLH2O

    // VWCBULK -> SURFACEWATER
    {"VWCBULK__vwcBulk"},
    {"VWCMATRIC__vwcMatric"},
    {"SWCBULK__swcBulk"},
    {"SWABULK__swaBulk"},
    {"SWAMATRIC__swaMatric"},
    {"SWA__SWA_VegType"},
    {"SWPMATRIC__swpMatric"},
    {"SURFACEWATER__surfaceWater"},

    {"TRANSP__transp_total", "TRANSP__transp"},

    {"EVAPSOIL__evap_baresoil"},

    {"EVAPSURFACE__total_evap",
     "EVAPSURFACE__evap_veg",
     "EVAPSURFACE__litter_evap",
     "EVAPSURFACE__surfaceWater_evap"},

    {"INTERCEPTION__total_int",
     "INTERCEPTION__int_veg",
     "INTERCEPTION__litter_int"},

    {"LYRDRAIN__lyrdrain"},

    {"HYDRED__hydred_total", "HYDRED__hydred"},

    {NULL}, // ET

    {"AET__aet",
     "AET__tran",
     "AET__esoil",
     "AET__ecnw",
     "AET__esurf",
     "AET__snowloss"},

    {"PET__pet", "PET__H_oh", "PET__H_ot", "PET__H_gh", "PET__H_gt"},

    {"WETDAY__is_wet"},

    {"SNOWPACK__snowpack", "SNOWPACK__snowdepth"},

    {"DEEPSWC__deep"},

    {"SOILTEMP__maxLyrTemperature",
     "SOILTEMP__minLyrTemperature",
     "SOILTEMP__avgLyrTemp"},

    {"FROZEN__lyrFrozen"},

    {NULL}, // ALLVEG

    {NULL}, // ESTABL -- handled differently

    {"CO2EFFECTS__veg.co2_multipliers[BIO_INDEX]",
     "CO2EFFECTS__veg.co2_multipliers[WUE_INDEX]"},

    {"BIOMASS__bare_cov.fCover",
     "BIOMASS__veg.cov.fCover",
     "BIOMASS__biomass_total",
     "BIOMASS__veg.biomass_inveg",
     "BIOMASS__litter_total",
     "BIOMASS__biolive_total",
     "BIOMASS__veg.biolive_inveg",
     "BIOMASS__LAI"},

    {"DERIVEDSUM__cwd",
     "DERIVEDSUM__ddd5C0SWE30bar000to100cm",
     "DERIVEDSUM__wdd5C0SWE15bar000to100cm",
     "DERIVEDSUM__ddd5C30bar000to100cm",
     "DERIVEDSUM__wdd5C15bar000to100cm",
     "DERIVEDSUM__wet15bar000to100cm"},

    {"DERIVEDAVG__swa30bar000to020cm",
     "DERIVEDAVG__swa30bar020to060cm",
     "DERIVEDAVG__swa30bar060toMAXcm",
     "DERIVEDAVG__swa30bar000to100cm",
     "DERIVEDAVG__swa39bar000to100cm"},

    {"ENERGYAVG__surfaceAlbedo"}
};

/* =================================================== */
/*             Local Function Definitions              */
/* --------------------------------------------------- */

/**
@brief Collect the addresses of all string members of `SW_NETCDF_OUT`

This is the single list of these members used to initialize,
deconstruct, and copy them; a new string member must be added here
(and #NUM_NCOUT_STRS increased).

@param[in] SW_netCDFOut Constant netCDF output file information
@param[out] strMembers Addresses of the #NUM_NCOUT_STRS string members
*/
static void get_str_members(
    SW_NETCDF_OUT *SW_netCDFOut, char **strMembers[NUM_NCOUT_STRS]
) {
    int index = 0;

    strMembers[index++] = &SW_netCDFOut->title;
    strMembers[index++] = &SW_netCDFOut->author;
    strMembers[index++] = &SW_netCDFOut->institution;
    strMembers[index++] = &SW_netCDFOut->comment;
    strMembers[index++] = &SW_netCDFOut->coordinate_system;

    // geogsc does not use datum and units
    strMembers[index++] = &SW_netCDFOut->crs_geogsc.long_name;
    strMembers[index++] = &SW_netCDFOut->crs_geogsc.grid_mapping_name;
    strMembers[index++] = &SW_netCDFOut->crs_geogsc.crs_wkt;
    strMembers[index++] = &SW_netCDFOut->crs_geogsc.crs_name;

    strMembers[index++] = &SW_netCDFOut->crs_projsc.long_name;
    strMembers[index++] = &SW_netCDFOut->crs_projsc.grid_mapping_name;
    strMembers[index++] = &SW_netCDFOut->crs_projsc.crs_wkt;
    strMembers[index++] = &SW_netCDFOut->crs_projsc.datum;
    strMembers[index++] = &SW_netCDFOut->crs_projsc.units;
    strMembers[index++] = &SW_netCDFOut->crs_projsc.crs_name;

    strMembers[index++] = &SW_netCDFOut->geo_XAxisName;
    strMembers[index++] = &SW_netCDFOut->geo_YAxisName;
    strMembers[index++] = &SW_netCDFOut->proj_XAxisName;
    strMembers[index++] = &SW_netCDFOut->proj_YAxisName;
    strMembers[index] = &SW_netCDFOut->siteName;
}

/**
@brief Convert a read-in key (<OUTKEY>__<SW2 Variable Name>) into
it's respective numeric values
*/
static void get_2d_output_key(
    char *varKey, OutKey *outKey, int *outVarNum, const IntUS nvar_OUT[]
) {

    int k;
    int varNum;
    const int establSize = 6;

    *outKey = eSW_NoKey;
    *outVarNum = KEY_NOT_FOUND;

    if (strncmp(varKey, SW_ESTAB, establSize) == 0) {
        *outKey = eSW_Estab;
    } else {
        ForEachOutKey(k) {
            if (k != eSW_Estab) {
                for (varNum = 0; varNum < nvar_OUT[k]; varNum++) {
                    if (!isnull(possKeys[k][varNum])) {
                        if (strcmp(possKeys[k][varNum], varKey) == 0) {

                            *outKey = (OutKey) k;
                            *outVarNum = varNum;

                            return;
                        }
                    }
                }
            }
        }
    }
}

/**
@brief Write pft labels (SOILWAT2 vegetation types)

@param[in] ncFileID Identifier of the open netCDF file to write the attribute
@param[in] varID Variable identifier within the given netCDF
@param[out] LogInfo Holds information on warnings and errors
*/
static void write_pft_labels(int ncFileID, int varID, LOG_INFO *LogInfo) {
    size_t start[] = {0, 0};
    size_t count[] = {NVEGTYPES, MAX_PFT_NAME_LENGTH};

    char filePath[MAX_FILENAMESIZE] = "\0";
    char *fileName = (char *) "\0";
    char varName[MAX_LOG_SIZE] = "\0";

    char *pftLabels = (char *) Mem_Calloc(
        (size_t) (NVEGTYPES * MAX_PFT_NAME_LENGTH),
        sizeof(char),
        "write_pft_labels",
        LogInfo
    );
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }

    for (int k = 0; k < NVEGTYPES; k++) {
        (void) snprintf(
            &pftLabels[(size_t) (k * MAX_PFT_NAME_LENGTH)],
            MAX_PFT_NAME_LENGTH,
            "%s",
            key2veg[k]
        );
    }

    if (nc_put_vara_text(ncFileID, varID, start, count, pftLabels) !=
        NC_NOERR) {

        SW_NC_get_nc_filename_for_msg(ncFileID, &fileName, filePath, LogInfo);
        if (LogInfo->stopRun) {
            goto freeMem;
        }

        SW_NC_get_nc_varname_for_msg(ncFileID, varID, varName, LogInfo);
        if (LogInfo->stopRun) {
            goto freeMem;
        }

        LogError(
            LogInfo,
            LOGERROR,
            "Could not write pft labels (Variable: %s | File: %s).",
            varName,
            fileName
        );
    }

freeMem:
    free(pftLabels);
}

/**
@brief Helper function to `fill_dimVar()`; fully creates/fills
the variable "time_bnds" and fills the variable "time"

@param[in] ncFileID Identifier of the netCDF in which the information
    will be written
@param[in] dimIDs Dimension identifiers for "vertical" and "bnds"
@param[in] size Size of the vertical dimension/variable
@param[in] dimVarID "time" dimension identifier
@param[in] posTimeInBnds Position of time coordinate values relative to bounds
@param[in] startYr Start year of the simulation
@param[in,out] startTime Start number of days when dealing with
    years between netCDF files
@param[in] pd Current output netCDF period
@param[in] deflateLevel Level of deflation that will be used for the created
variable
@param[out] LogInfo Holds information dealing with logfile output
*/
static void create_time_vars(
    int ncFileID,
    int dimIDs[],
    unsigned int size,
    int dimVarID,
    int posTimeInBnds,
    unsigned int startYr,
    double *startTime,
    OutPeriod pd,
    int deflateLevel,
    LOG_INFO *LogInfo
) {
    const Bool calcDaysBeforeSim = swFALSE;

    double *bndsVals = NULL;
    double *dimVarVals = NULL;
    const int numBnds = 2;
    size_t start[] = {0, 0};
    size_t count[] = {(size_t) size, 0};
    int bndsID = 0;


    SW_NC_create_netCDF_var(
        &bndsID,
        "time_bnds",
        dimIDs,
        &ncFileID,
        NC_DOUBLE,
        numBnds,
        NULL,
        deflateLevel,
        LogInfo
    );
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }

    dimVarVals = (double *) Mem_Malloc(
        size * sizeof(double), "create_time_vars", LogInfo
    );
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }

    bndsVals = (double *) Mem_Malloc(
        (size_t) (size * numBnds) * sizeof(double), "create_time_vars", LogInfo
    );
    if (LogInfo->stopRun) {
        free(dimVarVals);
        return; // Exit function prematurely due to error
    }

    SW_NCOUT_calc_numTimeDays(
        (size_t) size,
        pd,
        startYr,
        posTimeInBnds,
        calcDaysBeforeSim,
        bndsVals,
        dimVarVals,
        startTime
    );

    SW_NC_write_vals(
        &dimVarID, ncFileID, NULL, dimVarVals, start, count, LogInfo
    );
    free(dimVarVals);
    if (LogInfo->stopRun) {
        free(bndsVals);
        return; // Exit function prematurely due to error
    }

    count[1] = numBnds;

    SW_NC_write_vals(&bndsID, ncFileID, NULL, bndsVals, start, count, LogInfo);

    free(bndsVals);
}

/**
@brief Helper function to `fill_dimVar()`; fully creates/fills
the variable "vertical_bnds" and fills the variable "vertical"

@param[in] ncFileID Identifier of the netCDF in which the information
    will be written
@param[in] dimIDs Dimension identifiers for "vertical" and "bnds"
@param[in] size Size of the vertical dimension/variable
@param[in] dimVarID "vertical" dimension identifier
@param[in] hasConsistentSoilLayerDepths Flag indicating if all simulation
    run within domain have identical soil layer depths
    (though potentially variable number of soil layers)
@param[in] posVerticalInBnds Position of vertical coordinate values
    relative to bounds
@param[in] lyrDepths Depths of soil layers (cm)
@param[in] deflateLevel Level of deflation that will be used for the created
variable
@param[out] LogInfo Holds information dealing with logfile output
*/
static void create_vert_vars(
    int ncFileID,
    int dimIDs[],
    unsigned int size,
    int dimVarID,
    Bool hasConsistentSoilLayerDepths,
    int posVerticalInBnds,
    const double lyrDepths[],
    int deflateLevel,
    LOG_INFO *LogInfo
) {

    double *dimVarVals = NULL;
    double *bndsVals = NULL;
    double lyrStart = 0.0;
    const int numBnds = 2;
    size_t start[] = {0, 0};
    size_t count[] = {(size_t) size, 0};
    int bndIndex = 0;

    SW_NC_create_netCDF_var(
        &bndIndex,
        "vertical_bnds",
        dimIDs,
        &ncFileID,
        NC_DOUBLE,
        numBnds,
        NULL,
        deflateLevel,
        LogInfo
    );
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }

    dimVarVals = (double *) Mem_Malloc(
        size * sizeof(double), "create_vert_vars", LogInfo
    );
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }

    bndsVals = (double *) Mem_Malloc(
        (size_t) (size * numBnds) * sizeof(double), "create_vert_vars", LogInfo
    );
    if (LogInfo->stopRun) {
        free(dimVarVals);
        return; // Exit function prematurely due to error
    }

    for (size_t index = 0; index < (size_t) size; index++) {

        bndsVals[index * 2] = lyrStart;

        // if hasConsistentSoilLayerDepths,
        // then use soil layer depth, else soil layer number
        bndsVals[index * 2 + 1] = (hasConsistentSoilLayerDepths) ?
                                      lyrDepths[index] :
                                      (double) (index + 1);

        lyrStart = bndsVals[index * 2 + 1];

        switch (posVerticalInBnds) {

        case COORDS_AT_LEFTBOUND:
            /* vertical value at shallow/top of bound */
            dimVarVals[index] = bndsVals[index * 2];
            break;

        case COORDS_AT_MIDPOINT:
            /* vertical value at midpoint of bounds */
            dimVarVals[index] =
                (bndsVals[index * 2] + bndsVals[index * 2 + 1]) / 2.0;
            break;

        default:
            /* COORDS_AT_RIGHTBOUND: vertical value at deep/bottom of bound */
            dimVarVals[index] = bndsVals[index * 2 + 1];
            break;
        }
    }

    SW_NC_write_vals(
        &dimVarID, ncFileID, NULL, dimVarVals, start, count, LogInfo
    );
    free(dimVarVals);
    if (LogInfo->stopRun) {
        free(bndsVals);
        return; // Exit function prematurely due to error
    }

    count[1] = numBnds;

    SW_NC_write_vals(
        &bndIndex, ncFileID, "vertical_bnds", bndsVals, start, count, LogInfo
    );

    free(bndsVals);
}

/**
@brief Helper function to `SW_NCOUT_create_output_dimVar()`; fills
the dimension variable plus the respective "*_bnds" variable
if needed

@param[in] ncFileID Identifier of the netCDF in which the information
    will be written
@param[in] dimIDs Identifiers of the dimensions the parent dimension has
    (i.e., "time", "vertical", and "pft") in case of the need when creating
    the "bnds" dimension for a "*_bnds" variable
@param[in] size Size of the dimension/original variable dimension
@param[in] varID Identifier of the new variable respectively named
    from the created dimension
@param[in] hasConsistentSoilLayerDepths Flag indicating if all simulation
    run within domain have identical soil layer depths
    (though potentially variable number of soil layers)
@param[in] posVerticalInBnds Position of vertical coordinate values
    relative to bounds
@param[in] lyrDepths Depths of soil layers (cm)
@param[in,out] startTime Start number of days when dealing with
    years between netCDF files
@param[in] posTimeInBnds Position of time coordinate values relative to bounds
@param[in] startYr Start year of the simulation
@param[in] pd Current output netCDF period
@param[in] deflateLevel Level of deflation that will be used for the created
variable
@param[out] LogInfo Holds information dealing with logfile output
*/
static void fill_dimVar(
    int ncFileID,
    int dimIDs[],
    unsigned int size,
    int varID,
    Bool hasConsistentSoilLayerDepths,
    int posVerticalInBnds,
    double lyrDepths[],
    double *startTime,
    int dimNum,
    int posTimeInBnds,
    unsigned int startYr,
    OutPeriod pd,
    int deflateLevel,
    LOG_INFO *LogInfo
) {

    const int vertInd = 0;
    const int timeInd = 1;
    const int pftInd = 2;
    const int numBnds = 2;

    if (dimNum == pftInd) {
        write_pft_labels(ncFileID, varID, LogInfo);
    } else {
        if (!SW_NC_dimExists("bnds", ncFileID)) {
            SW_NC_create_netCDF_dim(
                "bnds", numBnds, &ncFileID, &dimIDs[1], LogInfo
            );
        } else {
            SW_NC_get_dim_identifier(ncFileID, "bnds", &dimIDs[1], LogInfo);
        }
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }

        if (dimNum == vertInd) {
            if (!SW_NC_varExists(ncFileID, "vertical_bnds")) {

                create_vert_vars(
                    ncFileID,
                    dimIDs,
                    size,
                    varID,
                    hasConsistentSoilLayerDepths,
                    posVerticalInBnds,
                    lyrDepths,
                    deflateLevel,
                    LogInfo
                );
            }
        } else if (dimNum == timeInd) {
            if (!SW_NC_varExists(ncFileID, "time_bnds")) {
                create_time_vars(
                    ncFileID,
                    dimIDs,
                    size,
                    varID,
                    posTimeInBnds,
                    startYr,
                    startTime,
                    pd,
                    deflateLevel,
                    LogInfo
                );
            }
        }
    }
}

/**
@brief Concentrate the important output variable attributes
into one location to write out

@param[in] varInfo Attribute information on the current variable
    that will help create the attributes
@param[in] key Specifies what output key is currently being allocated
    (i.e., temperature, precipitation, etc.)
@param[in] pd Current output netCDF period
@param[in] varNum Designated variable placement within the list of output
    variable information
@param[out] resAtts Resulting attributes to write out
@param[in] sumType Sum type of the output key
@param[in] readinYName User-provided geographical y-axis name
@param[in] readinXName User-provided geographical x-axis name
@param[out] LogInfo Holds information on warnings and errors
*/
static int gather_var_attributes(
    char **varInfo,
    OutKey key,
    OutPeriod pd,
    int varNum,
    char *resAtts[],
    OutSum sumType,
    const char *readinYName,
    const char *readinXName,
    LOG_INFO *LogInfo
) {
    int fillSize = 0;
    int varIndex;
    int resSNP = 0;
    char cellRedef[MAX_FILENAMESIZE];
    char establOrginName[MAX_FILENAMESIZE];
    char coordsAtt[MAX_FILENAMESIZE];

    // Determine attribute 'original_name'
    if (key == eSW_Estab) {
        resSNP = snprintf(
            establOrginName,
            sizeof establOrginName,
            "%s__%s",
            SW_ESTAB,
            varInfo[VARNAME_INDEX]
        );

        if (resSNP < 0 || (unsigned) resSNP >= (sizeof establOrginName)) {
            LogError(
                LogInfo,
                LOGWARN,
                "attribute 'original_name' of variable '%s' was truncated.",
                varInfo[VARNAME_INDEX]
            );
        }

        resAtts[fillSize] = Str_Dup(establOrginName, LogInfo);
        if (LogInfo->stopRun) {
            return 0; // Exit function prematurely due to error
        }
    } else {
        resAtts[fillSize] = (char *) possKeys[key][varNum];
    }
    fillSize++;

    // Transfer the variable info into the result array (ignore the variable
    // name and dimensions)
    for (varIndex = LONGNAME_INDEX; varIndex <= CELLMETHOD_INDEX; varIndex++) {
        if (varIndex < OUTPUT_TYPE || varIndex > ADD_OFFSET) {
            resAtts[fillSize] = varInfo[varIndex];
            fillSize++;
        }
    }

    if (pd > eSW_Day) {
        resSNP = snprintf(
            cellRedef,
            sizeof cellRedef,
            "%s within days time: %s over days",
            resAtts[fillSize - 1],
            styp2longstr[sumType]
        );

        if (resSNP < 0 || (unsigned) resSNP >= (sizeof cellRedef)) {
            LogError(
                LogInfo,
                LOGWARN,
                "attribute 'cell_methods' of variable '%s' was truncated.",
                varInfo[VARNAME_INDEX]
            );
        }

        Str_ToLower(cellRedef, cellRedef);
        resAtts[fillSize - 1] = Str_Dup(cellRedef, LogInfo);
        if (LogInfo->stopRun) {
            return 0; // Exit function prematurely due to error
        }
    }

    /* Fill coordinates attribute */
    resSNP = snprintf(
        coordsAtt, MAX_FILENAMESIZE, "%s %s", readinYName, readinXName
    );
    if (resSNP < 0 || (unsigned) resSNP >= (sizeof coordsAtt)) {
        LogError(
            LogInfo,
            LOGWARN,
            "attribute 'coordinates' of variable '%s' was truncated.",
            varInfo[VARNAME_INDEX]
        );
    }

    resAtts[fillSize] = Str_Dup(coordsAtt, LogInfo);
    if (LogInfo->stopRun) {
        return 0; // Exit function prematurely due to error
    }
    fillSize++;

    if (key == eSW_Temp || key == eSW_SoilTemp) {
        resAtts[fillSize] = (char *) "temperature: on_scale";
        fillSize++;
    }

    return fillSize;
}

/**
@brief Get the time size for every output file but the last, then
    get the last time size; files [0, num out files - 1] have repeating
    time sizes

@param[in] outFileNames A list of size size [numFiles] holding all the file
names for the output files in the current key/pd
@param[in] numFiles Number of output files being created per output key
@param[in] expLastFileTimeSize Size of the expected number of values to
    write out to the last output file for every output period, only viable
    if output time is expanded, so we ignore any time after what we need
    to write out
@param[out] outKeyTimes An array of size "numFiles" to hold the time sizes
    for every output file for a specific output period
@param[out] LogInfo Holds information on warnings and errors
*/
static void store_time_sizes(
    char **outFileNames,
    unsigned int numFiles,
    size_t expLastFileTimeSize,
    size_t **outKeyTimes,
    LOG_INFO *LogInfo
) {
    int fileID = -1;
    unsigned int file;

    for (file = 0; file < numFiles; file++) {
        /* Assume if the file doesn't exist, that the time size is 0 */
        if (FileExists(outFileNames[file])) {
            (*outKeyTimes)[file] = expLastFileTimeSize;
            if (expLastFileTimeSize == 0 || file < numFiles - 1) {
                SW_NC_open_mode(
                    outFileNames[file], NC_NOWRITE, &fileID, LogInfo
                );
                checkJumpToLabel(LogInfo->stopRun, closeFile);

                SW_NC_get_dimlen_from_dimname(
                    fileID, "time", &((*outKeyTimes)[file]), LogInfo
                );
                checkJumpToLabel(LogInfo->stopRun, closeFile);

                nc_close(fileID);
                fileID = -1;
            }
        }
    }

closeFile:
    if (fileID > -1) {
        nc_close(fileID);
    }
}

/**
@brief Calculate the start file and number of files for each output period
to know which files to write out to

@param[in] numOutFiles Number of output files for each output key/period
@param[in] startFiles Output file to start writing in for each output period
@param[in] pdOutTimeSizes Holds "numOutFiles" output file running time size sum
to know which output file to write to for a set time size
@param[in] periodIndices Array of size SW_OUTNPERIODS holding the starting
indices for each output period
@param[in] nrow_OUT Number of output rows (time steps) to write
@param[out] numFiles Number of output files to write to in order to write
all outputs for this output call for every output period
@param[out] newStartIndices A list of size SW_OUTNPERIODS specifying the
expected index within the final write for a period within a single output
cycle

@return Flag specifying if the current output period is already written out
*/
static Bool get_num_out_files(
    IntU numOutFiles,
    const IntU startFile,
    const size_t pdOutTimeSizes[],
    const size_t periodIndex,
    const size_t nrow_OUT,
    IntU *numFiles,
    size_t *newStartIndices
) {
    IntU file;

    size_t totFileSizes;
    size_t timeSize;

    file = startFile;

    *numFiles = 1;

    if (file == numOutFiles) {
        return swTRUE;
    }

    totFileSizes = pdOutTimeSizes[file] - periodIndex;
    while (nrow_OUT > totFileSizes && file < numOutFiles - 1) {
        (*numFiles)++;
        file++;

        timeSize = pdOutTimeSizes[file];
        totFileSizes += timeSize;
    }

    if (*numFiles == 1) {
        *newStartIndices = periodIndex + nrow_OUT;
    } else {
        *newStartIndices = pdOutTimeSizes[file] - (totFileSizes - nrow_OUT);
    }

    if (pdOutTimeSizes[file] > 0) {
        *newStartIndices %= pdOutTimeSizes[file];
    } else {
        *newStartIndices = 0;
    }

    return swFALSE;
}

/**
@brief Collect the write & start dimensions/sizes for the current output slice

@param[in] isSimDomDiscrete Is simulation domain discrete (site-based)?
    Otherwise, the simulation domain is gridded.
@param[in] spatialCounts An array of size NC_DIMS holding the sizes of
each possible spatial dimension (site or latitude & longitude)
@param[in] spatialStarts An array of size NC_DIMS holding the starting
indices of the program's subdomain (eSW_InDomain)
@param[in] startTime Starting time index
@param[in] timeSize Number of time steps in current output slice
@param[in] nsl Number of soil layers
@param[in] npft Number of plant functional types
@param[out] count Array storing the output dimensions
@param[out] start Array storing the starting indices of the subdomain
to writeout
@param[out] countTotal Total size (count) of output values
 */
static void get_vardim_write_start_counts(
    Bool isSimDomDiscrete,
    const size_t spatialCounts[],
    const size_t spatialStarts[],
    const size_t startTime,
    size_t timeSize,
    IntUS nsl,
    IntUS npft,
    size_t count[],
    size_t start[],
    size_t *countTotal
) {
    const int maxNonSpatDims = 3;

    int dimIndex = 0;
    int loopDim;
    size_t countSizes[] = {timeSize, nsl, npft};
    size_t size;

    /* Zero all slots in start/count */
    memset(count, 0, sizeof(size_t) * MAX_NUM_DIMS);
    memset(start, 0, sizeof(size_t) * MAX_NUM_DIMS);

    *countTotal = 1;

    start[dimIndex] = startTime;
    for (loopDim = 0; loopDim < maxNonSpatDims; loopDim++) {
        size = countSizes[loopDim];

        if (size > 0) {
            count[dimIndex] = size;
            *countTotal *= size;
            dimIndex++;
        }
    }

    /*
       - Fill spatial indices with sizes within `count` (we write
            entire subdomain per run)
       - Fill starting spatial indices within `start` (conceptually
            the upper- and left-most site is the starting indices)
       - We assume here that the last dimension(s) are space
    */
    count[dimIndex] = spatialCounts[0];
    count[dimIndex + 1] = (isSimDomDiscrete) ? 0 : spatialCounts[1];

    start[dimIndex] = spatialStarts[0];
    start[dimIndex + 1] = (isSimDomDiscrete) ? 0 : spatialStarts[1];
}

/**
@brief Check that the dimensions within output netCDF files
match with expected program-known sizes

@param[in] fileName Name of output netCDF file
@param[in] varName Name of output netCDF variable
@param[in] ncFileID Output netCDF file ID
@param[in] varID Output netCDF variable ID
@param[in] expandSim Flag specifying if the simulation is being expanded
    from a previous full run
@param[in] timeSize Size of the expected time dimension
@param[in] pftSize Size of the expected vegetation types
@param[in] lyrSize Size of the expected layer size
@param[out] LogInfo Holds information on warnings and errors
*/
static void check_counts_against_vardim(
    const char *fileName,
    const char *varName,
    int ncFileID,
    int varID,
    Bool expandSim,
    size_t timeSize,
    size_t pftSize,
    size_t lyrSize,
    LOG_INFO *LogInfo
) {
    const int nTestDims = 3; // Ignore spatial dimensions
    const size_t possSizes[] = {timeSize, lyrSize, pftSize};
    const int timeIdx = 0;

    int possSizeIdx = 0;
    int dimIndex = 0;
    int ndimsp;
    int dimidsp[MAX_NUM_DIMS] = {0};
    char dimname[NC_MAX_NAME + 1];
    size_t ccheckSize = 0;

    /* Query number of dimensions of variable */
    if (nc_inq_varndims(ncFileID, varID, &ndimsp) != NC_NOERR) {
        LogError(
            LogInfo,
            LOGERROR,
            "%s / variable = %s: "
            "could not read number of dimensions.",
            fileName,
            varName
        );
    }
    checkReturn(LogInfo->stopRun);

    if (ndimsp > MAX_NUM_DIMS) {
        LogError(
            LogInfo,
            LOGERROR,
            "%s / variable = %s: "
            "found n = %d dimensions (more than maximum of %d).",
            fileName,
            varName,
            ndimsp,
            MAX_NUM_DIMS
        );
    }
    checkReturn(LogInfo->stopRun);

    /* Query dimension IDs associated with variable (skip space dimensions) */
    if (nc_inq_vardimid(ncFileID, varID, dimidsp) != NC_NOERR) {
        LogError(
            LogInfo,
            LOGERROR,
            "%s / variable = %s: "
            "could not read name of dimension identifiers.",
            fileName,
            varName
        );
    }
    checkReturn(LogInfo->stopRun);

    /* Query sizes of all non-space dimensions and check that counts match */
    for (possSizeIdx = 0; possSizeIdx < nTestDims; possSizeIdx++) {
        if (possSizes[possSizeIdx] > 0) {
            SW_NC_get_dimlen_from_dimid(
                ncFileID, dimidsp[dimIndex], &ccheckSize, LogInfo
            );
            checkReturn(LogInfo->stopRun);

            if (possSizes[possSizeIdx] != ccheckSize &&
                (possSizeIdx != timeIdx ||
                 (!expandSim ||
                  (expandSim && possSizes[possSizeIdx] > ccheckSize)))) {

                if (nc_inq_dimname(ncFileID, dimidsp[dimIndex], dimname) !=
                    NC_NOERR) {
                    LogError(
                        LogInfo,
                        LOGERROR,
                        "%s / variable = %s: "
                        "could not read name of dimension %d.",
                        fileName,
                        varName,
                        dimidsp[dimIndex]
                    );
                }
                checkReturn(LogInfo->stopRun);

                LogError(
                    LogInfo,
                    LOGERROR,
                    "%s / variable = %s: "
                    "provided value (%zu) does not match expected "
                    "size of dimension '%s' (%zu).",
                    fileName,
                    varName,
                    possSizes[possSizeIdx],
                    dimname,
                    ccheckSize
                );
            }
            checkReturn(LogInfo->stopRun);

            dimIndex++;
        }
    }
}

/**
@brief NetCDF type of an output variable

@param[in] typeStr Type of output variable as specified in
    `SW2_netCDF_output_variables.tsv` ("short", "integer", or "double")

@return `NC_SHORT`, `NC_INT`, or `NC_DOUBLE`
*/
static nc_type get_outvar_nctype(const char *typeStr) {
    if (Str_CompareI((char *) typeStr, (char *) "short") == 0) {
        return NC_SHORT;
    }

    if (Str_CompareI((char *) typeStr, (char *) "integer") == 0) {
        return NC_INT;
    }

    return NC_DOUBLE;
}

/**
@brief Check that packing of an existing output variable matches the
current settings

Type, `_FillValue`, and (for packed types) `scale_factor` and `add_offset`
of the existing variable must match what would be written for a new file;
otherwise, values written by this run would be unpacked incorrectly by readers.
Reports an error if they differ.

@param[in] fileName Name of existing output file (used in messages)
@param[in] varName Name of output variable (used in messages)
@param[in] ncFileID Identifier of existing output file (opened for reading)
@param[in] varID Identifier of the variable within the file
@param[in] expType Expected netCDF type of the variable
@param[in] expScale Expected value of `scale_factor` (packed types only)
@param[in] expOffset Expected value of `add_offset` (packed types only)
@param[out] LogInfo Holds information on warnings and errors
*/
static void check_outvar_packing(
    const char *fileName,
    const char *varName,
    int ncFileID,
    int varID,
    nc_type expType,
    double expScale,
    double expOffset,
    LOG_INFO *LogInfo
) {
    const double relTol = 1e-12;

    nc_type fileType = NC_NAT;
    short fillShort = 0;
    int fillInt = 0;
    double fillDouble = 0.;
    double scale = 0.;
    double offset = 0.;
    Bool isSame = swTRUE;

    if (nc_inq_vartype(ncFileID, varID, &fileType) != NC_NOERR) {
        LogError(
            LogInfo,
            LOGERROR,
            "Could not read the type of variable '%s' in file '%s'.",
            varName,
            fileName
        );
        return; // Exit function prematurely due to error
    }

    if (fileType != expType) {
        LogError(
            LogInfo,
            LOGERROR,
            "Variable '%s' in existing file '%s' has a different type than "
            "requested; packing must not change when a run is continued or "
            "extended.",
            varName,
            fileName
        );
        return; // Exit function prematurely due to error
    }

    switch (expType) {
    case NC_SHORT:
        isSame = (nc_get_att_short(ncFileID, varID, "_FillValue", &fillShort) ==
                      NC_NOERR &&
                  fillShort == SW_NC_PACKED_FILL_SHORT) ?
                     swTRUE :
                     swFALSE;
        break;

    case NC_INT:
        isSame = (nc_get_att_int(ncFileID, varID, "_FillValue", &fillInt) ==
                      NC_NOERR &&
                  fillInt == SW_NC_PACKED_FILL_INT) ?
                     swTRUE :
                     swFALSE;
        break;

    default:
        isSame =
            (nc_get_att_double(ncFileID, varID, "_FillValue", &fillDouble) ==
                 NC_NOERR &&
             EQ(fillDouble, NC_FILL_DOUBLE)) ?
                swTRUE :
                swFALSE;
        break;
    }

    if (isSame && expType != NC_DOUBLE) {
        isSame = (nc_get_att_double(ncFileID, varID, "scale_factor", &scale) ==
                      NC_NOERR &&
                  nc_get_att_double(ncFileID, varID, "add_offset", &offset) ==
                      NC_NOERR &&
                  fabs(scale - expScale) <= relTol * fabs(expScale) &&
                  fabs(offset - expOffset) <=
                      relTol * fmax(fabs(expOffset), fabs(expScale))) ?
                     swTRUE :
                     swFALSE;
    }

    if (!isSame) {
        LogError(
            LogInfo,
            LOGERROR,
            "Packing attributes ('_FillValue', 'scale_factor', 'add_offset') "
            "of variable '%s' in existing file '%s' differ from the current "
            "settings (SW2_netCDF_output_variables.tsv); they must not change "
            "when a run is continued or extended.",
            varName,
            fileName
        );
    }
}

/**
@brief Wrapper function to check within netCDF output files that all
variable dimensions are as expected

All files must be checked because the positions at which values are written
depend on the time sizes of all earlier files (see
SW_NCOUT_init_write_positions()). Files with an expected time size of 0 are
skipped because they are not created.

@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
temporal/spatial information for a set of simulation runs
@param[in] SW_PathOutputs Struct of type SW_PATH_OUTPUTS which
holds basic information about output files and values
@param[in] baseTime Base number of output periods in a year
    (e.g., 60 months in 5 years, or 731 days in 1980-1981)
@param[in] yearOffset Increment of output file years
@param[in] outKey Target output key to test the file(s) of
@param[in] outPd Target output period to test the file(s) of
@param[in] numDaysInMonth Number of days in each month of the last
year of the simulation
@param[in] cumDaysInMonth Running sum of total days at the end of
each month of the last year of simulation
@param[out] LogInfo Holds information on warnings and errors
*/
static void check_output_file_vars(
    SW_DOMAIN *SW_Domain,
    SW_PATH_OUTPUTS *SW_PathOutputs,
    unsigned int baseTime,
    unsigned int yearOffset,
    int outKey,
    int outPd,
    TimeInt numDaysInMonth[],
    TimeInt cumDaysInMonth[],
    LOG_INFO *LogInfo
) {
    SW_OUT_DOM *OutDom = &SW_Domain->OutDom;

    const unsigned int endyr = SW_Domain->endyr;
    const unsigned int lastFile = SW_PathOutputs->numOutFiles;
    const Bool trimOutput = SW_Domain->OutDom.netCDFOutput.trimOutToSimTime;

    char ***varInfo;

    unsigned int rangeStart = SW_Domain->startyr;
    unsigned int rangeEnd;

    unsigned int file;
    int var;

    int ncFileID = -1;

    size_t expectedTimeSize;

    for (file = 0; file < lastFile; file++) {
        rangeEnd = rangeStart + yearOffset;
        rangeEnd = (rangeEnd > endyr && trimOutput) ? endyr + 1 : rangeEnd;

        expectedTimeSize = SW_NCOUT_calc_timeSize(
            SW_Domain,
            rangeStart,
            rangeEnd,
            baseTime,
            SW_Domain->OutDom.netCDFOutput.trimOutToSimTime,
            outPd,
            numDaysInMonth,
            cumDaysInMonth
        );

        for (var = 0; var < OutDom->nvar_OUT[outKey] && expectedTimeSize > 0;
             var++) {
            if (OutDom->netCDFOutput.reqOutputVars[outKey][var] &&
                OutDom->netCDFOutput.activeOutPeriod[outKey][var][outPd]) {

                varInfo = OutDom->netCDFOutput.outputVarInfo[outKey];

                SW_NC_open_mode(
                    SW_PathOutputs->ncOutFiles[outKey][outPd][file],
                    NC_NOWRITE,
                    &ncFileID,
                    LogInfo
                );
                checkReturn(LogInfo->stopRun);

                check_counts_against_vardim(
                    SW_PathOutputs->ncOutFiles[outKey][outPd][file],
                    varInfo[var][VARNAME_INDEX],
                    ncFileID,
                    SW_PathOutputs->ncOutVarIDs[outKey][var][outPd],
                    SW_Domain->OutDom.netCDFOutput.expandFromPrevRun,
                    expectedTimeSize,
                    SW_Domain->OutDom.npft_OUT[outKey][var],
                    SW_Domain->OutDom.nsl_OUT[outKey][var],
                    LogInfo
                );
                checkJumpToLabel(LogInfo->stopRun, closeFile);

                check_outvar_packing(
                    SW_PathOutputs->ncOutFiles[outKey][outPd][file],
                    varInfo[var][VARNAME_INDEX],
                    ncFileID,
                    SW_PathOutputs->ncOutVarIDs[outKey][var][outPd],
                    get_outvar_nctype(varInfo[var][OUTPUT_TYPE]),
                    OutDom->netCDFOutput.scaleFactors[outKey][var],
                    OutDom->netCDFOutput.addOffsets[outKey][var],
                    LogInfo
                );
                checkJumpToLabel(LogInfo->stopRun, closeFile);

                nc_close(ncFileID);
                ncFileID = -1;
            }
        }

        rangeStart = rangeEnd;
    }

closeFile:
    if (ncFileID > -1) {
        nc_close(ncFileID);
    }
}

/**
@brief Get the identifiers of variables within output files

@param[in] outputVarInfo A list of a key's output variable information that
    will be used to get the variable name
@param[in] numVars Number of variables created within an output key
@param[in] outNames List of all netCDF output file names
@param[in] pd Current output period
@param[out] ncOutVarIDs A list of size SW_OUTNKEYS holding lists of output
    variable IDs for each output period
@param[out] LogInfo Holds information on warnings and errors
*/
static void get_outvar_ids(
    char ***outputVarInfo,
    IntUS numVars,
    char **outNames,
    OutPeriod pd,
    int **ncOutVarIDs,
    LOG_INFO *LogInfo
) {
    const int firstOutFile = 0;
    char *varName;
    int var;
    int fileID = -1;

    for (var = 0; var < numVars && FileExists(outNames[firstOutFile]); var++) {
        varName = outputVarInfo[var][VARNAME_INDEX];

        SW_NC_open_mode(outNames[firstOutFile], NC_NOWRITE, &fileID, LogInfo);
        checkReturn(LogInfo->stopRun);

        if (SW_NC_varExists(fileID, varName)) {
            SW_NC_get_var_identifier(
                fileID, varName, &ncOutVarIDs[var][pd], LogInfo
            );
        }
        checkJumpToLabel(LogInfo->stopRun, closeFile);

        nc_close(fileID);
        fileID = -1;
    }

closeFile:
    if (fileID > -1) {
        nc_close(fileID);
    }
}

/**
@brief Get the size of the time and space chunks of an existing output file

All variables of an output file are created with the same time and space chunks;
this uses the first requested variable. "time" is the first dimension of
output variables and the space dimensions are the last ones.

@param[in] fileID Identifier of the open output netCDF file
@param[in] OutDom Struct of type SW_OUT_DOM that holds output
    information that do not change throughout simulation runs
@param[in] key Output key
@param[in] pd Output period
@param[in] nSpaceDims Number of space dimensions: 1 (sites) or 2 (grid)
@param[out] fileChunks Size of the chunks (array of length 1 + NC_DIMS): time
    and sites, or time, latitude/y, and longitude/x; 0 if not used, if the
    file is not chunked, or if the variable is missing (missing variables are an
    error, see check_output_file_vars())
*/
static void get_file_chunks(
    int fileID,
    const SW_OUT_DOM *OutDom,
    int key,
    OutPeriod pd,
    int nSpaceDims,
    size_t fileChunks[]
) {
    size_t chunkSizes[MAX_NUM_DIMS] = {0};
    char **varInfo;
    int varID = -1;
    int nDims = 0;
    int storage = NC_CONTIGUOUS;
    int var;
    int dim;

    for (dim = 0; dim < 1 + NC_DIMS; dim++) {
        fileChunks[dim] = 0;
    }

    for (var = 0; var < OutDom->nvar_OUT[key]; var++) {
        if (OutDom->netCDFOutput.reqOutputVars[key][var] &&
            OutDom->netCDFOutput.activeOutPeriod[key][var][pd]) {

            varInfo = OutDom->netCDFOutput.outputVarInfo[key][var];

            if (nc_inq_varid(fileID, varInfo[VARNAME_INDEX], &varID) ==
                    NC_NOERR &&
                nc_inq_varndims(fileID, varID, &nDims) == NC_NOERR &&
                nDims > nSpaceDims && nDims <= MAX_NUM_DIMS &&
                nc_inq_var_chunking(fileID, varID, &storage, chunkSizes) ==
                    NC_NOERR &&
                storage == NC_CHUNKED) {

                fileChunks[0] = chunkSizes[0];
                for (dim = 0; dim < nSpaceDims; dim++) {
                    fileChunks[1 + dim] = chunkSizes[nDims - nSpaceDims + dim];
                }
            }

            return;
        }
    }
}

/**
@brief Create and fill a new output netCDF file

\p hasConsistentSoilLayerDepths determines if vertical dimension (soil depth)
is represented by
    - soil layer depths (if entire domain has the same soil layer profile)
    - soil layer number (if soil layer profile varies across domain)

@param[in] OutDom Struct of type SW_OUT_DOM that holds output
    information that do not change throughout simulation runs
@param[in] uTimeDim Flag specifying if the time dimension for the
    output file will be unlimited
@param[in] latLonChunkSize A list of size NC_DIMS that holds the
chunking information for latitude and longitude or just sites
@param[in] timeChunkSize Size of the temporal dimension chunk size
@param[in] domFile Domain netCDF file name
@param[in] isSimDomDiscrete Is simulation domain discrete (site-based)?
    Otherwise, the simulation domain is gridded.
@param[in] newFileName Name of the new file that will be created
@param[in] key Specifies what output key is currently being allocated
    (i.e., temperature, precipitation, etc.)
@param[in] pd Current output netCDF period
@param[in] nVar Number of variables available for current output key
@param[in] nvar_OUT Number of output variables (array of length
SW_OUTNPERIODS).
@param[in] nsl Number of output soil layer per variable
    (array of size SW_OUTNMAXVARS).
@param[in] npft Number of output vegtypes per variable
    (array of size SW_OUTNMAXVARS).
@param[in] hasConsistentSoilLayerDepths Flag indicating if all simulation
    run within domain have identical soil layer depths
    (though potentially variable number of soil layers)
@param[in] lyrDepths Depths of soil layers (cm)
@param[in] originTimeSize Original "time" dimension size (that will
    not be overwritten in the function)
@param[in] startYr Start year of the simulation
@param[in] baseCalendarYear First year of the entire simulation
@param[in,out] startTime Start number of days when dealing with
    years between netCDF files (returns updated value)
@param[in] deflateLevel Level of deflation that will be used for the created
variable
@param[in] yName User-provided latitude/y name
@param[in] xName User-provided longitude/x name
@param[out] newFileID New identifer for the newly created output file
@param[out] LogInfo Holds information on warnings and errors
*/
static void create_output_file(
    SW_OUT_DOM *OutDom,
    Bool uTimeDim,
    size_t latLonChunkSize[],
    size_t timeChunkSize,
    const char *domFile,
    Bool isSimDomDiscrete,
    const char *newFileName,
    OutKey key,
    OutPeriod pd,
    int nVar,
    IntUS nsl[],
    IntUS npft[],
    Bool hasConsistentSoilLayerDepths,
    double lyrDepths[],
    unsigned int originTimeSize,
    unsigned int startYr,
    int baseCalendarYear,
    double *startTime,
    int deflateLevel,
    const char *yName,
    const char *xName,
    int *newFileID,
    LOG_INFO *LogInfo
) {
    const Bool useDefaultChunking = swFALSE;
    const Bool addFillValAtt = swTRUE;

    int index;
    char frequency[10];
    const char *attNames[] = {
        "original_name",
        "long_name",
        "comment",
        "units",
        "cell_methods",
        "coordinates",
        "units_metadata"
    };
    char *attVals[MAX_NATTS] = {NULL};
    OutSum sumType = OutDom->sumtype[key];

    int numAtts = 0;
    nc_type varType;
    const int nameAtt = 0;
    const int coordAttInd = 5;
    double scaleFactor;
    double addOffset;

    int cellMethAttInd = 0;
    char *varName;
    char **varInfo;

    /* If SWMPI is not enabled, then this is not used in
       `SW_NC_create_template()` */
    Bool openInPar = swFALSE;
    const Bool isInput = swFALSE;

    (void) sw_memccpy(frequency, (char *) pd2longstr[pd], '\0', 10);
    Str_ToLower(frequency, frequency);

    // Create a new output file - if this function is called,
    // it means it did not already exist
    SW_NC_create_template(
        isSimDomDiscrete,
        domFile,
        newFileName,
        newFileID,
        isInput,
        frequency,
        openInPar,
        LogInfo
    );
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }

    // Add output variables
    for (index = 0; index < nVar; index++) {
        if (OutDom->netCDFOutput.reqOutputVars[key][index] &&
            OutDom->netCDFOutput.activeOutPeriod[key][index][pd]) {

            varInfo = OutDom->netCDFOutput.outputVarInfo[key][index];
            varName =
                OutDom->netCDFOutput.outputVarInfo[key][index][VARNAME_INDEX];

            numAtts = gather_var_attributes(
                varInfo, key, pd, index, attVals, sumType, yName, xName, LogInfo
            );
            if (LogInfo->stopRun) {
                return; // Exit function prematurely due to error
            }

            varType = get_outvar_nctype(
                OutDom->netCDFOutput.outputVarInfo[key][index][OUTPUT_TYPE]
            );

            scaleFactor = OutDom->netCDFOutput.scaleFactors[key][index];
            addOffset = OutDom->netCDFOutput.addOffsets[key][index];

            SW_NC_create_full_var(
                newFileID,
                isSimDomDiscrete,
                uTimeDim,
                varType,
                originTimeSize,
                nsl[index],
                npft[index],
                latLonChunkSize[0],
                latLonChunkSize[1],
                timeChunkSize,
                varName,
                attNames,
                (const char **) attVals,
                numAtts,
                hasConsistentSoilLayerDepths,
                OutDom->netCDFOutput.posVerticalInBnds,
                lyrDepths,
                OutDom->netCDFOutput.posTimeInBnds,
                startTime,
                scaleFactor,
                addOffset,
                baseCalendarYear,
                startYr,
                pd,
                deflateLevel,
                yName,
                xName,
                OutDom->netCDFOutput.siteName,
                coordAttInd,
                useDefaultChunking,
                addFillValAtt,
                LogInfo
            );
            nc_sync(*newFileID);

            if (pd > eSW_Day) {
                if (*newFileID > -1) {
                    // new file was created
                    cellMethAttInd = (key == eSW_Temp || key == eSW_SoilTemp) ?
                                         numAtts - 3 :
                                         numAtts - 2;
                }
                if (!isnull(attVals[cellMethAttInd])) {
                    free(attVals[cellMethAttInd]);
                    attVals[cellMethAttInd] = NULL;
                }
            }
            if (key == eSW_Estab && !isnull(attVals[nameAtt])) {
                free(attVals[nameAtt]);
                attVals[nameAtt] = NULL;
            }
            if (!isnull(attVals[coordAttInd])) {
                free(attVals[coordAttInd]);
                attVals[coordAttInd] = NULL;
            }
            if (LogInfo->stopRun && FileExists(newFileName)) {
                return;
            }
        }
    }
}

/**
@brief Allocate memory, convert and store read-in scale factor and
add offsets for output variables

@param[in,out] OutDom Struct of type SW_OUT_DOM that holds output
information that do not change throughout simulation runs; return
with allocated scale factor and add offset arrays
@param[out] scaleFactors A list of size SW_OUTNKEYS holding lists of scale
factors for each output variable
@param[out] addOffsets A list of size SW_OUTNKEYS holding lists of add offsets
    for each output variable
@param[out] LogInfo Holds information on warnings and errors
*/
static void store_scale_add_attributes(SW_OUT_DOM *OutDom, LOG_INFO *LogInfo) {
    char *funcName = (char *) "store_scale_add_attributes()";
    int key;
    IntUS var;
    char *type;
    char *varName;

    char *scaleFactor;
    char *addOffset;

    ForEachOutKey(key) {
        if (!OutDom->use[key]) {
            continue;
        }

        OutDom->netCDFOutput.scaleFactors[key] = (double *) Mem_Malloc(
            OutDom->nvar_OUT[key] * sizeof(double), funcName, LogInfo
        );
        checkReturn(LogInfo->stopRun);

        OutDom->netCDFOutput.addOffsets[key] = (double *) Mem_Malloc(
            OutDom->nvar_OUT[key] * sizeof(double), funcName, LogInfo
        );
        checkReturn(LogInfo->stopRun);

        for (var = 0; var < OutDom->nvar_OUT[key]; var++) {
            if (!OutDom->netCDFOutput.reqOutputVars[key][var]) {
                continue;
            }

            scaleFactor =
                OutDom->netCDFOutput.outputVarInfo[key][var][SCALE_FACTOR];
            addOffset =
                OutDom->netCDFOutput.outputVarInfo[key][var][ADD_OFFSET];

            OutDom->netCDFOutput.scaleFactors[key][var] =
                sw_strtod(scaleFactor, funcName, LogInfo);
            checkReturn(LogInfo->stopRun);

            OutDom->netCDFOutput.addOffsets[key][var] =
                sw_strtod(addOffset, funcName, LogInfo);
            checkReturn(LogInfo->stopRun);

            type = OutDom->netCDFOutput.outputVarInfo[key][var][OUTPUT_TYPE];
            varName =
                OutDom->netCDFOutput.outputVarInfo[key][var][VARNAME_INDEX];

            if (EQ(OutDom->netCDFOutput.scaleFactors[key][var], 0.0)) {
                LogError(
                    LogInfo,
                    LOGERROR,
                    "Scale factor cannot be 0 (Variable: %s).",
                    varName
                );
            } else if (Str_CompareI(type, (char *) "double") != 0 &&
                       Str_CompareI(type, (char *) "short") != 0 &&
                       Str_CompareI(type, (char *) "integer") != 0) {

                LogError(
                    LogInfo,
                    LOGERROR,
                    "Invalid target type for output variable '%s'. "
                    "Valid types are 'double', 'short', or 'integer'.",
                    varName
                );
            }
            if (LogInfo->stopRun) {
                return;
            }
        }
    }
}

/**
@brief Convert all output values (type double) to the target packed (if
enabled) type (short or integer)

Note: If a value (type double) is outside the valid representation of
the destination type (short or integer) i.e., without wrap around, set
the output value to be the fill value for the respective output type.
The fill value is the minimum of the destination type
(#SW_NC_PACKED_FILL_SHORT, #SW_NC_PACKED_FILL_INT);
thus, the range of valid packed values starts one above the fill value.

@param[in] type Target type to convert to (short or integer)
@param[in] nVals Number of values to convert
@param[in] scale_factor Scale factor to use for conversion
@param[in] add_offset Add offset to use for conversion
@param[in] doubleVals Array of type double holding the values to convert
@param[out] shortVals Array of type short to hold the converted values
@param[out] intVals Array of type integer to hold the converted values
*/
static void pack_output_values(
    char *type,
    size_t nVals,
    double scale_factor,
    double add_offset,
    double *doubleVals,
    short *shortVals,
    int *intVals
) {
    // Range of valid packed values excludes the fill value
    const double minValidShort = (double) SW_NC_PACKED_FILL_SHORT + 1.;
    const double maxValidShort = (double) NC_MAX_SHORT;
    const double minValidInt = (double) SW_NC_PACKED_FILL_INT + 1.;
    const double maxValidInt = (double) NC_MAX_INT;

    size_t index;
    double valToPack;
    double nearInt;
    Bool valOutOfBnds;

    if (Str_CompareI(type, (char *) "short") == 0) {
        for (index = 0; index < nVals; index++) {
            shortVals[index] = SW_NC_PACKED_FILL_SHORT;

            if (!EQ(doubleVals[index], NC_FILL_DOUBLE)) {
                valToPack = (doubleVals[index] - add_offset) / scale_factor;
                nearInt = nearbyint(valToPack);

                // nearInt is integer-valued: compare exactly
                valOutOfBnds =
                    (Bool) (nearInt < minValidShort ||
                            nearInt > maxValidShort || isnan(nearInt));

                shortVals[index] =
                    (short) (!valOutOfBnds ? nearInt : shortVals[index]);
            }
        }
    } else if (Str_CompareI(type, (char *) "integer") == 0) {
        for (index = 0; index < nVals; index++) {
            intVals[index] = SW_NC_PACKED_FILL_INT;

            if (!EQ(doubleVals[index], NC_FILL_DOUBLE)) {
                valToPack = (doubleVals[index] - add_offset) / scale_factor;
                nearInt = nearbyint(valToPack);

                // nearInt is integer-valued: compare exactly
                valOutOfBnds = (Bool) (nearInt < minValidInt ||
                                       nearInt > maxValidInt || isnan(nearInt));

                intVals[index] =
                    (int) (!valOutOfBnds ? nearInt : intVals[index]);
            }
        }
    }
}

/**
@brief Allocate memory to hold the flags for each output variable that
specifies if a specific output period will be written

@param[in,out] activeOutPeriod A list of size SW_OUTNKEYS holding lists of
    flags for each output variable that specifies if an output period
    will be written
@param[in] nVar Number of variables in output key
@param[out] LogInfo Holds information on warnings and errors
*/
static void alloc_activeOutPd(
    Bool ***activeOutPeriod, int nVar, LOG_INFO *LogInfo
) {
    OutPeriod pd;

    int var;

    *activeOutPeriod = (Bool **) Mem_Malloc(
        nVar * sizeof(Bool *), "SW_NC_alloc_uconv()", LogInfo
    );
    checkReturn(LogInfo->stopRun);

    for (var = 0; var < nVar; var++) {
        (*activeOutPeriod)[var] = (Bool *) Mem_Malloc(
            SW_OUTNPERIODS * sizeof(Bool), "SW_NC_alloc_uconv()", LogInfo
        );
        checkReturn(LogInfo->stopRun);

        ForEachOutPeriod(pd) { (*activeOutPeriod)[var][pd] = swFALSE; }
    }
}

/**
@brief Set enabled output period flag(s) for an output variable

@param[in] activeStr String containing the characters specifying which
output periods to enable
@param[in] varName Name of the variable that was read-in from output
information file
@param[in] key Current output key getting the active output periods of
@param[in] use_OutPeriod Describes which time period is currently active from
text input file, not necessarily nc-related
@param[out] pdHasActiveVar Specifies if an output key/period has at least one
active output variable
@param[out] activeOutPds A list of size SW_OUTNPERIODS holding flags for
an output variable that specifies if an output period will be written
@param[out] activeVar Pointer to variable specifying if the variable is
active based on if there's at least one active output period
@param[out] LogInfo Holds information on warnings and errors
*/
static void set_active_out_periods(
    const char *activeStr,
    char *varName,
    OutKey key,
    const Bool use_OutPeriod[],
    Bool pdHasActiveVar[],
    Bool *activeOutPds,
    Bool *activeVar,
    LOG_INFO *LogInfo
) {
    const int numPossVals = 5;
    const char possVals[] = {'d', 'w', 'm', 's', 'y'};

    size_t strLen = strlen(activeStr);
    size_t index;
    size_t setIdx;
    int checkIdx;
    Bool valid;

    char testChar;
    IntU nValidChars = 0;

    for (index = 0; index < strLen; index++) {
        testChar =
            (char) ((activeStr[index] >= 'A' && activeStr[index] <= 'Z') ?
                        tolower(activeStr[index]) :
                        activeStr[index]);

        valid = swFALSE;
        for (checkIdx = 0; checkIdx < numPossVals; checkIdx++) {
            valid = (Bool) (valid || possVals[checkIdx] == testChar);
        }

        if (valid) {
            setIdx = 0;
            while (setIdx < SW_OUTNPERIODS && testChar != possVals[setIdx]) {
                setIdx++;
            }

            activeOutPds[setIdx] = pdHasActiveVar[setIdx] = swTRUE;
            nValidChars++;

            if (!use_OutPeriod[setIdx]) {
                LogError(
                    LogInfo,
                    LOGERROR,
                    "Key '%s' has enabled output period in output .tsv file "
                    "while not enabled in output setup .in file.",
                    key2str[key]
                );

                return;
            }
        } else {
            LogError(
                LogInfo,
                LOGWARN,
                "Ignoring invalid character in active output period column "
                "('%c' out of '%s')",
                activeStr[index],
                activeStr
            );
        }
    }

    *activeVar = (Bool) (nValidChars > 0);
    if (nValidChars == 0) {
        LogError(
            LogInfo,
            LOGWARN,
            "No valid characters in active output period column (%s). "
            "Turning off variable '%s'.",
            activeStr,
            varName
        );
    }
}

/**
@brief Add to the "time" and
    "time_bnds" variables that exist within an output file with an
    unlimited(NC_UNLIMITED) time dimension

The number of existing time steps is determined for each file: if a previous
run was stopped while it extended output files, then only some of the files
contain the additional time steps. The new time values are the same for all
files of an output period and are calculated only once.

@param[in] ncFileID NetCDF file ID we will expand the "time"/"time_bnds"
    values of
@param[in] pd Current output period for output files being modified
@param[in] startYr Start year of the simulation
@param[in] posTimeInBnds Position of time coordinate values relative to bounds
@param[in,out] startTime Start number of days when dealing with
    years between netCDF files (returns updated value)
@param[in] timeSize Total time size for the output period being added to
@param[in,out] newTimeVals Array of size "timeSize" holding the new time
    values to add to the output file; allocated and calculated if NULL
@param[in,out] newTimeBndsVals Array of size "timeSize * 2" holding the new
    time bounds values to add to the output file; allocated and calculated if
    `newTimeVals` is NULL
@param[out] LogInfo Holds information on warnings and errors
*/
static void add_new_temp_to_unlimited(
    int ncFileID,
    OutPeriod pd,
    unsigned int startYr,
    int posTimeInBnds,
    double startTime,
    size_t timeSize,
    double **newTimeVals,
    double **newTimeBndsVals,
    LOG_INFO *LogInfo
) {
    const char *nullName = NULL;
    const size_t nBndsPerTime = 2;
    const Bool calcTimeBeforeSim = swFALSE;
    int timeID = -1;
    int timeBndsID = -1;
    size_t timeDimSize = 0;

    size_t start[] = {0, 0};
    size_t count[] = {0, 0};

    SW_NC_get_var_identifier(ncFileID, "time", &timeID, LogInfo);
    checkReturn(LogInfo->stopRun);

    SW_NC_get_var_identifier(ncFileID, "time_bnds", &timeBndsID, LogInfo);
    checkReturn(LogInfo->stopRun);

#if defined(SWMPI)
    SW_NC_toggle_par_access(ncFileID, timeID, NC_COLLECTIVE, LogInfo);
    checkReturn(LogInfo->stopRun);

    SW_NC_toggle_par_access(ncFileID, timeBndsID, NC_COLLECTIVE, LogInfo);
    checkReturn(LogInfo->stopRun);
#endif

    SW_NC_get_dimlen_from_dimname(ncFileID, "time", &timeDimSize, LogInfo);
    checkReturn(LogInfo->stopRun);

    if (timeDimSize > timeSize) {
        LogError(
            LogInfo,
            LOGERROR,
            "Restarting from cache file has fewer time steps to simulate "
            "than previous run (before: %zu | now: %zu).",
            timeDimSize,
            timeSize
        );
        return;
    }

    if (isnull(*newTimeVals)) {
        *newTimeVals = (double *) Mem_Malloc(
            sizeof(double) * timeSize, "add_new_temp_to_unlimited", LogInfo
        );
        checkReturn(LogInfo->stopRun);

        *newTimeBndsVals = (double *) Mem_Malloc(
            sizeof(double) * timeSize * nBndsPerTime,
            "add_new_temp_to_unlimited",
            LogInfo
        );
        checkReturn(LogInfo->stopRun);

        SW_NCOUT_calc_numTimeDays(
            timeSize,
            pd,
            startYr,
            posTimeInBnds,
            calcTimeBeforeSim,
            *newTimeBndsVals,
            *newTimeVals,
            &startTime
        );
    }

    start[0] = timeDimSize;
    count[0] = timeSize - timeDimSize;
    SW_NC_write_vals(
        &timeID,
        ncFileID,
        nullName,
        &(*newTimeVals)[timeDimSize],
        start,
        count,
        LogInfo
    );
    checkReturn(LogInfo->stopRun);

    count[1] = nBndsPerTime;
    SW_NC_write_vals(
        &timeBndsID,
        ncFileID,
        nullName,
        &(*newTimeBndsVals)[timeDimSize * nBndsPerTime],
        start,
        count,
        LogInfo
    );
}

/**
@brief Check that the time axis of an existing output file starts at the
expected time

Values are written by position; thus, a time axis that starts at another time
(e.g., a different base calendar year) would assign wrong dates to them.
Reports an error if the start times differ.

@param[in] fileName Name of existing output file (used in messages)
@param[in] ncFileID Identifier of existing output file
@param[in] expStartTime Expected start of the first time step
    [days since January 1 of the base calendar year]
@param[in] baseCalendarYear First year of the entire simulation
    (used in messages)
@param[out] LogInfo Holds information on warnings and errors
*/
static void check_output_file_startTime(
    const char *fileName,
    int ncFileID,
    double expStartTime,
    int baseCalendarYear,
    LOG_INFO *LogInfo
) {
    const size_t firstBound[] = {0, 0};
    int varID = -1;
    double fileStartTime = 0.;

    SW_NC_get_single_val(
        ncFileID, &varID, "time_bnds", firstBound, &fileStartTime, LogInfo
    );
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }

    if (!EQ(fileStartTime, expStartTime)) {
        LogError(
            LogInfo,
            LOGERROR,
            "Time axis starts at %.1f instead of %.1f days since %d-01-01 "
            "in existing output file '%s'.",
            fileStartTime,
            expStartTime,
            baseCalendarYear,
            fileName
        );
    }
}

/* =================================================== */
/*             Global Function Definitions             */
/* --------------------------------------------------- */

/**
@brief Handle packed arrays for output variables by finding the most
a single output array would need when outputting (allocate) to take up
as little memory as possible, or free the allocated memory

@param[in] allocate Flag indicating if memory should be allocated
    (swTRUE) or freed (swFALSE)
@param[in] OutDom Struct of type SW_OUT_DOM that holds output
    information that do not change throughout simulation runs
@param[in] nP_OUT Total number of bytes to be written out within each
output key/period given one site
@param[out] tempShortVals Pointer to the temporary array of shorts will be
allocated to
@param[out] tempIntVals Pointer to the temporary array of integers will be
allocated to
@param[out] LogInfo Holds information on warnings and errors
*/
void SW_NCOUT_handle_packed_arrs(
    Bool allocate,
    SW_OUT_DOM *OutDom,
    size_t nP_OUT[][SW_OUTNPERIODS],
    short **tempShortVals,
    int **tempIntVals,
    LOG_INFO *LogInfo
) {
    const char *funcName = "SW_NCOUT_handle_packed_arrs()";
    size_t maxSize = 0;
    size_t nElem = 0;
    int key;
    int pd;

    if (allocate) {
        ForEachOutKey(key) {
            if (!OutDom->use[key]) {
                continue;
            }

            ForEachOutPeriod(pd) {
                if (!OutDom->netCDFOutput.outPdHasActVar[key][pd]) {
                    continue;
                }

                nElem = nP_OUT[key][pd] * OutDom->nrow_OUT[key][pd];
                if (nElem > maxSize) {
                    maxSize = nElem;
                }
            }
        }

        *tempShortVals =
            (short *) Mem_Malloc(maxSize * sizeof(short), funcName, LogInfo);
        checkReturn(LogInfo->stopRun);

        *tempIntVals =
            (int *) Mem_Malloc(maxSize * sizeof(int), funcName, LogInfo);
        checkReturn(LogInfo->stopRun);
    } else {
        free((void *) *tempShortVals);
        checkReturn(LogInfo->stopRun);

        free((void *) *tempIntVals);
        checkReturn(LogInfo->stopRun);
    }
}

/**
@brief Calculate the number of weeks within a specified range depending
on if the user-defined weeks size is 5 (pentad) or 7 (HEPTAD) days

@param[in] rangeStart Starting year of the range
@param[in] rangeEnd Ending year of the range (exclusive ending)

@return Total number of weeks across all years mentioned in the range
(excludes weeks at the end of a non-leap year, so 73 instead of 74)
*/
TimeInt SW_NCOUT_calc_weeks(TimeInt rangeStart, TimeInt rangeEnd) {
    TimeInt nYears = rangeEnd - rangeStart;
    TimeInt nWeeksInRange = MAX_WEEKS * nYears;

#if defined(SW_WEEKDAYS) && SW_WEEKDAYS == PENTAD
    TimeInt currYear = rangeStart;

    while (currYear < rangeEnd) {
        nWeeksInRange -= isleapyear(currYear) ? 0 : 1;
        currYear++;
    }
#endif

    return nWeeksInRange;
}

/**
@brief Index of the first output time step at or after the current day

Time steps are counted from the start of the time axis of the first output
file: 1 January of the first simulation year for days, weeks, months, and
years; the March-May season of the first year for seasons.
The first time step is the one of the period that contains the later of the
current day and the first output day; if that period started before the
first output day (incomplete period), the next period is the first one
(see SW_MDL_is_output_period()).

@param[in] pd Output period
@param[in] startYr First year of the simulation
@param[in] firstOutDoy First output day of the first year (StartDoy)
@param[in] year Calendar year of the current day
@param[in] doy Current day of the year (base1)

@return Index of the first time step to be written (base0)
*/
static TimeInt calc_first_out_timestep(
    OutPeriod pd,
    TimeInt startYr,
    TimeInt firstOutDoy,
    TimeInt year,
    TimeInt doy
) {
    const TimeInt nMonthsPerSeason = 3;

    TimeInt days_in_month[MAX_MONTHS];
    TimeInt cum_monthdays[MAX_MONTHS];
    TimeInt month;
    TimeInt season;
    TimeInt yearIdx;
    TimeInt periodStart;
    int index = 0;
    Bool incomplete;

    // Later of current day and first output day
    if (year == startYr && doy < firstOutDoy) {
        doy = firstOutDoy;
    }
    yearIdx = year - startYr;

    Time_init_model(days_in_month);
    Time_new_year(year, days_in_month, cum_monthdays);
    month = doy2month(doy, cum_monthdays);

    switch (pd) {
    case eSW_Day:
        index = (int) (doy - 1);
        if (yearIdx > 0) {
            index += (int) Time_years_to_days(
                startYr, year - 1, 1, Time_get_lastdoy_y(year - 1)
            );
        }
        incomplete = swFALSE;
        break;

    case eSW_Week:
        index = (int) (SW_NCOUT_calc_weeks(startYr, year) + doy2week(doy));
        periodStart = (doy2week(doy) * WKDAYS) + 1;
        incomplete = (Bool) (yearIdx == 0 && periodStart < firstOutDoy);
        break;

    case eSW_Month:
        index = (int) ((MAX_MONTHS * yearIdx) + month);
        periodStart = (month == Jan) ? 1 : cum_monthdays[month - 1] + 1;
        incomplete = (Bool) (yearIdx == 0 && periodStart < firstOutDoy);
        break;

    case eSW_Season:
        // December-February is indexed by the year of its December;
        // index 0 is March-May of the first year
        season = SW_MDL_season_of_month(month);
        index = (int) ((MAX_SEASONS * yearIdx) + season);
        if (month <= Feb) {
            index -= MAX_SEASONS; // season started in the previous year
            incomplete = (Bool) (yearIdx <= 1);
            if (yearIdx == 1) {
                // December of the first year: incomplete if before first day
                incomplete =
                    (Bool) (Time_get_lastdoy_y(startYr) - 30 < firstOutDoy);
            }
        } else {
            // first month of the season: Mar, Jun, Sep, or Dec
            periodStart =
                cum_monthdays[month - ((month - Mar) % nMonthsPerSeason) - 1] +
                1;
            incomplete = (Bool) (yearIdx == 0 && periodStart < firstOutDoy);
        }
        break;

    default: // eSW_Year
        index = (int) yearIdx;
        incomplete = (Bool) (yearIdx == 0 && firstOutDoy > 1);
        break;
    }

    return (TimeInt) (index + (incomplete ? 1 : 0));
}

/**
@brief Check that a nc-output file that does not exist is not expected to
contain output of a previous run

Reports an error if a simulation continues from a cache file and the previous
run already wrote at least one time step that belongs to the missing file.
Otherwise, a new file with fill values for these time steps would be created.
This occurs if the end year is changed before a simulation is complete (names
of output files that contain the last simulated year may change) or if an output
file was removed.

Files without such a time step are missing for valid reasons, e.g., a file
of years that are added by an extension of the simulation.

@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
    temporal/spatial information for a set of simulation runs
@param[in] fileName Name of the missing output file (used in messages)
@param[in] pd Output period
@param[in] rangeStart Start year of the output file
@param[out] LogInfo Holds information on warnings and errors
*/
static void check_missing_output_file(
    const SW_DOMAIN *SW_Domain,
    const char *fileName,
    OutPeriod pd,
    TimeInt rangeStart,
    LOG_INFO *LogInfo
) {
    // Day of the year that belongs to the first time step of a file:
    // time axes start with January 1 or (seasons) with March-May
    const TimeInt firstFileDoy = (pd == eSW_Season) ? 75 : 1;

    TimeInt year;
    TimeInt doy;
    TimeInt firstFileStep;
    TimeInt nextStep;

    // Next simulation day
    Time_sim_day_to_date(
        SW_Domain->startyr,
        SW_Domain->firstSimDoy,
        SW_Domain->startSimDay,
        &year,
        &doy
    );

    // First time step with output in the missing file and
    // first time step that was not yet written by a previous run
    firstFileStep = calc_first_out_timestep(
        pd, SW_Domain->startyr, SW_Domain->startstart, rangeStart, firstFileDoy
    );
    nextStep = calc_first_out_timestep(
        pd, SW_Domain->startyr, SW_Domain->startstart, year, doy
    );

    if (firstFileStep < nextStep) {
        LogError(
            LogInfo,
            LOGERROR,
            "Cannot continue the simulation in year %u: output of a previous "
            "run is expected in a missing file (was EndYear changed before "
            "the simulation was complete or the file removed?): '%s'.",
            year,
            fileName
        );
    }
}

/**
@brief Warn if an existing output file has chunks that may slow down the output
of this run

Chunks are set when a file is created and depend on the available memory, the
domain, and the number of processes of the run that created the file. Output
values are not affected, but a run that writes only a part of a chunk at once is
slower:

    - time: the output buffer is shorter than the chunks of the file
      (a longer buffer is fine, see SW_NCOUT_set_block_size());
    - space: chunks differ from the subdomains of the processes.

Each of the two warnings is issued once, i.e., only if the corresponding
mismatch was not found before.

@param[in] fileName Name of the output file (used in messages)
@param[in] fileChunks Size of the chunks of the file (array of length
    1 + NC_DIMS), see get_file_chunks(); 0 if unknown or unused
@param[in] runSizes Corresponding sizes of this run: number of time steps of
    the output buffer and chunk sizes in space; 0 if unused
@param[in] checkSpace Specifies if chunks are compared in space; not useful
    for a single process because it always writes the entire domain
@param[in] report Specifies if this process issues the warnings
@param[in,out] timeMismatch Was a mismatch in time found?
@param[in,out] spaceMismatch Was a mismatch in space found?
@param[out] LogInfo Holds information on warnings and errors
*/
void SW_NCOUT_check_chunks(
    const char *fileName,
    const size_t fileChunks[],
    const size_t runSizes[],
    Bool checkSpace,
    Bool report,
    Bool *timeMismatch,
    Bool *spaceMismatch,
    LOG_INFO *LogInfo
) {
    if (!*timeMismatch && fileChunks[0] > runSizes[0]) {
        *timeMismatch = swTRUE;

        if (report) {
            LogError(
                LogInfo,
                LOGWARN,
                "Output may be slow: this run writes at most %zu time steps at "
                "once but chunks of '%s' have %zu. Use the same AvailableMem "
                "and number of processes as the run that created the output "
                "files or start with new output files.",
                runSizes[0],
                BaseName(fileName),
                fileChunks[0]
            );
        }
    }

    if (checkSpace && !*spaceMismatch && fileChunks[1] > 0 &&
        (fileChunks[1] != runSizes[1] || fileChunks[2] != runSizes[2])) {
        *spaceMismatch = swTRUE;

        if (report) {
            LogError(
                LogInfo,
                LOGWARN,
                "Output may be slow: processes divide the domain differently "
                "than the chunks of '%s'. Use the same mode and number of "
                "processes as the run that created the output files or start "
                "with new output files.",
                BaseName(fileName)
            );
        }
    }
}

/**
@brief Set the number of time steps of the next output block

Output is collected in a buffer and written in blocks of time steps. A write
that covers only a part of a chunk of an output file is slow because the
chunk is read, decompressed, changed, compressed, and written again. Therefore,
a block ends at

    - the end of the output file, if the buffer can hold all remaining time
      steps of the file; otherwise,
    - the last chunk boundary that the buffer can reach; otherwise,
    - the end of the buffer (the buffer is shorter than a chunk, or the length
      of the chunks is unknown).

Consequently, only the first block after a restart may start within a chunk
(unless the buffer is shorter than a chunk) and a block does not continue in
the next file.

Uses the position of the next write, i.e., `runOutFileIndex` and
`outTempStart`.

@param[in,out] netCDFOutput Constant netCDF output file information;
    returns with updated `nBlockRows`
@param[in] key Output key
@param[in] pd Output period
@param[in] nrow_OUT Number of time steps that the output buffer can hold
@param[in] numFiles Number of output files
@param[in] timeSizes Number of time steps of each output file
@param[in] timeChunks Length of the time chunks of each output file;
    0 if unknown
*/
void SW_NCOUT_set_block_size(
    SW_NETCDF_OUT *netCDFOutput,
    int key,
    OutPeriod pd,
    size_t nrow_OUT,
    unsigned int numFiles,
    const size_t timeSizes[],
    const size_t timeChunks[]
) {
    const IntU file = netCDFOutput->runOutFileIndex[key][pd];
    const size_t start = netCDFOutput->outTempStart[key][pd];

    size_t nRows = nrow_OUT;
    size_t chunk;
    size_t lastBoundary;

    // Nothing is left to write if past the last file or at the end of a file
    if (file < numFiles && start < timeSizes[file]) {
        chunk = timeChunks[file];

        if (timeSizes[file] - start <= nrow_OUT) {
            nRows = timeSizes[file] - start;

        } else if (chunk > 0) {
            lastBoundary = ((start + nrow_OUT) / chunk) * chunk;
            if (lastBoundary > start) {
                nRows = lastBoundary - start;
            }
        }
    }

    netCDFOutput->nBlockRows[key][pd] = nRows;
}

/**
@brief Set the time step and file of the first write of each output key
and period, for a fresh or a continued (resumed) simulation

Uses the current simulation day (\ref SW_MODEL_SIM.year, \ref
SW_MODEL_SIM.doy). Only complete periods are output; on a resume within a
period, the accumulators of that period are restored from the cache, i.e.,
the current period is written if it started on or after the first output day.

Also sets the length of the first output block, see SW_NCOUT_set_block_size().

@param[in,out] SW_Domain Struct of type SW_DOMAIN holding constant
    temporal/spatial information for a set of simulation runs
*/
void SW_NCOUT_init_write_positions(SW_DOMAIN *SW_Domain) {
    const TimeInt nOutFiles =
        SW_Domain->SW_ConstInfo.SW_PathOutputs.numOutFiles;
    SW_NETCDF_OUT *netCDFOutput = &SW_Domain->OutDom.netCDFOutput;
    size_t *const *outTimeSizes =
        SW_Domain->SW_ConstInfo.SW_PathOutputs.outTimeSizes;

    int key;
    OutPeriod pd;
    TimeInt file;
    size_t timeSize;
    size_t currTSize;
    size_t targetTimeSize;

    ForEachOutKey(key) {
        ForEachOutPeriod(pd) {
            netCDFOutput->runOutFileIndex[key][pd] = 0;
            netCDFOutput->outTempStart[key][pd] = 0;

            if (!SW_Domain->OutDom.use[key] ||
                !netCDFOutput->outPdHasActVar[key][pd]) {
                continue;
            }

            targetTimeSize = calc_first_out_timestep(
                pd,
                SW_Domain->startyr,
                SW_Domain->startstart,
                SW_Domain->SW_ConstInfo.ModelSim.year,
                SW_Domain->SW_ConstInfo.ModelSim.doy
            );

            // File that contains the time step and position within that file
            file = 0;
            timeSize = currTSize = outTimeSizes[pd][file];
            while (file < nOutFiles - 1 && timeSize <= targetTimeSize) {
                file++;
                currTSize = outTimeSizes[pd][file];
                timeSize += currTSize;
            }

            if (timeSize <= targetTimeSize) {
                // No time step left to write (e.g., no complete year):
                // index past the last file, see get_num_out_files()
                netCDFOutput->runOutFileIndex[key][pd] = nOutFiles;
            } else {
                netCDFOutput->runOutFileIndex[key][pd] = file;
                netCDFOutput->outTempStart[key][pd] =
                    currTSize - (timeSize - targetTimeSize);
            }

            SW_NCOUT_set_block_size(
                netCDFOutput,
                key,
                pd,
                SW_Domain->OutDom.nrow_OUT[key][pd],
                nOutFiles,
                outTimeSizes[pd],
                SW_Domain->SW_ConstInfo.SW_PathOutputs.outTimeChunks[key][pd]
            );
        }
    }
}

/**
@brief Calculate the number of days within a given time size

Time steps of the seasonal period start with spring, i.e., on March 1;
January and February of the first simulated year belong to an incomplete
winter that is not reported. Those days are added to `startTime`
if `calcDaysBeforeSim`, i.e., if the number of days between the base
calendar year and the start year of the simulation is calculated
(this is independent of `timeSize` which is 0 if the base calendar year
is the start year of the simulation).

@param[in] timeSize Number of time steps in current output slice
@param[in] pd Current output netCDF period
@param[in] startYr Start year of the simulation
@param[in] posTimeInBnds Position of time coordinate values relative to bounds
@param[in] calcDaysBeforeSim Boolean indicating whether to calculate days before
the simulation start year
@param[out] bndsVals Start/end bounds for "time" variable; can be NULL
    if we are calculating the number of days from the base calendar year
@param[out] dimVarVals Values of the "time" dimension; can be NULL
    if we are calculating the number of days from the base calendar year
    (requires `bndsVals`)
@param[in,out] startTime Start number of days when dealing with
    years between netCDF files
*/
void SW_NCOUT_calc_numTimeDays(
    size_t timeSize,
    OutPeriod pd,
    TimeInt startYr,
    int posTimeInBnds,
    Bool calcDaysBeforeSim,
    double *bndsVals,
    double *dimVarVals,
    double *startTime
) {
    TimeInt month = 0;
    TimeInt week = 0;
    TimeInt numDays = 0;
    TimeInt currYear = startYr;
    TimeInt maxWeeks = MAX_WEEKS;

    if (calcDaysBeforeSim && pd == eSW_Season) {
        /* The seasonal time axis starts with spring, i.e., on March 1;
           January and February of the first year are part of an incomplete
           winter that is not reported */
        *startTime += monthdays[Jan];
        *startTime += isleapyear(startYr) ? 29 : 28;
    }

    for (size_t index = 0; index < timeSize; index++) {
        switch (pd) {
        case eSW_Day:
            numDays = 1;
            break;

        case eSW_Week:
            numDays = WKDAYS;

#if defined(SW_WEEKDAYS) && SW_WEEKDAYS == PENTAD
            // When a year is not a leap year, we do not have MAX_WEEKS amount
            // of weeks, rather MAX_WEEKS - 1 since 365 % 5 = 0. This means
            // we need to skip the 0-day week and assume the current year
            // will only have 73 weeks
            maxWeeks = isleapyear(currYear) ? MAX_WEEKS : MAX_WEEKS - 1;
#endif

            if (week == MAX_WEEKS - 1) {
#if defined(SW_WEEKDAYS) && SW_WEEKDAYS == PENTAD
                // last "week" (5-day period) is either 0 or 1 day long
                numDays = isleapyear(currYear) ? 1 : 0;
#else
                // last "week" (7-day period) is either 1 or 2 days long
                numDays = isleapyear(currYear) ? 2 : 1;
#endif
            }

            week = (week + 1) % maxWeeks;
            currYear += (week == 0) ? 1 : 0;
            break;

        case eSW_Month:
            if (month == Feb) {
                numDays = isleapyear(currYear) ? 29 : 28;
            } else {
                numDays = monthdays[month];
            }

            currYear += ((index + 1) % MAX_MONTHS == 0) ? 1 : 0;
            month = (month + 1) % MAX_MONTHS;
            break;

        case eSW_Season:
            if ((index + 1) % SW_OUTNSEASONS == 0) {
                currYear++;
            }

            numDays = Time_get_days_in_season(index % SW_OUTNSEASONS, currYear);
            break;

        default: // eSW_Year
            numDays = Time_get_lastdoy_y(currYear);
            currYear++;
            break;
        }

        if (!isnull(bndsVals)) {
            bndsVals[index * 2] = *startTime;
            bndsVals[index * 2 + 1] = *startTime + numDays;
        }

        if (!isnull(bndsVals) && !isnull(dimVarVals)) {
            switch (posTimeInBnds) {

            case COORDS_AT_LEFTBOUND:
                /* time value at start of bound */
                dimVarVals[index] = bndsVals[index * 2];
                break;

            case COORDS_AT_RIGHTBOUND:
                /* time value at end of bound */
                dimVarVals[index] = bndsVals[index * 2 + 1];
                break;

            default:
                /* COORDS_AT_MIDPOINT: time value at midpoint of bounds */
                dimVarVals[index] =
                    (bndsVals[index * 2] + bndsVals[index * 2 + 1]) / 2.0;
                break;
            }
        }

        *startTime += (double) numDays;
    }
}

/**
@brief Calculate the start of the time axis of an output file

The start depends only on the first year of the file and not on other output
files (which may have been created by a previous run).

@param[in] pd Current output netCDF period
@param[in] baseCalendarYear First year of the entire simulation;
    must not be larger than `rangeStart`
@param[in] rangeStart Start year of the output file

@return Number of days between January 1 of the base calendar year and the
    start of the first time step of the output file, i.e., January 1
    (seasonal period: March 1) of `rangeStart` [days]
*/
double SW_NCOUT_calc_file_startTime(
    OutPeriod pd, TimeInt baseCalendarYear, TimeInt rangeStart
) {
    const Bool calcTimeBeforeSim = swTRUE;
    double startTime = 0.;
    TimeInt year;

    for (year = baseCalendarYear; year < rangeStart; year++) {
        startTime += (double) Time_get_lastdoy_y(year);
    }

    // Add January and February of the first year if seasonal period
    SW_NCOUT_calc_numTimeDays(
        0, // no time steps: whole years were added above
        pd,
        rangeStart,
        0, // unused
        calcTimeBeforeSim,
        NULL, // unused
        NULL, // unused
        &startTime
    );

    return startTime;
}

/**
@brief Calculate time size in days

The count includes only days of complete output periods
(weeks, months, and years), i.e., time periods that are not affected by an
early simulation end (before December 31 of the last year).

See also \ref SW_MODEL_SIM.endperiod which is updated by SW_MDL_new_day().

For example, a simulation with 300 as the last day of year produces a
monthly output that does not contain November (incomplete) and December
in the last year.

A winter season (December to February) belongs to the year of its December;
if the simulation ends before the end of February, then the incomplete winter
is removed from the file that contains the year before the last year.

Time axes start on January 1 of the first year (seasons: March 1) also with
a delayed simulation start; time steps before the first output day hold fill
values (see SW_NCOUT_init_write_positions()).

No output file is created for a time size of 0.

@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
    temporal/spatial information for a set of simulation runs
@param[in] rangeStart Start year for the current output file
@param[in] rangeEnd End year for the current output file
@param[in] baseTime Base number of output periods in a year
    (e.g., 60 months in 5 years, or 731 days in 1980-1981)
@param[in] trimTime Trim the time size to the simulated period
    (swTRUE) or use the full stride length (swFALSE)
@param[in] pd Current output netCDF period
@param[in] numDaysInMonth Number of days in each month of the last
year of the simulation
@param[in] cumDaysInMonth Running sum of total days at the end of
each month of the last year of simulation

@return Time size for the provided year range and output period
*/
unsigned int SW_NCOUT_calc_timeSize(
    SW_DOMAIN *SW_Domain,
    unsigned int rangeStart,
    unsigned int rangeEnd,
    unsigned int baseTime,
    Bool trimTime,
    OutPeriod pd,
    TimeInt numDaysInMonth[],
    TimeInt cumDaysInMonth[]
) {
    const TimeInt endYr = SW_Domain->endyr;
    // Last month of spring, summer, and autumn
    const TimeInt lastMonSeason[] = {May, Aug, Nov};
    const TimeInt nLastMonSeasons = 3;
    unsigned int numPdInDays = 0;

    unsigned int timeSize = baseTime * (rangeEnd - rangeStart);
    TimeInt lastYr;
    TimeInt nWeeks;
    Bool singleYr;
    Bool fullTStep;
    Bool fullLastWeek;
    TimeInt lastDoy;
    TimeInt nUnusedSeasons = 0;
    TimeInt monSeason;

    if (pd == eSW_Day) {
        singleYr = (Bool) (SW_Domain->startyr == endYr && rangeStart == endYr);

        // The last year is trimmed to the simulated days if requested
        lastYr = (trimTime && (singleYr || rangeEnd - 1 > endYr)) ?
                     endYr :
                     rangeEnd - 1;
        lastDoy = (lastYr == endYr && trimTime) ? SW_Domain->endend :
                                                  Time_get_lastdoy_y(lastYr);

        // The time axis starts on 1 January (also with a delayed start)
        timeSize = Time_years_to_days(rangeStart, lastYr, 1, lastDoy);
    } else if (trimTime && (rangeEnd - 1 == endYr ||
                            (pd == eSW_Season && rangeEnd == endYr))) {
        // The file contains the last year,
        // or (seasons) the year before the last year
        if (pd == eSW_Season) {
            Time_init_model(numDaysInMonth);
            Time_new_year(endYr, numDaysInMonth, cumDaysInMonth);

            if (rangeEnd - 1 == endYr) {
                // Seasons of the last year: winter (December to February of
                // the next year) is never complete; spring, summer, and
                // autumn are complete if the last day reaches the end of
                // May, August, and November, respectively
                nUnusedSeasons = MAX_SEASONS;
                for (monSeason = 0; monSeason < nLastMonSeasons; monSeason++) {
                    if (SW_Domain->endend >=
                        cumDaysInMonth[lastMonSeason[monSeason]]) {
                        nUnusedSeasons--;
                    }
                }
            }

            if (rangeStart < endYr && SW_Domain->endend < cumDaysInMonth[Feb]) {
                // The winter that ends in the last year is incomplete;
                // it belongs to the year of its December, i.e., to the file
                // that contains the year before the last year
                nUnusedSeasons++;
            }

            numPdInDays = nUnusedSeasons;
        } else {
            lastDoy = Time_get_lastdoy_y(SW_Domain->endyr);

            switch (pd) {
            case eSW_Week:
                nWeeks = doy2week(SW_Domain->endend) + 1;

#if defined(SW_WEEKDAYS) && SW_WEEKDAYS == PENTAD
                fullLastWeek =
                    (Bool) ((nWeeks == MAX_WEEKS - 1 || nWeeks == MAX_WEEKS) &&
                            SW_Domain->endend == lastDoy);

                // Update time size to remove nonexistent last week of the year
                // if specific years are not leap year(s)
                timeSize = SW_NCOUT_calc_weeks(rangeStart, rangeEnd);
#else
                fullLastWeek = (Bool) (nWeeks == MAX_WEEKS &&
                                       SW_Domain->endend == lastDoy);
#endif

                fullTStep =
                    (Bool) (SW_Domain->endend % WKDAYS == 0 || fullLastWeek);
                nWeeks -= (!fullTStep) ? 1 : 0;

#if defined(SW_WEEKDAYS) && SW_WEEKDAYS == PENTAD
                numPdInDays =
                    (isleapyear(rangeEnd - 1)) ? MAX_WEEKS : MAX_WEEKS - 1;
#else
                numPdInDays = MAX_WEEKS;
#endif

                numPdInDays -= nWeeks;
                break;
            case eSW_Month:
                Time_init_model(numDaysInMonth);
                Time_new_year(endYr, numDaysInMonth, cumDaysInMonth);

                // Count complete months of the last year
                numPdInDays = 0;
                while (numPdInDays < MAX_MONTHS &&
                       cumDaysInMonth[numPdInDays] <= SW_Domain->endend) {

                    numPdInDays++;
                }

                numPdInDays = MAX_MONTHS - numPdInDays;
                break;

            case eSW_Year:
                numPdInDays = (SW_Domain->endend == lastDoy) ? 0 : 1;
                break;

            default:
                break;
            };
        }

        timeSize -= numPdInDays;
    }
#if defined(SW_WEEKDAYS) && SW_WEEKDAYS == PENTAD
    else if (pd == eSW_Week) {
        timeSize = SW_NCOUT_calc_weeks(rangeStart, rangeEnd);
    }
#endif

    return timeSize;
}

/**
@brief Zero-out failed site output values

@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
temporal/spatial information for a set of simulation runs
@param[in] siteIndex Index of the site that is being zeroed relative
to the total number of sites in the subdomain
@param[out] p_OUT Array of accumulated output values throughout
simulation years
*/
void SW_NCOUT_reset_failed_sites(
    SW_DOMAIN *SW_Domain, size_t siteIndex, double *p_OUT[][SW_OUTNPERIODS]
) {
    const size_t nSites = SW_Domain->nSitesInSubDom;

    SW_OUT_DOM *OutDom = &SW_Domain->OutDom;

    size_t time;
    int key;
    int pd;
    int var;
    size_t sl;
    size_t pft;

    size_t nSl;
    size_t npft;

    Bool hasSl;
    Bool hasPFT;

    size_t targetIdx;

    ForEachOutKey(key) {
        if (!OutDom->use[key]) {
            continue;
        }

        ForEachOutPeriod(pd) {
            if (!OutDom->netCDFOutput.outPdHasActVar[key][pd]) {
                continue;
            }

            for (time = 0; time < OutDom->nrow_OUT[key][pd]; time++) {
                for (var = 0; var < OutDom->nvar_OUT[key]; var++) {
                    if (!OutDom->netCDFOutput.reqOutputVars[key][var] ||
                        !OutDom->netCDFOutput.activeOutPeriod[key][var][pd]) {
                        continue;
                    }

                    hasSl = (Bool) (OutDom->nsl_OUT[key][var] > 0);
                    hasPFT = (Bool) (OutDom->npft_OUT[key][var] > 0);

                    nSl = hasSl ? OutDom->nsl_OUT[key][var] : 1;
                    npft = hasPFT ? OutDom->npft_OUT[key][var] : 1;

                    for (pft = 0; pft < npft; pft++) {
                        ForEachSoilLayer(sl, nSl) {
                            targetIdx =
                                OutDom->netCDFOutput.iOUToffset[key][pd][var];

                            targetIdx += iOUTnc(
                                time, sl, siteIndex, pft, nSl, nSites, npft
                            );

                            p_OUT[key][pd][targetIdx] = NC_FILL_DOUBLE;
                        }
                    }
                }
            }
        }
    }
}

/**
@brief Create a "time", "vertical", or "pft" dimension variable and the
respective "*_bnds" variables (plus "bnds" dimension)
and fill the variable with the respective information

@param[in] name Name of the new dimension
@param[in] size Size of the new dimension
@param[in] timeSize If the dimension variable being created is time,
    this is the value that will be used
@param[in] ncFileID Identifier of the netCDF in which the information
    will be written
@param[in,out] dimID New dimension identifier within the given netCDF
@param[in] hasConsistentSoilLayerDepths Flag indicating if all simulation
    run within domain have identical soil layer depths
    (though potentially variable number of soil layers)
@param[in] posVerticalInBnds Position of vertical coordinate values
    relative to bounds
@param[in] lyrDepths Depths of soil layers (cm)
@param[in] posTimeInBnds Position of time coordinate values relative to bounds
@param[in,out] startTime Start number of days when dealing with
    years between netCDF files (returns updated value)
@param[in] baseCalendarYear First year of the entire simulation
@param[in] startYr Start year of the simulation
@param[in] pd Current output netCDF period
@param[in] deflateLevel Level of deflation that will be used for the created
variable
@param[out] LogInfo Holds information dealing with logfile output
*/
void SW_NCOUT_create_output_dimVar(
    char *name,
    size_t size,
    size_t timeSize,
    int ncFileID,
    int *dimID,
    Bool hasConsistentSoilLayerDepths,
    int posVerticalInBnds,
    double lyrDepths[],
    int posTimeInBnds,
    double *startTime,
    unsigned int baseCalendarYear,
    unsigned int startYr,
    OutPeriod pd,
    int deflateLevel,
    LOG_INFO *LogInfo
) {

    char *dimNames[3] = {(char *) "vertical", (char *) "time", (char *) "pft"};
    char *dimVarNames[3] = {
        (char *) "vertical", (char *) "time", (char *) "pft_label"
    };
    const int vertIndex = 0;
    const int timeIndex = 1;
    const int pftIndex = 2;
    const int timeUnitIndex = 2;
    int dimNum;
    int varID;
    int index;
    int dimIDs[2] = {0, 0};
    int varType;
    double tempVal = 1.0;
    double *startFillTime;
    int numDims = 1;

    const char *outAttNames[][6] = {
        {"long_name", "standard_name", "units", "positive", "axis", "bounds"},
        {"long_name", "standard_name", "units", "axis", "calendar", "bounds"},
        {"standard_name"}
    };

    char outAttVals[][6][MAX_FILENAMESIZE] = {
        {"soil depth", "depth", "centimeter", "down", "Z", "vertical_bnds"},
        {"time", "time", "", "T", "standard", "time_bnds"},
        {"SOILWAT2 vegetation type"}
    };

    char *soilWritePtr = outAttVals[vertIndex][0];
    char *centiWritePtr = outAttVals[vertIndex][2];
    char *endSoilDepthPtr =
        outAttVals[vertIndex][0] + sizeof outAttVals[vertIndex][0] - 1;
    char *endCentiPtr =
        outAttVals[vertIndex][2] + sizeof outAttVals[vertIndex][2] - 1;
    size_t soilDepthSize = MAX_FILENAMESIZE - strlen(outAttVals[vertIndex][0]);
    size_t centiSize = MAX_FILENAMESIZE - strlen(outAttVals[vertIndex][2]);
    Bool fullBuffer = swFALSE;

    const int numVarAtts[] = {6, 6, 1};

    for (dimNum = 0; dimNum < 3; dimNum++) {
        if (Str_CompareI(dimNames[dimNum], name) == 0) {
            break;
        }
    }
    if (dimNum >= 3) {
        LogError(
            LogInfo,
            LOGERROR,
            "SW_NCOUT_create_output_dimVar() does not support requested "
            "dimension '%s'.",
            name
        );
        return; // Exit function prematurely due to error
    }

    varType = (dimNum == pftIndex) ? NC_CHAR : NC_DOUBLE;

    startFillTime = (dimNum == timeIndex) ? startTime : &tempVal;

    /* Create the dimension and get its identifier */
    SW_NC_create_netCDF_dim(
        dimNames[dimNum], size, &ncFileID, &dimIDs[0], LogInfo
    );
    *dimID = dimIDs[0];
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }

    if (dimNum == pftIndex) {
        /* Create extra dimension for character length of PFT labels */
        numDims = 2;
        SW_NC_create_netCDF_dim(
            "pft_label_nchar",
            MAX_PFT_NAME_LENGTH,
            &ncFileID,
            &dimIDs[1],
            LogInfo
        );
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }
    }

    /* Create the dimension variable and fill it with values */
    if (!SW_NC_varExists(ncFileID, dimVarNames[dimNum])) {
        SW_NC_create_netCDF_var(
            &varID,
            dimVarNames[dimNum],
            dimIDs,
            &ncFileID,
            varType,
            numDims,
            NULL,
            deflateLevel,
            LogInfo
        );
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }

        fill_dimVar(
            ncFileID,
            dimIDs,
            (size == NC_UNLIMITED) ? timeSize : size,
            varID,
            hasConsistentSoilLayerDepths,
            posVerticalInBnds,
            lyrDepths,
            startFillTime,
            dimNum,
            posTimeInBnds,
            startYr,
            pd,
            deflateLevel,
            LogInfo
        );
        if (LogInfo->stopRun) {
            return;
        }

        if (dimNum == timeIndex) {
            (void) snprintf(
                outAttVals[timeIndex][timeUnitIndex],
                MAX_FILENAMESIZE,
                "days since %d-01-01 00:00:00",
                baseCalendarYear
            );
        }

        if (dimNum == vertIndex && !hasConsistentSoilLayerDepths) {
            // Use soil layers as dimension variable values
            // because soil layer depths are not consistent across domain
            fullBuffer = sw_memccpy_inc(
                (void **) &soilWritePtr,
                endSoilDepthPtr,
                (void *) "soil layer",
                '\0',
                &soilDepthSize
            );
            if (fullBuffer) {
                goto reportFullBuffer;
            }

            fullBuffer = sw_memccpy_inc(
                (void **) &centiWritePtr,
                endCentiPtr,
                (void *) "1",
                '\0',
                &centiSize
            );
            if (fullBuffer) {
                goto reportFullBuffer;
            }
        }

        for (index = 0; index < numVarAtts[dimNum]; index++) {
            SW_NC_write_string_att(
                outAttNames[dimNum][index],
                outAttVals[dimNum][index],
                varID,
                ncFileID,
                LogInfo
            );
            if (LogInfo->stopRun) {
                return; // Exit function prematurely due to error
            }
        }
    }

reportFullBuffer:
    if (fullBuffer) {
        reportFullBuffer(LOGERROR, LogInfo);
    }
}

/**
@brief Read the user-provided tsv file that contains information about
output variables in netCDFs

If a user turns off all variables of an outkey group, then
the entire outkey group is turned off.

Lack of information for a variable in the tsv file is equivalent to
turning off the output of that variable. For instance, an empty tsv file
results in no output produced.

This function requires previous calls to
    - SW_VES_read2() to set parms
    - SW_OUT_set_out_counts() to set GenOutput.nvar_OUT

@param[in,out] OutDom Struct of type SW_OUT_DOM that holds output
    information that do not change throughout simulation runs
@param[in] txtInFiles Array of program in/output files
@param[in] parmsIn Array of type SW_VEGESTAB_INFO_INPUTS holding input
    information about species
@param[out] LogInfo Holds information on warnings and errors
*/
void SW_NCOUT_read_out_vars(
    SW_OUT_DOM *OutDom,
    char *txtInFiles[],
    SW_VEGESTAB_INFO_INPUTS *parmsIn,
    LOG_INFO *LogInfo
) {

    FILE *f;
    OutKey currOutKey;
    char inbuf[MAX_FILENAMESIZE];
    char *MyFileName;
    char varKey[MAX_FILENAMESIZE + 1];
    int varNum = 0;
    int lineno = 0;

    Bool estabFound = swFALSE;
    Bool used_OutKeys[SW_OUTNKEYS] = {swFALSE};
    int varNumUnits;
    int index;
    int newIndex;
    int estVar;
    int resSNP;
    char *copyStr = NULL;
    char *tempStr = NULL;
    char input[NOUT_VAR_INPUTS][MAX_ATTVAL_SIZE] = {"\0"};
    char establn[MAX_ATTVAL_SIZE] = {"\0"};
    int scanRes = 0;
    int defToLocalInd = 0;
    /* readLineFormat:
        (NOUT_VAR_INPUTS - 1) times `%255[^\t]\t`
        followed by one final `%255[^\t]` without the tab at the end.
        255 must be equal to MAX_ATTVAL_SIZE - 1 */
    const char *readLineFormat =
        "%255[^\t]\t%255[^\t]\t%255[^\t]\t%255[^\t]\t%255[^\t]\t%255[^\t]\t"
        "%255[^\t]\t%255[^\t]\t%255[^\t]\t%255[^\t]\t%255[^\t]\t%255[^\t]\t"
        "%255[^\t]\t%255[^\t]\t%255[^\t]\t%255[^\t]";
    int doOutputVal;

#if defined(SWDEBUG)
    /* 9 = length of each `%255[^\t]\t` specifier in readLineFormat */
    if ((NOUT_VAR_INPUTS * 9 - 1) != strlen(readLineFormat)) {
        LogError(
            LogInfo,
            LOGERROR,
            "Programmer: SW_NCOUT_read_out_vars(): "
            "NOUT_VAR_INPUTS = %d must match the number of specifiers "
            "'%%255[^\\t]\\t' (estimated n = %d) in readLineFormat",
            NOUT_VAR_INPUTS,
            (strlen(readLineFormat) + 1) / 9
        );
        return; // Exit prematurely due to error
    }
#endif

    // Column indices
    const int keyInd = 0;
    const int SWVarNameInd = 1;
    const int SWTxtNameInd = 2;
    const int SWUnitsInd = 3;
    const int dimInd = 4;
    const int doOutInd = 5;
    const int outVarNameInd = 6;
    const int longNameInd = 7;
    const int commentInd = 8;
    const int outUnits = 9;
    const int outType = 10;
    const int outScaleFactor = 11;
    const int outAddOffset = 12;
    const int activeOutPd = 13;
    const int cellMethodInd = 14;
    const int usercommentInd = 15;

    MyFileName = txtInFiles[eNCOutVars];
    f = OpenFile(MyFileName, "r", LogInfo);
    if (LogInfo->stopRun) {
        return; // Exit prematurely due to error
    }

    SW_NCOUT_alloc_output_var_info(OutDom, LogInfo);
    if (LogInfo->stopRun) {
        goto closeFile; // Exit prematurely due to error
    }

    while (GetALine(f, inbuf, MAX_FILENAMESIZE, LogInfo)) {
        // Ignore additional columns
        scanRes = sscanf(
            inbuf,
            readLineFormat,
            input[keyInd],
            input[SWVarNameInd],
            input[SWTxtNameInd],
            input[SWUnitsInd],
            input[dimInd],
            input[doOutInd],
            input[outVarNameInd],
            input[longNameInd],
            input[commentInd],
            input[outUnits],
            input[outType],
            input[outScaleFactor],
            input[outAddOffset],
            input[activeOutPd],
            input[cellMethodInd],
            input[usercommentInd]
        );

        if (scanRes != NOUT_VAR_INPUTS) {
            LogError(
                LogInfo,
                LOGERROR,
                "%s [row %d]: %d instead of %d columns found. "
                "Enter 'NA' if value should be blank "
                "(e.g., for 'long_name' or 'comment').",
                MyFileName,
                lineno + 1,
                scanRes,
                NOUT_VAR_INPUTS
            );
            goto closeFile; // Exit function prematurely due to error
        }

        if (lineno == 0) {
            for (index = keyInd; index <= cellMethodInd; index++) {
                tempStr = (char *) expectedColNames[index];

                if (strcmp(input[index], tempStr) != 0) {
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

        // Check if the variable was requested to be output
        // Store attribute information for each variable (including names)
        doOutputVal = sw_strtoi(input[doOutInd], MyFileName, LogInfo);
        if (LogInfo->stopRun) {
            goto closeFile; // Exit function prematurely due to error
        }

        if (doOutputVal) {
            resSNP = snprintf(
                varKey,
                sizeof varKey,
                "%s__%s",
                input[keyInd],
                input[SWVarNameInd]
            );

            if (resSNP < 0 || (unsigned) resSNP >= (sizeof varKey)) {
                LogError(
                    LogInfo,
                    LOGERROR,
                    "nc-output variable name '%s' is too long.",
                    varKey
                );
                goto closeFile; // Exit function prematurely due to error
            }

            get_2d_output_key(varKey, &currOutKey, &varNum, OutDom->nvar_OUT);

            if (currOutKey == eSW_NoKey) {
                LogError(
                    LogInfo,
                    LOGWARN,
                    "%s [row %d]: Could not interpret the input combination "
                    "of key/variable: '%s'/'%s'.",
                    MyFileName,
                    lineno + 1,
                    input[keyInd],
                    input[SWVarNameInd]
                );
                continue;
            }

            if (!OutDom->use[currOutKey]) {
                LogError(
                    LogInfo,
                    LOGERROR,
                    "Key '%s' is enabled in text-related setup but not "
                    "nc-related "
                    "output.",
                    key2str[currOutKey]
                );

                return;
            }

            // check SOILWAT2 (internal) units
            if (currOutKey == eSW_Estab) {
                // estab: one unit for every species' output
                varNumUnits = 0;
            } else {
                varNumUnits = varNum;
            }

            if (Str_CompareI(
                    (char *) SWVarUnits[currOutKey][varNumUnits],
                    input[SWUnitsInd]
                ) != 0) {
                LogError(
                    LogInfo,
                    LOGWARN,
                    "%s: Found an input variable (%s) with a 'SW2 units' "
                    "value that does not match the unit SOILWAT2 uses. "
                    "This will be ignored, and '%s' will be used.",
                    MyFileName,
                    input[SWVarNameInd],
                    SWVarUnits[currOutKey][varNumUnits]
                );
            }

            // track if any variable is requested
            used_OutKeys[currOutKey] = swTRUE;

            if (currOutKey == eSW_Estab) {
                // Handle establishment different since it is "dynamic"
                // (SW_VEGESTAB'S "count")
                if (estabFound) {
                    LogError(
                        LogInfo,
                        LOGWARN,
                        "%s: Found more than one row for "
                        "the key ESTABL, only one is expected, "
                        "ignoring...",
                        MyFileName
                    );
                    continue;
                }

                estabFound = swTRUE;
                varNum = 0;

                if (OutDom->nvar_OUT[currOutKey] == 0) {
                    // outsetup.in and nc-out request ESTAB but no taxon
                    // available
                    continue;
                }
            }

            set_active_out_periods(
                input[activeOutPd],
                input[outVarNameInd],
                currOutKey,
                OutDom->use_OutPeriod,
                OutDom->netCDFOutput.outPdHasActVar[currOutKey],
                OutDom->netCDFOutput.activeOutPeriod[currOutKey][varNum],
                &OutDom->netCDFOutput.reqOutputVars[currOutKey][varNum],
                LogInfo
            );
            if (LogInfo->stopRun) {
                return;
            }

            // Read in the rest of the attributes
            // Output variable name, long name, comment, units, output type,
            // scale_factor, add_offset and cell_methods
            for (index = 0; index <= cellMethodInd - dimInd; index++) {
                defToLocalInd = index + dimInd;
                newIndex = (defToLocalInd > doOutInd) ? index - 1 : index;
                if (defToLocalInd > doOutInd) {
                    newIndex =
                        (defToLocalInd > activeOutPd) ? index - 2 : newIndex;

                    if (defToLocalInd == activeOutPd &&
                        currOutKey == eSW_Estab) {
                        for (estVar = 0; estVar < OutDom->nvar_OUT[currOutKey];
                             estVar++) {
                            set_active_out_periods(
                                input[activeOutPd],
                                OutDom->netCDFOutput
                                    .outputVarInfo[currOutKey][estVar]
                                                  [VARNAME_INDEX],
                                currOutKey,
                                OutDom->use_OutPeriod,
                                OutDom->netCDFOutput.outPdHasActVar[currOutKey],
                                OutDom->netCDFOutput
                                    .activeOutPeriod[currOutKey][estVar],
                                &OutDom->netCDFOutput
                                     .reqOutputVars[currOutKey][estVar],
                                LogInfo
                            );
                        }
                    }
                }

                if (defToLocalInd == doOutInd || defToLocalInd == activeOutPd) {
                    continue;
                }

                if (strcmp(input[defToLocalInd], "NA") == 0) {
                    if (newIndex > VARNAME_INDEX) {
                        copyStr = (char *) "";
                    } else if (newIndex == VARNAME_INDEX) {
                        LogError(
                            LogInfo,
                            LOGERROR,
                            "Output variable names cannot be 'NA' (line %d).",
                            lineno + 1
                        );
                    } else {
                        LogError(
                            LogInfo,
                            LOGERROR,
                            "Output dimensions cannot be 'NA' (line %d).",
                            lineno + 1
                        );
                    }
                } else {
                    copyStr = input[defToLocalInd];
                }
                if (strlen(copyStr) >= MAX_ATTVAL_SIZE - 1) {
                    LogError(
                        LogInfo,
                        LOGWARN,
                        "%s [row %d, field %d]: maximum string length reached "
                        "or exceeded (%d); content may be truncated: '%s'",
                        MyFileName,
                        lineno + 1,
                        defToLocalInd + 1,
                        MAX_ATTVAL_SIZE - 1,
                        copyStr
                    );
                }
                if (LogInfo->stopRun) {
                    return;
                }

                // Handle ESTAB differently by storing all attributes
                // into `count` amount of variables and give the
                // correct <sppname>'s
                if (currOutKey == eSW_Estab) {
                    for (estVar = 0; estVar < OutDom->nvar_OUT[currOutKey];
                         estVar++) {

                        switch (newIndex) {
                        case VARNAME_INDEX:
                            OutDom->netCDFOutput
                                .reqOutputVars[currOutKey][estVar] = swTRUE;
                            OutDom->netCDFOutput
                                .outputVarInfo[currOutKey][estVar][newIndex] =
                                Str_Dup(parmsIn->sppname[estVar], LogInfo);
                            break;

                        case LONGNAME_INDEX:
                            (void) sw_memccpy(
                                establn, copyStr, '\0', MAX_ATTVAL_SIZE
                            );
                            OutDom->netCDFOutput
                                .outputVarInfo[currOutKey][estVar][newIndex] =
                                Str_Dup(establn, LogInfo);
                            break;

                        default:
                            OutDom->netCDFOutput
                                .outputVarInfo[currOutKey][estVar][newIndex] =
                                Str_Dup(copyStr, LogInfo);
                            break;
                        }

                        if (LogInfo->stopRun) {
                            /* Exit function prematurely due to error */
                            goto closeFile;
                        }
                    }
                } else {
                    OutDom->netCDFOutput
                        .outputVarInfo[currOutKey][varNum][newIndex] =
                        Str_Dup(copyStr, LogInfo);
                    if (LogInfo->stopRun) {
                        /* Exit function prematurely due to error */
                        goto closeFile;
                    }
                }
            }


            // Copy SW units for later use
            if (currOutKey == eSW_Estab) {
                for (estVar = 0; estVar < OutDom->nvar_OUT[currOutKey];
                     estVar++) {
                    OutDom->netCDFOutput.units_sw[currOutKey][estVar] =
                        Str_Dup(SWVarUnits[currOutKey][varNumUnits], LogInfo);
                    if (LogInfo->stopRun) {
                        /* Exit function prematurely due to error */
                        goto closeFile;
                    }
                }
            } else {
                OutDom->netCDFOutput.units_sw[currOutKey][varNum] =
                    Str_Dup(SWVarUnits[currOutKey][varNumUnits], LogInfo);
                if (LogInfo->stopRun) {
                    goto closeFile; // Exit function prematurely due to error
                }
            }
        }

        lineno++;
    }
    if (LogInfo->stopRun) {
        goto closeFile;
    }

    store_scale_add_attributes(OutDom, LogInfo);

    // Update "use": turn off if no variable of an outkey group is requested
    ForEachOutKey(index) {
        if (!used_OutKeys[index]) {
            OutDom->use[index] = swFALSE;
        }
    }
    checkReturn(LogInfo->stopRun);

closeFile: { CloseFile(&f, LogInfo); }
}

/**
@brief Initializes pointers only pertaining to netCDF output information

@param[in,out] SW_netCDFOut Constant netCDF output file information
*/
void SW_NCOUT_init_ptrs(SW_NETCDF_OUT *SW_netCDFOut) {

    int index;
    char **allocArr[NUM_NCOUT_STRS];

    get_str_members(SW_netCDFOut, allocArr);

    SW_netCDFOut->crs_projsc.standard_parallel[0] = NAN;
    SW_netCDFOut->crs_projsc.standard_parallel[1] = NAN;

    SW_netCDFOut->strideOutYears = -1;
    SW_netCDFOut->deflateLevel = 0;
    SW_netCDFOut->trimOutToSimTime = swTRUE;
    SW_netCDFOut->enableExpSimTime = swFALSE;
    SW_netCDFOut->expandFromPrevRun = swFALSE;

    SW_netCDFOut->posTimeInBnds = 0;     /* default: centered */
    SW_netCDFOut->posVerticalInBnds = 1; /* default: bottom bound */

    for (index = 0; index < NUM_NCOUT_STRS; index++) {
        *allocArr[index] = NULL;
    }

#if defined(SWNETCDF)
    int key;
    OutPeriod pd;

    ForEachOutKey(key) {
        SW_netCDFOut->outputVarInfo[key] = NULL;
        SW_netCDFOut->reqOutputVars[key] = NULL;
        SW_netCDFOut->units_sw[key] = NULL;
        SW_netCDFOut->uconv[key] = NULL;
        SW_netCDFOut->scaleFactors[key] = NULL;
        SW_netCDFOut->addOffsets[key] = NULL;
        SW_netCDFOut->activeOutPeriod[key] = NULL;

        ForEachOutPeriod(pd) {
            SW_netCDFOut->outPdHasActVar[key][pd] = swFALSE;
        }
    }
#endif

    memset(
        SW_netCDFOut->fileTimeChunk,
        0,
        sizeof(size_t) * SW_OUTNKEYS * SW_OUTNPERIODS
    );
}

/**
@brief Wrapper function to allocate output request variables
and output variable information

@param[out] OutDom Struct of type SW_OUT_DOM that holds output
    information that do not change throughout simulation runs
@param[out] LogInfo Holds information on warnings and errors
*/
void SW_NCOUT_alloc_output_var_info(SW_OUT_DOM *OutDom, LOG_INFO *LogInfo) {
    int key;

    ForEachOutKey(key) {
        SW_NCOUT_alloc_outputkey_var_info(OutDom, key, LogInfo);
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }
    }
}

void SW_NCOUT_alloc_outputkey_var_info(
    SW_OUT_DOM *OutDom, int key, LOG_INFO *LogInfo
) {

    SW_NETCDF_OUT *netCDFOutput = &OutDom->netCDFOutput;

    SW_NC_alloc_req(
        &netCDFOutput->reqOutputVars[key], OutDom->nvar_OUT[key], LogInfo
    );
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }

    SW_NC_alloc_vars(
        &netCDFOutput->outputVarInfo[key],
        OutDom->nvar_OUT[key],
        NUM_OUTPUT_INFO,
        LogInfo
    );
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }

    SW_NC_alloc_unitssw(
        &netCDFOutput->units_sw[key], OutDom->nvar_OUT[key], LogInfo
    );
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }

    SW_NC_alloc_uconv(
        &netCDFOutput->uconv[key], OutDom->nvar_OUT[key], LogInfo
    );
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }

    alloc_activeOutPd(
        &netCDFOutput->activeOutPeriod[key], OutDom->nvar_OUT[key], LogInfo
    );
}

void SW_NCOUT_dealloc_outputkey_var_info(SW_OUT_DOM *OutDom, IntUS k) {
    if (!isnull(OutDom->netCDFOutput.outputVarInfo[k])) {

        for (int varNum = 0; varNum < OutDom->nvar_OUT[k]; varNum++) {

            if (!isnull(OutDom->netCDFOutput.outputVarInfo[k][varNum])) {

                for (int attNum = 0; attNum < NUM_OUTPUT_INFO; attNum++) {

                    if (!isnull(OutDom->netCDFOutput
                                    .outputVarInfo[k][varNum][attNum])) {
                        free(OutDom->netCDFOutput
                                 .outputVarInfo[k][varNum][attNum]);
                        OutDom->netCDFOutput.outputVarInfo[k][varNum][attNum] =
                            NULL;
                    }
                }

                free((void *) OutDom->netCDFOutput.outputVarInfo[k][varNum]);
                OutDom->netCDFOutput.outputVarInfo[k][varNum] = NULL;
            }
        }

        free((void *) OutDom->netCDFOutput.outputVarInfo[k]);
        OutDom->netCDFOutput.outputVarInfo[k] = NULL;
    }

    if (!isnull(OutDom->netCDFOutput.units_sw[k])) {
        for (int varNum = 0; varNum < OutDom->nvar_OUT[k]; varNum++) {
            if (!isnull(OutDom->netCDFOutput.units_sw[k][varNum])) {
                free(OutDom->netCDFOutput.units_sw[k][varNum]);
                OutDom->netCDFOutput.units_sw[k][varNum] = NULL;
            }
        }

        free((void *) OutDom->netCDFOutput.units_sw[k]);
        OutDom->netCDFOutput.units_sw[k] = NULL;
    }

    if (!isnull(OutDom->netCDFOutput.activeOutPeriod[k])) {
        for (int varNum = 0; varNum < OutDom->nvar_OUT[k]; varNum++) {
            if (!isnull(OutDom->netCDFOutput.activeOutPeriod[k][varNum])) {
                free(OutDom->netCDFOutput.activeOutPeriod[k][varNum]);
                OutDom->netCDFOutput.activeOutPeriod[k][varNum] = NULL;
            }
        }

        free((void *) OutDom->netCDFOutput.activeOutPeriod[k]);
        OutDom->netCDFOutput.activeOutPeriod[k] = NULL;
    }

    if (!isnull(OutDom->netCDFOutput.scaleFactors[k])) {
        free((void *) OutDom->netCDFOutput.scaleFactors[k]);
        OutDom->netCDFOutput.scaleFactors[k] = NULL;
    }

    if (!isnull(OutDom->netCDFOutput.addOffsets[k])) {
        free((void *) OutDom->netCDFOutput.addOffsets[k]);
        OutDom->netCDFOutput.addOffsets[k] = NULL;
    }

    if (!isnull(OutDom->netCDFOutput.uconv[k])) {
        for (int varNum = 0; varNum < OutDom->nvar_OUT[k]; varNum++) {
            if (!isnull(OutDom->netCDFOutput.uconv[k][varNum])) {
#if defined(SWNETCDF) && defined(SWUDUNITS)
                cv_free(OutDom->netCDFOutput.uconv[k][varNum]);
#else
                free(OutDom->netCDFOutput.uconv[k][varNum]);
#endif
                OutDom->netCDFOutput.uconv[k][varNum] = NULL;
            }
        }

        free((void *) OutDom->netCDFOutput.uconv[k]);
        OutDom->netCDFOutput.uconv[k] = NULL;
    }

    if (!isnull(OutDom->netCDFOutput.reqOutputVars[k])) {
        free(OutDom->netCDFOutput.reqOutputVars[k]);
        OutDom->netCDFOutput.reqOutputVars[k] = NULL;
    }
}

/**
@brief Allocate memory for files within SW_PATH_OUTPUTS for future
functions to write to/create

@param[out] ncOutFiles Output file names storage array
@param[in] numFiles Number of file names to store/allocate memory for
@param[out] LogInfo Holds information on warnings and errors
*/
void SW_NCOUT_alloc_files(
    char ***ncOutFiles, unsigned int numFiles, LOG_INFO *LogInfo
) {

    unsigned int varNum;

    *ncOutFiles = (char **) Mem_Malloc(
        numFiles * sizeof(char *), "SW_NCOUT_alloc_files", LogInfo
    );
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }

    for (varNum = 0; varNum < numFiles; varNum++) {
        (*ncOutFiles)[varNum] = NULL;
    }
}

/**
@brief Allocate memory to store output variable identifiers for each output
period

@param[out] ncVarIDs Output variable identifiers contained within every
    output file that is created for a key
@param[in] numVars Number of variables within an output key
@param[out] LogInfo Holds information on warnings and errors
*/
void SW_NCOUT_alloc_varids(int ***ncVarIDs, IntUS numVars, LOG_INFO *LogInfo) {
    OutPeriod pd;
    IntUS varNum;

    *ncVarIDs = (int **) Mem_Malloc(
        numVars * sizeof(int *), "SW_NCOUT_alloc_varids", LogInfo
    );
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }

    for (varNum = 0; varNum < numVars; varNum++) {
        (*ncVarIDs)[varNum] = NULL;
    }

    for (varNum = 0; varNum < numVars; varNum++) {
        (*ncVarIDs)[varNum] = (int *) Mem_Malloc(
            SW_OUTNPERIODS * sizeof(int), "SW_NCOUT_alloc_varids", LogInfo
        );
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }

        ForEachOutPeriod(pd) { (*ncVarIDs)[varNum][pd] = -1; }
    }
}

/**
@brief Allocate memory to store the time sizes of each output file

@param[in] numFiles Number of values to allocate for (one for every output file
    in an output period)
@param[out] timeSizes An array of size two to hold the time sizes for every
    output file for a specific output period
@param[out] LogInfo Holds information on warnings and errors
*/
void SW_NCOUT_alloc_timeSizes(
    unsigned int numFiles, size_t **timeSizes, LOG_INFO *LogInfo
) {
    *timeSizes = (size_t *) Mem_Malloc(
        sizeof(size_t) * numFiles, "SW_NCOUT_alloc_timeSizes", LogInfo
    );
    if (LogInfo->stopRun) {
        return;
    }

    Mem_Set(*timeSizes, 0, sizeof(size_t) * numFiles);
}

/**
@brief Allocate memory to store the output file IDs

@param[in] numFiles Number of values to allocate for (one for every output file
    in an output period)
@param[out] fileIDs An array of size [numFiles] to hold all the enabled
    output files' netCDF IDs
@param[out] LogInfo Holds information on warnings and errors
*/
void SW_NCOUT_alloc_outfile_ids(
    unsigned int numFiles, int **fileIDs, LOG_INFO *LogInfo
) {
    unsigned int file;

    *fileIDs = (int *) Mem_Malloc(
        sizeof(int) * numFiles, "SW_NCOUT_alloc_timeSizes", LogInfo
    );

    for (file = 0; file < numFiles; file++) {
        (*fileIDs)[file] = -1;
    }
}

/**
@brief Close all opened output netCDF files

@param[in] openOutFileIDs A list of open output netCDF file IDs
*/
void SW_NCOUT_close_out_files(int openOutFileIDs[][SW_OUTNPERIODS]) {
    int outKey;
    OutPeriod pd;

    ForEachOutKey(outKey) {
        ForEachOutPeriod(pd) {
            if (openOutFileIDs[outKey][pd] > -1) {
                nc_close(openOutFileIDs[outKey][pd]);
                openOutFileIDs[outKey][pd] = -1;
            }
        }
    }
}

/**
@brief Generate all requested netCDF output files that will be written to
instead of CSVs

\p hasConsistentSoilLayerDepths determines if vertical dimension (soil depth)
is represented by
    - soil layer depths (if entire domain has the same soil layer profile)
    - soil layer number (if soil layer profile varies across domain)

@param[in] domFile Name of the domain netCDF
@param[in] isSimDomDiscrete Is simulation domain discrete (site-based)?
    Otherwise, the simulation domain is gridded.
@param[in] outputPrefix Directory path of output files.
@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
    temporal/spatial information for a set of simulation runs
@param[in] nvar_OUT Number of output variables (array of length
SW_OUTNPERIODS).
@param[in] nsl_OUT Number of output soil layer per variable
    (array of size SW_OUTNKEYS by SW_OUTNMAXVARS).
@param[in] npft_OUT Number of output vegtypes per variable
    (array of size SW_OUTNKEYS by SW_OUTNMAXVARS).
@param[in] hasConsistentSoilLayerDepths Flag indicating if all simulation
    run within domain have identical soil layer depths
    (though potentially variable number of soil layers)
@param[in] lyrDepths Depths of soil layers (cm)
@param[in] strideOutYears Number of years to write into an output file
@param[in] startYr Start year of the simulation
@param[in] endYr End year of the simulation
@param[in] baseCalendarYear First year of the entire simulation
@param[out] SW_PathOutputs Struct of type SW_PATH_OUTPUTS which
holds basic information about output files and values
@param[out] LogInfo Holds information on warnings and errors
*/
void SW_NCOUT_create_output_files(
    const char *domFile,
    Bool isSimDomDiscrete,
    const char *outputPrefix,
    SW_DOMAIN *SW_Domain,
    IntUS nvar_OUT[],
    IntUS nsl_OUT[][SW_OUTNMAXVARS],
    IntUS npft_OUT[][SW_OUTNMAXVARS],
    Bool hasConsistentSoilLayerDepths,
    double lyrDepths[],
    int strideOutYears,
    unsigned int startYr,
    unsigned int endYr,
    int baseCalendarYear,
    SW_PATH_OUTPUTS *SW_PathOutputs,
    LOG_INFO *LogInfo
) {
    const Bool timeTrim = swTRUE;

    TimeInt numDaysInMonth[MAX_MONTHS] = {0};
    TimeInt cumDaysInMonth[MAX_MONTHS] = {0};

    Bool primCRSIsGeo =
        SW_Domain->OutDom.netCDFOutput.primary_crs_is_geographic;
    Bool trimOutTime = SW_Domain->OutDom.netCDFOutput.trimOutToSimTime;
    Bool expandSimTime = SW_Domain->OutDom.netCDFOutput.enableExpSimTime;
    Bool uTimeDim = (Bool) (expandSimTime && strideOutYears == -1);

    /* Get latitude/longitude names that were read-in from input file */
    char *readinYName = (primCRSIsGeo) ?
                            SW_Domain->OutDom.netCDFOutput.geo_YAxisName :
                            SW_Domain->OutDom.netCDFOutput.proj_YAxisName;
    char *readinXName = (primCRSIsGeo) ?
                            SW_Domain->OutDom.netCDFOutput.geo_XAxisName :
                            SW_Domain->OutDom.netCDFOutput.proj_XAxisName;

    int key;
    int resSNP = 0;
    OutPeriod pd;
    unsigned int rangeStart;
    unsigned int rangeEnd;
    unsigned int fileNum;

    unsigned int numYears = endYr - startYr + 1;
    unsigned int yearOffset;
    char fileNameBuf[MAX_FILENAMESIZE];
    char yearBuff[10]; // 10 - hold up to YYYY-YYYY
    unsigned int timeSize = 0;
    unsigned int baseTime = 0;
    double startTime;
    unsigned int *numOutFiles = &SW_PathOutputs->numOutFiles;
    const Bool openInPar = swTRUE;
    const int openMode = NC_WRITE;
    int fileID = -1;
    char *tmpOutName = NULL;
    Bool fileExists = swFALSE;
    Bool anyFileExists;

    // Chunks of existing files
#if defined(SWMPI)
    const Bool checkSpaceChunks = swTRUE;
#else
    const Bool checkSpaceChunks = swFALSE;
#endif
    size_t fileChunks[1 + NC_DIMS] = {0};
    size_t runSizes[1 + NC_DIMS] = {0};
    Bool timeMismatch = swFALSE;
    Bool spaceMismatch = swFALSE;
    TimeInt nextYear;
    TimeInt nextDoy;

    double *newTimeVals[SW_OUTNPERIODS] = {NULL};
    double *newTimeBndsVals[SW_OUTNPERIODS] = {NULL};
    size_t expTimeSize[SW_OUTNPERIODS] = {0};

    char periodSuffix[10];
    char *yearFormat;

    yearOffset =
        (strideOutYears == -1) ? numYears : (unsigned int) strideOutYears;

    yearFormat = (strideOutYears == 1) ? (char *) "%d" : (char *) "%d-%d";

    runSizes[1] = SW_Domain->spaceChunk[0];
    runSizes[2] = isSimDomDiscrete ? 0 : SW_Domain->spaceChunk[1];

    // Next simulation day
    Time_sim_day_to_date(
        SW_Domain->startyr,
        SW_Domain->firstSimDoy,
        SW_Domain->startSimDay,
        &nextYear,
        &nextDoy
    );

    Time_init_model(numDaysInMonth);
    Time_new_year(SW_Domain->endyr, numDaysInMonth, cumDaysInMonth);

    ForEachOutKey(key) {
        if (nvar_OUT[key] > 0 && SW_Domain->OutDom.use[key]) {
            SW_NCOUT_alloc_varids(
                &SW_PathOutputs->ncOutVarIDs[key], nvar_OUT[key], LogInfo
            );
            checkJumpToLabel(LogInfo->stopRun, freeMem);

            // Loop over requested output periods (which may vary for each
            // outkey)
            ForEachOutPeriod(pd) {
                if (!SW_Domain->OutDom.netCDFOutput.outPdHasActVar[key][pd]) {
                    continue;
                }

                baseTime = outTimes[pd];
                rangeStart = startYr;
                anyFileExists = swFALSE;

                (void
                ) sw_memccpy(periodSuffix, (char *) pd2longstr[pd], '\0', 10);
                Str_ToLower(periodSuffix, periodSuffix);

                SW_NCOUT_alloc_files(
                    &SW_PathOutputs->ncOutFiles[key][pd], *numOutFiles, LogInfo
                );
                checkJumpToLabel(LogInfo->stopRun, freeMem);

                SW_NCOUT_alloc_timeSizes(
                    *numOutFiles,
                    &SW_PathOutputs->outTimeChunks[key][pd],
                    LogInfo
                );
                checkJumpToLabel(LogInfo->stopRun, freeMem);

                for (fileNum = 0; fileNum < *numOutFiles; fileNum++) {
                    rangeEnd = rangeStart + yearOffset;
                    rangeEnd = (rangeEnd > endYr && trimOutTime) ? endYr + 1 :
                                                                   rangeEnd;

                    if (strideOutYears > -1 || !expandSimTime) {
                        (void) snprintf(
                            yearBuff, 10, yearFormat, rangeStart, rangeEnd - 1
                        );
                        resSNP = snprintf(
                            fileNameBuf,
                            sizeof fileNameBuf,
                            "%s%s_%s_%s.nc",
                            outputPrefix,
                            key2str[key],
                            yearBuff,
                            periodSuffix
                        );
                    } else {
                        // Hold up to YYYY-Inf
                        (void) snprintf(yearBuff, 9, "%d-Inf", rangeStart);
                        resSNP = snprintf(
                            fileNameBuf,
                            sizeof fileNameBuf,
                            "%s%s_%s_%s.nc",
                            outputPrefix,
                            key2str[key],
                            yearBuff,
                            periodSuffix
                        );
                    }
                    if (resSNP < 0 ||
                        (unsigned) resSNP >= (sizeof fileNameBuf)) {
                        LogError(
                            LogInfo,
                            LOGERROR,
                            "nc-output file name '%s' is too long.",
                            fileNameBuf
                        );
                        goto freeMem; // Exit function prematurely due to error
                    }

                    SW_PathOutputs->ncOutFiles[key][pd][fileNum] =
                        Str_Dup(fileNameBuf, LogInfo);
                    checkJumpToLabel(LogInfo->stopRun, freeMem);

                    fileExists = FileExists(fileNameBuf);
#if defined(SWMPI)
                    MPI_Barrier(MPI_COMM_WORLD);
#endif
                    timeSize = SW_NCOUT_calc_timeSize(
                        SW_Domain,
                        rangeStart,
                        rangeEnd,
                        baseTime,
                        trimOutTime,
                        pd,
                        numDaysInMonth,
                        cumDaysInMonth
                    );

                    if (expandSimTime && fileNum == *numOutFiles - 1 &&
                        expTimeSize[pd] == 0) {

                        expTimeSize[pd] = SW_NCOUT_calc_timeSize(
                            SW_Domain,
                            rangeStart,
                            endYr + 1,
                            baseTime,
                            timeTrim,
                            pd,
                            numDaysInMonth,
                            cumDaysInMonth
                        );
                    }

                    // Calculate for each file: files of earlier years may
                    // have been created by a previous run
                    startTime = SW_NCOUT_calc_file_startTime(
                        pd, (TimeInt) baseCalendarYear, rangeStart
                    );

                    if (fileExists) {
                        anyFileExists = swTRUE;

                        SW_NC_check(
                            SW_Domain,
                            &fileID,
                            fileNameBuf,
                            openInPar,
                            openMode,
                            LogInfo
                        );
                        checkJumpToLabel(LogInfo->stopRun, freeMem);

                        check_output_file_startTime(
                            fileNameBuf,
                            fileID,
                            startTime,
                            baseCalendarYear,
                            LogInfo
                        );

                        // Existing files keep their chunks
                        get_file_chunks(
                            fileID,
                            &SW_Domain->OutDom,
                            key,
                            pd,
                            isSimDomDiscrete ? 1 : 2,
                            fileChunks
                        );
                        SW_PathOutputs->outTimeChunks[key][pd][fileNum] =
                            fileChunks[0];

                        // Files of earlier years are already complete
                        if (rangeEnd > nextYear) {
                            runSizes[0] = SW_Domain->OutDom.nrow_OUT[key][pd];
                            SW_NCOUT_check_chunks(
                                fileNameBuf,
                                fileChunks,
                                runSizes,
                                checkSpaceChunks,
                                (Bool) (SW_Domain->rank == ROOT_PROC),
                                &timeMismatch,
                                &spaceMismatch,
                                LogInfo
                            );
                        }

                        if (strideOutYears == -1 && !LogInfo->stopRun) {
                            add_new_temp_to_unlimited(
                                fileID,
                                pd,
                                rangeStart,
                                SW_Domain->OutDom.netCDFOutput.posTimeInBnds,
                                startTime,
                                timeSize,
                                &newTimeVals[pd],
                                &newTimeBndsVals[pd],
                                LogInfo
                            );
                        }

                        if (fileID > -1) {
                            nc_close(fileID);
                            fileID = -1;
                        }
                    } else {
                        if (timeSize > 0) {
                            check_missing_output_file(
                                SW_Domain, fileNameBuf, pd, rangeStart, LogInfo
                            );
                            checkJumpToLabel(LogInfo->stopRun, freeMem);
                        }

                        SW_PathOutputs->outTimeChunks[key][pd][fileNum] =
                            SW_Domain->OutDom.netCDFOutput
                                .fileTimeChunk[key][pd];

                        /* Create the file under a temporary name and rename
                           it when complete (before the barrier): a kill, a
                           crash, or a full disk does not leave an incomplete
                           file under the final name (which would fail
                           SW_NC_check() in all later runs) */
                        if (SW_Domain->rank == ROOT_PROC && timeSize > 0) {
                            tmpOutName = SW_NC_tmp_name(fileNameBuf, LogInfo);
                        }
                        if (!isnull(tmpOutName)) {
                            create_output_file(
                                &SW_Domain->OutDom,
                                uTimeDim,
                                SW_Domain->spaceChunk,
                                SW_Domain->OutDom.netCDFOutput
                                    .fileTimeChunk[key][pd],
                                domFile,
                                isSimDomDiscrete,
                                tmpOutName,
                                (OutKey) key,
                                pd,
                                nvar_OUT[key],
                                nsl_OUT[key],
                                npft_OUT[key],
                                hasConsistentSoilLayerDepths,
                                lyrDepths,
                                timeSize,
                                rangeStart,
                                baseCalendarYear,
                                &startTime,
                                SW_Domain->OutDom.netCDFOutput.deflateLevel,
                                readinYName,
                                readinXName,
                                &fileID,
                                LogInfo
                            );

                            SW_NC_close_new_file(&fileID, fileNameBuf, LogInfo);
                            SW_NC_commit_tmp(tmpOutName, fileNameBuf, LogInfo);
                            free(tmpOutName);
                            tmpOutName = NULL;
                        }
                        checkJumpToLabel(LogInfo->stopRun, freeMem);
#if defined(SWMPI)
                        SW_MPI_Barrier(MPI_COMM_WORLD);
#endif
                    }
                    checkJumpToLabel(LogInfo->stopRun, freeMem);

                    rangeStart = rangeEnd;

                    /* Honor a stop request between files (each file is
                       complete; a later run creates the missing files);
                       the caller checks again and stops */
                    if (SW_CTL_stop_requested()) {
                        goto freeMem;
                    }
                }

                if (isnull(SW_PathOutputs->outTimeSizes[pd])) {
                    SW_NCOUT_alloc_timeSizes(
                        *numOutFiles, &SW_PathOutputs->outTimeSizes[pd], LogInfo
                    );
                    checkJumpToLabel(LogInfo->stopRun, freeMem);

                    store_time_sizes(
                        SW_PathOutputs->ncOutFiles[key][pd],
                        *numOutFiles,
                        expTimeSize[pd],
                        &SW_PathOutputs->outTimeSizes[pd],
                        LogInfo
                    );
                    checkJumpToLabel(LogInfo->stopRun, freeMem);
                }

                get_outvar_ids(
                    SW_Domain->OutDom.netCDFOutput.outputVarInfo[key],
                    nvar_OUT[key],
                    SW_PathOutputs->ncOutFiles[key][pd],
                    pd,
                    SW_PathOutputs->ncOutVarIDs[key],
                    LogInfo
                );
                checkJumpToLabel(LogInfo->stopRun, freeMem);

                // Check all files if any of them was created by a previous run:
                // also a file other than the last one may be too short if the
                // end of the simulation was changed
                if (pd != eSW_NoTime && anyFileExists) {
                    check_output_file_vars(
                        SW_Domain,
                        SW_PathOutputs,
                        baseTime,
                        yearOffset,
                        key,
                        pd,
                        numDaysInMonth,
                        cumDaysInMonth,
                        LogInfo
                    );
                    checkJumpToLabel(LogInfo->stopRun, freeMem);
                }
            }
        }
    }

freeMem:
    ForEachOutPeriod(pd) {
        if (!isnull(newTimeVals[pd])) {
            free(newTimeVals[pd]);
        }

        if (!isnull(newTimeBndsVals[pd])) {
            free(newTimeBndsVals[pd]);
        }
    }
}

/** Create unit converters for output variables

This function requires previous calls to
    - SW_NCOUT_alloc_output_var_info() to initialize
      SW_Output[key].uconv[varIndex] to NULL
    - SW_NCOUT_read_out_vars() to obtain user requested output units
    - SW_OUT_set_out_counts() to set GenOutput.nvar_OUT for argument nVars

@param[in,out] OutDom Struct of type SW_OUT_DOM that holds output
    information that do not change throughout simulation runs
@param[out] LogInfo Holds information on warnings and errors
*/
void SW_NCOUT_create_units_converters(SW_OUT_DOM *OutDom, LOG_INFO *LogInfo) {
    int varIndex;
    int key;

    SW_NETCDF_OUT *netCDFOutput = &OutDom->netCDFOutput;

#if defined(SWUDUNITS)
    ut_system *system;
    ut_unit *unitFrom;
    ut_unit *unitTo;

    /* silence udunits2 error messages */
    ut_set_error_message_handler(ut_ignore);

    /* Load unit system database */
    system = ut_read_xml(NULL);
#endif

    ForEachOutKey(key) {
        if (!OutDom->use[key]) {
            continue; // Skip key iteration
        }

        for (varIndex = 0; varIndex < OutDom->nvar_OUT[key]; varIndex++) {
            if (!netCDFOutput->reqOutputVars[key][varIndex]) {
                continue; // Skip variable iteration
            }

#if defined(SWUDUNITS)
            if (!isnull(netCDFOutput->units_sw[key][varIndex])) {
                unitFrom = ut_parse(
                    system, netCDFOutput->units_sw[key][varIndex], UT_UTF8
                );
                unitTo = ut_parse(
                    system,
                    OutDom->netCDFOutput
                        .outputVarInfo[key][varIndex][UNITS_INDEX],
                    UT_UTF8
                );

                if (ut_are_convertible(unitFrom, unitTo)) {
                    // netCDFOutput.uconv[key][varIndex] was previously
                    // to NULL initialized
                    netCDFOutput->uconv[key][varIndex] =
                        ut_get_converter(unitFrom, unitTo);
                }

                if (isnull(netCDFOutput->uconv[key][varIndex])) {
                    // ut_are_convertible() is false or ut_get_converter()
                    // failed
                    LogError(
                        LogInfo,
                        LOGWARN,
                        "Units of variable '%s' cannot get converted from "
                        "internal '%s' to requested '%s'. "
                        "Output will use internal units.",
                        netCDFOutput
                            ->outputVarInfo[key][varIndex][VARNAME_INDEX],
                        netCDFOutput->units_sw[key][varIndex],
                        netCDFOutput->outputVarInfo[key][varIndex][UNITS_INDEX]
                    );

                    /* converter is not available: output in internal units
                     */
                    free(netCDFOutput->outputVarInfo[key][varIndex][UNITS_INDEX]
                    );
                    netCDFOutput->outputVarInfo[key][varIndex][UNITS_INDEX] =
                        Str_Dup(netCDFOutput->units_sw[key][varIndex], LogInfo);
                }

                ut_free(unitFrom);
                ut_free(unitTo);
            }

#else
            /* udunits2 is not available: output in internal units */
            free(netCDFOutput->outputVarInfo[key][varIndex][UNITS_INDEX]);
            if (!isnull(netCDFOutput->units_sw[key][varIndex])) {
                netCDFOutput->outputVarInfo[key][varIndex][UNITS_INDEX] =
                    Str_Dup(netCDFOutput->units_sw[key][varIndex], LogInfo);
            }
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
@brief Write values to output variables in previously-created
output netCDF files

Output of a key and period is written to the output files if the current block
of time steps is complete (see SW_NCOUT_set_block_size()). On the last day that
a run simulates, a forced write (`forceWriteOut`) additionally writes incomplete
blocks, but only the time steps that are filled; later time steps keep the
values of the file, i.e., the fill value if they were not yet simulated.

This function must be called once for each day with output, also if nothing is
written, because it advances the output buffer to the next time step.

@param[in,out] OutDom Struct of type SW_OUT_DOM that holds output
    information; returns with updated position and length of the next block
@param[in,out] p_OUT Array of accumulated output values throughout
    simulation years; written values are converted to the output units
    and then reset to the fill value
@param[in] numFilesPerKey Number of output netCDFs each output key will
    have (same amount for each key)
@param[in] nSites Total number of sites in the process' subdomain that will
    be written out
@param[in] nActiveSites Number of active sites in the process' subdomain
@param[in] starts A list of size NC_DIMS specifying the start
    indices used when writing the program's/process' subdomain
    using the netCDF library
@param[in] counts A list of size NC_DIMS specifying the count
    indices used when writing the program's/process' subdomain
    using the netCDF library
@param[in] tempShortVals An allocated space to store temporary packed output
variables of type short
@param[in] tempIntVals An allocated space to store temporary packed output
variables of type int
@param[in] openOutFileIDs Lists of file IDs of open output netCDF files;
    only used if SWMPI is enabled, otherwise is NULL
@param[in] fileNames A list of each output netCDF file names
@param[in] outVarIDs A list of size SW_OUTNKEYS holding lists of
    output variable IDs per output period
@param[in] isSimDomDiscrete Is simulation domain discrete (site-based)?
    Otherwise, the simulation domain is gridded.
@param[in] forceWriteOut Specifies if blocks are written even if they are
    incomplete; this is true on the last day that a run simulates, i.e., at
    the end of the simulation or of the requested number of days (option `-s`),
    after a stop request (signal), or after a program-level error
@param[in] writeit Array of size SW_OUTNPERIODS specifying if output of a
period is written today (the period ended and it is output, see
SW_OUT_new_day())
@param[in,out] irow_OUT Current time step of the output buffer for each output
    key and period, i.e., the number of time steps that were filled before
    today; returns with the time step that is filled next
@param[in] timeSizes An array of size two to hold the time sizes for every
    output file for a specific output period
@param[in] timeChunks Length of the time chunks of every output file for each
    output key and period
@param[out] LogInfo Holds information on warnings and errors
*/
void SW_NCOUT_write_output(
    SW_OUT_DOM *OutDom,
    double *p_OUT[][SW_OUTNPERIODS],
    unsigned int numFilesPerKey,
    size_t nSites,
    size_t nActiveSites,
    size_t starts[],
    size_t counts[],
    const short *tempShortVals,
    const int *tempIntVals,
    int openOutFileIDs[][SW_OUTNPERIODS],
    char **fileNames[][SW_OUTNPERIODS],
    int **outVarIDs[],
    Bool isSimDomDiscrete,
    Bool forceWriteOut,
    const Bool writeit[],
    size_t irow_OUT[][SW_OUTNPERIODS],
    size_t *timeSizes[],
    size_t *timeChunks[][SW_OUTNPERIODS],
    LOG_INFO *LogInfo
) {
    const size_t startSiteIndex = 0;

    int key;
    OutPeriod pd;
    double *p_OUTValPtr = NULL;
    void *writePtr = NULL;
    char *varType;
    double scale_factor;
    double add_offset;
    unsigned int fileNum;
    int *currFileID;
    int varNum;
    int varID = -1;
    char *fileName;

    size_t count[MAX_NUM_DIMS] = {0};
    size_t start[MAX_NUM_DIMS] = {0};
    size_t pOUTIndex;
    size_t timeSize = 0;
    size_t countTotal = 0;
    int vertSize;
    int pftSize;
    size_t startTime;
    size_t startFile;
    size_t finalFile;
    size_t totTimeSize;
    size_t nFilledRows;
    Bool writtenOutAlready;
    size_t startTimeIndex;
    size_t timeLeft;

    IntU numFilesToWrite[SW_OUTNKEYS][SW_OUTNPERIODS] = {{0}};
    size_t newStartIndices[SW_OUTNKEYS][SW_OUTNPERIODS] = {{0}};

    int accVar;

    size_t numElem = 0;
    size_t valNum;

    ForEachOutPeriod(pd) {
        if (!writeit[pd] && !forceWriteOut) {
            continue; // Skip period iteration
        }

        ForEachOutKey(key) {
            if (!OutDom->netCDFOutput.outPdHasActVar[key][pd] ||
                OutDom->nvar_OUT[key] == 0 || !OutDom->use[key]) {

                continue; // Skip key iteration
            }

            /* Number of filled time steps in the buffer: the current one is
               filled only if the period is output today */
            nFilledRows = irow_OUT[key][pd] + (writeit[pd] ? 1 : 0);

            /* Nothing to write, or still in the process of storing */
            if (nFilledRows == 0 ||
                (nFilledRows < OutDom->netCDFOutput.nBlockRows[key][pd] &&
                 !forceWriteOut)) {

                irow_OUT[key][pd] = nFilledRows;
                continue; // Skip key iteration
            }

            irow_OUT[key][pd] = 0; // Start a new block

            writtenOutAlready = get_num_out_files(
                numFilesPerKey,
                OutDom->netCDFOutput.runOutFileIndex[key][pd],
                timeSizes[pd],
                OutDom->netCDFOutput.outTempStart[key][pd],
                nFilledRows,
                &numFilesToWrite[key][pd],
                &newStartIndices[key][pd]
            );
            if (writtenOutAlready) {
                continue;
            }

            startTime = OutDom->netCDFOutput.outTempStart[key][pd];
            startTimeIndex = 0;

            // Loop over output time-slices
            // Keep track of time across time-sliced files per outkey
            startFile = OutDom->netCDFOutput.runOutFileIndex[key][pd];
            finalFile = startFile + numFilesToWrite[key][pd] - 1;
            totTimeSize = nFilledRows;
            for (fileNum = startFile; fileNum <= finalFile; fileNum++) {
                fileName = fileNames[key][pd][fileNum];

                currFileID = &openOutFileIDs[key][pd];

                if (*currFileID == -1) {
                    // Should only possibly be the last file only -- meaning
                    // a time size of 0
                    if (!FileExists(fileName)) {
                        continue;
                    }

                    SW_NC_open_mode(fileName, NC_WRITE, currFileID, LogInfo);
                    checkReturn(LogInfo->stopRun);

#if defined(SWMPI)
                    for (accVar = 0; accVar < OutDom->nvar_OUT[key]; accVar++) {
                        varID = outVarIDs[key][accVar][pd];

                        if (varID > -1) {
                            SW_NC_toggle_par_access(
                                *currFileID, varID, NC_COLLECTIVE, LogInfo
                            );
                            checkReturn(LogInfo->stopRun);
                        }
                    }
#else
                    /* Blocks end at chunk boundaries, i.e., written chunks
                       are not needed again: do not keep them in memory
                       (default: up to 64 MiB per variable until the file is
                       closed) */
                    for (accVar = 0; accVar < OutDom->nvar_OUT[key]; accVar++) {
                        varID = outVarIDs[key][accVar][pd];

                        if (!OutDom->netCDFOutput.reqOutputVars[key][accVar] ||
                            !OutDom->netCDFOutput
                                 .activeOutPeriod[key][accVar][pd] ||
                            varID < 0) {

                            continue; // Skip variables that are not written
                        }

                        if (nc_set_var_chunk_cache(
                                *currFileID, varID, 0, 1, 0.0F
                            ) != NC_NOERR) {

                            LogError(
                                LogInfo,
                                LOGERROR,
                                "Could not set the chunk cache of a variable "
                                "in '%s'.",
                                fileName
                            );
                            return; // Exit function prematurely due to error
                        }
                    }
#endif
                }

                // Get size of the "time" dimension
                timeSize = timeSizes[pd][fileNum];
                if (timeSize == 0) {
                    continue;
                }

                if (startFile == finalFile) {
                    timeLeft = timeSizes[pd][fileNum] - startTime;

                    if (fileNum == numFilesPerKey - 1 &&
                        timeLeft <= nFilledRows) {

                        timeSize = timeLeft;
                    } else {
                        timeSize = nFilledRows;
                    }
                } else {
                    if (fileNum != startFile && fileNum != finalFile) {
                        timeSize = timeSizes[pd][fileNum];
                    } else if (fileNum == startFile) {
                        timeSize = timeSizes[pd][fileNum] - startTime;
                    } else {
                        timeSize = (totTimeSize > timeSizes[pd][fileNum]) ?
                                       timeSizes[pd][fileNum] :
                                       totTimeSize;
                    }
                }

                for (varNum = 0; varNum < OutDom->nvar_OUT[key]; varNum++) {
                    if (!OutDom->netCDFOutput.reqOutputVars[key][varNum] ||
                        !OutDom->netCDFOutput
                             .activeOutPeriod[key][varNum][pd]) {

                        continue; // Skip variable iteration
                    }

                    // Locate correct slice in netCDF to write to
                    varID = outVarIDs[key][varNum][pd];

                    get_vardim_write_start_counts(
                        isSimDomDiscrete,
                        counts,
                        starts,
                        startTime,
                        timeSize,
                        OutDom->nsl_OUT[key][varNum],
                        OutDom->npft_OUT[key][varNum],
                        count,
                        start,
                        &countTotal
                    );

                    pOUTIndex =
                        OutDom->netCDFOutput.iOUToffset[key][pd][varNum];

                    // 1 if no soil layers
                    vertSize = (OutDom->nsl_OUT[key][varNum] > 0) ?
                                   OutDom->nsl_OUT[key][varNum] :
                                   1;

                    // 1 if no vegtypes
                    pftSize = (OutDom->npft_OUT[key][varNum] > 0) ?
                                  OutDom->npft_OUT[key][varNum] :
                                  1;

                    pOUTIndex += iOUTnc(
                        startTimeIndex,
                        0,
                        startSiteIndex,
                        0,
                        vertSize,
                        nSites,
                        pftSize
                    );

                    if (nActiveSites > 0) {
                        p_OUTValPtr = &p_OUT[key][pd][pOUTIndex];

                        /* Convert units if udunits2 and if converter
                         * available
                         */
                        numElem = countTotal * nSites;
#if defined(SWUDUNITS)
                        if (!isnull(OutDom->netCDFOutput.uconv[key][varNum])) {
                            for (valNum = 0; valNum < numElem; valNum++) {
                                if (p_OUTValPtr[valNum] != FILL_DOUBLE) {
                                    p_OUTValPtr[valNum] = cv_convert_double(
                                        OutDom->netCDFOutput.uconv[key][varNum],
                                        p_OUTValPtr[valNum]
                                    );
                                }
                            }
                        }
#endif
                    } else {
                        // Don't write output if a process has no active
                        // sites; this seems to increase the file size even
                        // if we are just writing fill values
                        // (NC_FILL_DOUBLE)
                        count[0] = 0;
                    }

                    if (nActiveSites == 0) {
                        writePtr = NULL;
                    } else {
                        writePtr = (void *) p_OUTValPtr;

                        varType = OutDom->netCDFOutput
                                      .outputVarInfo[key][varNum][OUTPUT_TYPE];
                        if (Str_CompareI(varType, (char *) "double") != 0) {
                            scale_factor =
                                OutDom->netCDFOutput.scaleFactors[key][varNum];
                            add_offset =
                                OutDom->netCDFOutput.addOffsets[key][varNum];

                            pack_output_values(
                                varType,
                                numElem,
                                scale_factor,
                                add_offset,
                                p_OUTValPtr,
                                (short *) tempShortVals,
                                (int *) tempIntVals
                            );

                            if (Str_CompareI(varType, (char *) "short") == 0) {
                                writePtr = (void *) tempShortVals;
                            } else {
                                writePtr = (void *) tempIntVals;
                            }
                        }
                    }

                    /* For current variable x output period,
                        write out all values across vegtypes and soil layers
                        (if any) for current time-chunk
                    */
                    SW_NC_write_vals(
                        &varID,
                        *currFileID,
                        NULL,
                        writePtr,
                        start,
                        count,
                        LogInfo
                    );

                    /*
                        Sync after every write to decrease the likelihood
                        of a deadlock due to parallel coordination done by
                        the netCDF-C library
                    */
                    nc_sync(*currFileID);
                    checkReturn(LogInfo->stopRun);

                    /* Reset written values: a later time chunk must not
                       hold values of this chunk */
                    if (nActiveSites > 0) {
                        for (valNum = 0; valNum < numElem; valNum++) {
                            p_OUTValPtr[valNum] = NC_FILL_DOUBLE;
                        }
                    }
                }

                if (startFile != finalFile) {
                    startTime = 0;
                    if (fileNum == finalFile) {
                        startTime = totTimeSize;
                    }
                }

                totTimeSize -= timeSize;
                startTimeIndex += timeSize;

                if (fileNum < finalFile || newStartIndices[key][pd] == 0) {
                    nc_close(*currFileID);
                    *currFileID = -1;
                }
            }

            OutDom->netCDFOutput.runOutFileIndex[key][pd] = finalFile;

            // If the write goes to the very last time step of a file,
            // increment the index to the next file to start next write

            // If it's the last file of the simulation, we will skip any
            // more writes because <start file index> == <number of
            // output files in key/pd>
            if (newStartIndices[key][pd] == 0) {
                OutDom->netCDFOutput.runOutFileIndex[key][pd]++;
            }

            OutDom->netCDFOutput.outTempStart[key][pd] =
                newStartIndices[key][pd];

            SW_NCOUT_set_block_size(
                &OutDom->netCDFOutput,
                key,
                pd,
                OutDom->nrow_OUT[key][pd],
                numFilesPerKey,
                timeSizes[pd],
                timeChunks[key][pd]
            );
        }
    }

#if !defined(SWUDUNITS)
    (void) countTotal;
#endif
}

/**
@brief Deconstruct output netCDF information

@param[in,out] SW_netCDFOut Constant netCDF output file information
*/
void SW_NCOUT_deconstruct(SW_NETCDF_OUT *SW_netCDFOut) {

    int index;
    char **freeArr[NUM_NCOUT_STRS];

    get_str_members(SW_netCDFOut, freeArr);

    for (index = 0; index < NUM_NCOUT_STRS; index++) {
        if (!isnull(*(freeArr[index]))) {
            free(*(freeArr[index]));
            *(freeArr[index]) = NULL;
        }
    }
}

/**
@brief Copy a source instance of output netCDF information

This is not a complete deep copy:
- Copied are all values (e.g., `strideOutYears`, `deflateLevel`,
  `iOUToffset`, standard parallels) and all string members
  (as new strings; see `get_str_members()`).
- Not copied is the per-key information of output variables
  (`reqOutputVars`, `outputVarInfo`, `units_sw`, `uconv`, `scaleFactors`,
  `addOffsets`, `activeOutPeriod`); these pointers are `NULL` in the
  destination. A source that holds any of them is an error.

Reasons for not copying the per-key information:
- The only caller, `SW_DOM_deepCopy()`, is used only by the unit-test fixture,
  whose template domain frees the per-key information before it is copied;
  simulation runs use one domain and never copy it.
  A copy of the per-key information would therefore be code that never runs.
- The unit converters (`uconv`) cannot be duplicated (udunits2 offers no
  function that copies a `cv_converter`); they would have to be built anew
  from the units and the unit system.

An error is reported instead of silently leaving out the per-key information,
so that a future caller does not receive an incomplete copy unnoticed.

@param[in] source_output Source output netCDF information to copy
@param[out] dest_output Destination output netCDF information;
    on error, its string and per-key pointers are `NULL` or point to its own
    memory, i.e., it can be deconstructed safely
@param[out] LogInfo Holds information on warnings and errors
*/
void SW_NCOUT_deepCopy(
    SW_NETCDF_OUT *source_output, SW_NETCDF_OUT *dest_output, LOG_INFO *LogInfo
) {

    int index;
    int key;
    char **srcStrs[NUM_NCOUT_STRS];
    char **destStrs[NUM_NCOUT_STRS];

    memcpy(dest_output, source_output, sizeof(*dest_output));

    /* Remove pointers to memory of the source from the destination */
    get_str_members(source_output, srcStrs);
    get_str_members(dest_output, destStrs);

    for (index = 0; index < NUM_NCOUT_STRS; index++) {
        *destStrs[index] = NULL;
    }

    ForEachOutKey(key) {
        dest_output->reqOutputVars[key] = NULL;
        dest_output->outputVarInfo[key] = NULL;
        dest_output->units_sw[key] = NULL;
        dest_output->uconv[key] = NULL;
        dest_output->scaleFactors[key] = NULL;
        dest_output->addOffsets[key] = NULL;
        dest_output->activeOutPeriod[key] = NULL;
    }

    /* Per-key information of output variables is not copied (see above) */
    ForEachOutKey(key) {
        if (!isnull(source_output->reqOutputVars[key]) ||
            !isnull(source_output->outputVarInfo[key]) ||
            !isnull(source_output->units_sw[key]) ||
            !isnull(source_output->uconv[key]) ||
            !isnull(source_output->scaleFactors[key]) ||
            !isnull(source_output->addOffsets[key]) ||
            !isnull(source_output->activeOutPeriod[key])) {

            LogError(
                LogInfo,
                LOGERROR,
                "Copy of per-key netCDF output information "
                "(output key '%s') is not supported.",
                key2str[key]
            );
            return; // Exit function prematurely due to error
        }
    }

    for (index = 0; index < NUM_NCOUT_STRS; index++) {
        if (!isnull(*srcStrs[index])) {
            *destStrs[index] = Str_Dup(*srcStrs[index], LogInfo);
            if (LogInfo->stopRun) {
                return; // Exit function prematurely due to error
            }
        }
    }
}

/**
@brief Read invariant netCDF information (attributes/CRS) from input file

@param[in] startYr Start year of the simulation
@param[in,out] SW_netCDFOut Constant netCDF output file information
@param[in,out] SW_PathInputs Struct holding all information about the
programs path/files
@param[out] LogInfo Holds information on warnings and errors
*/
void SW_NCOUT_read_atts(
    TimeInt startYr,
    SW_NETCDF_OUT *SW_netCDFOut,
    SW_PATH_INPUTS *SW_PathInputs,
    LOG_INFO *LogInfo
) {

    static const char *possibleKeys[] = {
        "title",
        "author",
        "institution",
        "comment",
        "primary_crs",

        "geo_crs_name",
        "geo_long_name",
        "geo_grid_mapping_name",
        "geo_crs_wkt",
        "geo_longitude_of_prime_meridian",
        "geo_semi_major_axis",
        "geo_inverse_flattening",

        "proj_crs_name",
        "proj_long_name",
        "proj_grid_mapping_name",
        "proj_crs_wkt",
        "proj_longitude_of_prime_meridian",
        "proj_semi_major_axis",
        "proj_inverse_flattening",
        "proj_datum",
        "proj_units",
        "proj_standard_parallel",
        "proj_longitude_of_central_meridian",
        "proj_latitude_of_projection_origin",
        "proj_false_easting",
        "proj_false_northing",

        "strideOutYears",
        "baseCalendarYear",
        "deflateLevel",
        "geo_XAxisName",
        "geo_YAxisName",
        "proj_XAxisName",
        "proj_YAxisName",
        "siteName",
        "posTimeInBnds",
        "posVerticalInBnds",
        "trimOutputToSimulationTime",
        "enableExpandedSimulationTime"
    };
    static const Bool requiredKeys[] = {
        swTRUE,  // title
        swTRUE,  // author
        swTRUE,  // institution
        swFALSE, // comment
        swTRUE,  // primary_crs
        swTRUE,  // geo_crs_name
        swTRUE,  // geo_long_name
        swTRUE,  // geo_grid_mapping_name
        swTRUE,  // geo_crs_wkt
        swTRUE,  // geo_longitude_of_prime_meridian
        swTRUE,  // geo_semi_major_axis
        swTRUE,  // geo_inverse_flattening
        swFALSE, // proj_crs_name (see requiredProjKeys)
        swFALSE, // proj_long_name (see requiredProjKeys)
        swFALSE, // proj_grid_mapping_name (see requiredProjKeys)
        swFALSE, // proj_crs_wkt (see requiredProjKeys)
        swFALSE, // proj_longitude_of_prime_meridian
        swFALSE, // proj_semi_major_axis
        swFALSE, // proj_inverse_flattening
        swFALSE, // proj_datum (see requiredProjKeys)
        swFALSE, // proj_units (see requiredProjKeys)
        swFALSE, // proj_standard_parallel (required for some projections)
        swFALSE, // proj_longitude_of_central_meridian
        swFALSE, // proj_latitude_of_projection_origin
        swFALSE, // proj_false_easting
        swFALSE, // proj_false_northing
        swFALSE, // strideOutYears
        swTRUE,  // baseCalendarYear
        swFALSE, // deflateLevel
        swTRUE,  // geo_XAxisName
        swTRUE,  // geo_YAxisName
        swFALSE, // proj_XAxisName (see requiredProjKeys)
        swFALSE, // proj_YAxisName (see requiredProjKeys)
        swFALSE, // siteName (required for site domains, see SW_NC_read())
        swFALSE, // posTimeInBnds
        swFALSE, // posVerticalInBnds
        swFALSE, // trimOutputToSimulationTime
        swFALSE  // enableExpandedSimulationTime
    };
    // Text keys that are required if the primary CRS is projected
    static const int requiredProjKeys[] = {12, 13, 14, 15, 19, 20, 31, 32};
    const int numProjKeys =
        (int) (sizeof requiredProjKeys / sizeof requiredProjKeys[0]);

#if defined(SWDEBUG)
    // Compile-time check (C99): division by zero if a table has the wrong size
    enum {
        checkTableSizes =
            1 /
            (sizeof possibleKeys / sizeof possibleKeys[0] == NUM_ATT_IN_KEYS &&
             sizeof requiredKeys / sizeof requiredKeys[0] == NUM_ATT_IN_KEYS)
    };
#endif

    Bool hasKeys[NUM_ATT_IN_KEYS] = {swFALSE};

    FILE *f;
    char inbuf[LARGE_VALUE];
    char value[LARGE_VALUE];
    char key[35]; // 35 - Max key size
    char *MyFileName;
    int keyID;
    int n;
    int scanRes;
    double num1 = 0;
    double num2 = 0;
    Bool infVal = swFALSE;

    double inBufdoubleRes = 0.;
    int inBufintRes = 0;
    char numOneStr[20];
    char numTwoStr[20];

    Bool doIntConv;
    Bool doDoubleConv;

    MyFileName = SW_PathInputs->txtInFiles[eNCInAtt];
    f = OpenFile(MyFileName, "r", LogInfo);
    if (LogInfo->stopRun) {
        LogError(
            LogInfo,
            LOGERROR,
            "Could not open the required file %s",
            SW_PathInputs->txtInFiles[eNCInAtt]
        );
        return; // Exit function prematurely due to error
    }

    while (GetALine(f, inbuf, LARGE_VALUE, LogInfo)) {

        scanRes = sscanf(inbuf, "%34s %s", key, value);

        if (scanRes < 2) {
            LogError(
                LogInfo,
                LOGERROR,
                "Not enough values for a valid key-value pair in %s.",
                MyFileName
            );
            goto closeFile;
        }

        // Check if the key is "long_name" or "crs_wkt"
        if (strstr(key, "long_name") != NULL ||
            strstr(key, "crs_wkt") != NULL) {

            // Reread the like and get the entire value (includes spaces)
            scanRes = sscanf(inbuf, "%34s %[^\n]", key, value);
            if (scanRes < 2) {
                LogError(
                    LogInfo,
                    LOGERROR,
                    "Not enough values for a valid key-value pair in %s.",
                    MyFileName
                );
                goto closeFile;
            }
        }

        keyID = key_to_id(key, possibleKeys, NUM_ATT_IN_KEYS);
        set_hasKey(keyID, possibleKeys, hasKeys, LogInfo);
        // set_hasKey() does not produce errors, only warnings possible

        /* Check to see if the line number contains a double or integer
         * value */
        doIntConv = (Bool) ((keyID >= 26 && keyID <= 28) ||
                            (keyID >= 34 && keyID <= 37));
        doDoubleConv = (Bool) ((keyID >= 9 && keyID <= 11) ||
                               (keyID >= 16 && keyID <= 18) ||
                               (keyID >= 22 && keyID <= 25));

        if (doIntConv || doDoubleConv) {
            if (doIntConv) {
                infVal = (Bool) (Str_CompareI(value, (char *) "Inf") == 0);

                if (!infVal) {
                    inBufintRes = sw_strtoi(value, MyFileName, LogInfo);
                }
            } else {
                inBufdoubleRes = sw_strtod(value, MyFileName, LogInfo);
            }

            if (LogInfo->stopRun) {
                goto closeFile;
            }
        }

        switch (keyID) {
        case 0:
            SW_netCDFOut->title = Str_Dup(value, LogInfo);
            break;
        case 1:
            SW_netCDFOut->author = Str_Dup(value, LogInfo);
            break;
        case 2:
            SW_netCDFOut->institution = Str_Dup(value, LogInfo);
            break;
        case 3:
            SW_netCDFOut->comment = Str_Dup(value, LogInfo);
            break;
        case 4:
            if (strcmp(value, "geographic") == 0) {
                SW_netCDFOut->primary_crs_is_geographic = swTRUE;
            } else if (strcmp(value, "projected") == 0) {
                SW_netCDFOut->primary_crs_is_geographic = swFALSE;
            } else {
                LogError(
                    LogInfo,
                    LOGERROR,
                    "The read-in primary CRS "
                    "(%s) is not a valid one. Please choose between "
                    "geographic and projected.",
                    value
                );
                goto closeFile;
            }
            break;
        case 5:
            SW_netCDFOut->crs_geogsc.crs_name = Str_Dup(value, LogInfo);
            break;
        case 6:
            SW_netCDFOut->crs_geogsc.long_name = Str_Dup(value, LogInfo);
            break;
        case 7:
            SW_netCDFOut->crs_geogsc.grid_mapping_name =
                Str_Dup(value, LogInfo);
            break;
        case 8:
            SW_netCDFOut->crs_geogsc.crs_wkt = Str_Dup(value, LogInfo);
            break;
        case 9:
            SW_netCDFOut->crs_geogsc.longitude_of_prime_meridian =
                inBufdoubleRes;
            break;
        case 10:
            SW_netCDFOut->crs_geogsc.semi_major_axis = inBufdoubleRes;
            break;
        case 11:
            SW_netCDFOut->crs_geogsc.inverse_flattening = inBufdoubleRes;
            break;
        case 12:
            SW_netCDFOut->crs_projsc.crs_name = Str_Dup(value, LogInfo);
            break;
        case 13:
            SW_netCDFOut->crs_projsc.long_name = Str_Dup(value, LogInfo);
            break;
        case 14:
            SW_netCDFOut->crs_projsc.grid_mapping_name =
                Str_Dup(value, LogInfo);
            break;
        case 15:
            SW_netCDFOut->crs_projsc.crs_wkt = Str_Dup(value, LogInfo);
            break;
        case 16:
            SW_netCDFOut->crs_projsc.longitude_of_prime_meridian =
                inBufdoubleRes;
            break;
        case 17:
            SW_netCDFOut->crs_projsc.semi_major_axis = inBufdoubleRes;
            break;
        case 18:
            SW_netCDFOut->crs_projsc.inverse_flattening = inBufdoubleRes;
            break;
        case 19:
            SW_netCDFOut->crs_projsc.datum = Str_Dup(value, LogInfo);
            break;
        case 20:
            SW_netCDFOut->crs_projsc.units = Str_Dup(value, LogInfo);
            break;
        case 21:
            // Re-scan for 1 or 2 values of standard parallel(s)
            // the user may separate values by white-space, comma, etc.
            n = sscanf(
                inbuf,
                "%34s %19s%*[^-.0123456789]%19s",
                key,
                numOneStr,
                numTwoStr
            );

            if (n < 2) {
                LogError(
                    LogInfo,
                    LOGERROR,
                    "Not enough values to read in for the standard "
                    "parallel(s)."
                );
                goto closeFile;
            }

            num1 = sw_strtod(numOneStr, MyFileName, LogInfo);
            if (LogInfo->stopRun) {
                goto closeFile;
            }

            // The second standard parallel is optional
            num2 = NAN;
            if (n == 3) {
                num2 = sw_strtod(numTwoStr, MyFileName, LogInfo);
                if (LogInfo->stopRun) {
                    goto closeFile;
                }
            }

            SW_netCDFOut->crs_projsc.standard_parallel[0] = num1;
            SW_netCDFOut->crs_projsc.standard_parallel[1] = num2;
            break;
        case 22:
            SW_netCDFOut->crs_projsc.longitude_of_central_meridian =
                inBufdoubleRes;
            break;
        case 23:
            SW_netCDFOut->crs_projsc.latitude_of_projection_origin =
                inBufdoubleRes;
            break;
        case 24:
            SW_netCDFOut->crs_projsc.false_easting = inBufdoubleRes;
            break;
        case 25:
            SW_netCDFOut->crs_projsc.false_northing = inBufdoubleRes;
            break;
        case 26:
            if (!infVal) {
                SW_netCDFOut->strideOutYears = inBufintRes;

                if (SW_netCDFOut->strideOutYears <= 0) {
                    LogError(
                        LogInfo, LOGERROR, "The value for 'strideOutYears' <= 0"
                    );
                    goto closeFile;
                }
            } else {
                SW_netCDFOut->strideOutYears = -1;
            }
            break;
        case 27:
            SW_netCDFOut->baseCalendarYear = inBufintRes;
            break;
        case 28:
            SW_netCDFOut->deflateLevel = inBufintRes;
            break;
        case 29:
            SW_netCDFOut->geo_XAxisName = Str_Dup(value, LogInfo);
            break;
        case 30:
            SW_netCDFOut->geo_YAxisName = Str_Dup(value, LogInfo);
            break;
        case 31:
            SW_netCDFOut->proj_XAxisName = Str_Dup(value, LogInfo);
            break;
        case 32:
            SW_netCDFOut->proj_YAxisName = Str_Dup(value, LogInfo);
            break;
        case 33:
            SW_netCDFOut->siteName = Str_Dup(value, LogInfo);
            break;
        case 34:
            SW_netCDFOut->posTimeInBnds = inBufintRes;
            break;
        case 35:
            SW_netCDFOut->posVerticalInBnds = inBufintRes;
            break;
        case 36:
            SW_netCDFOut->trimOutToSimTime = (Bool) inBufintRes;
            break;
        case 37:
            SW_netCDFOut->enableExpSimTime = (Bool) inBufintRes;
            break;
        case KEY_NOT_FOUND:
        default:
            LogError(
                LogInfo,
                LOGWARN,
                "Ignoring unknown key in %s - %s",
                MyFileName,
                key
            );
            break;
        }

        if (LogInfo->stopRun) {
            goto closeFile;
        }
    }
    if (LogInfo->stopRun) {
        goto closeFile;
    }

    // Check if all required input was provided
    check_requiredKeys(
        hasKeys, requiredKeys, possibleKeys, NUM_ATT_IN_KEYS, LogInfo
    );
    if (LogInfo->stopRun) {
        goto closeFile;
    }

    // Check if all input required for a projected primary CRS was provided
    if (!SW_netCDFOut->primary_crs_is_geographic) {
        for (n = 0; n < numProjKeys; n++) {
            keyID = requiredProjKeys[n];
            if (!hasKeys[keyID]) {
                LogError(
                    LogInfo,
                    LOGERROR,
                    "Required input key '%s' not found in %s "
                    "(primary CRS is 'projected').",
                    possibleKeys[keyID],
                    MyFileName
                );
                goto closeFile;
            }
        }

        // CF requires standard parallel(s) for the following projections
        if (isnan(SW_netCDFOut->crs_projsc.standard_parallel[0]) &&
            (strcmp(
                 SW_netCDFOut->crs_projsc.grid_mapping_name,
                 "albers_conical_equal_area"
             ) == 0 ||
             strcmp(
                 SW_netCDFOut->crs_projsc.grid_mapping_name,
                 "lambert_conformal_conic"
             ) == 0)) {
            LogError(
                LogInfo,
                LOGERROR,
                "Required input key 'proj_standard_parallel' not found in %s "
                "(grid mapping is '%s').",
                MyFileName,
                SW_netCDFOut->crs_projsc.grid_mapping_name
            );
            goto closeFile;
        }
    }

    if ((TimeInt) SW_netCDFOut->baseCalendarYear > startYr) {
        LogError(
            LogInfo,
            LOGERROR,
            "Option 'baseCalendarYear' cannot be greater than start year."
        );
        goto closeFile;
    }

    if (SW_netCDFOut->posTimeInBnds != COORDS_AT_LEFTBOUND &&
        SW_netCDFOut->posTimeInBnds != COORDS_AT_MIDPOINT &&
        SW_netCDFOut->posTimeInBnds != COORDS_AT_RIGHTBOUND) {
        LogError(
            LogInfo,
            LOGERROR,
            "Option 'posTimeInBnds' must select a position at "
            "the start (-1), midpoint (0), or end (1) of time cells "
            "but the value is %d.",
            SW_netCDFOut->posTimeInBnds
        );
        goto closeFile;
    }

    if (SW_netCDFOut->posVerticalInBnds != COORDS_AT_LEFTBOUND &&
        SW_netCDFOut->posVerticalInBnds != COORDS_AT_MIDPOINT &&
        SW_netCDFOut->posVerticalInBnds != COORDS_AT_RIGHTBOUND) {
        LogError(
            LogInfo,
            LOGERROR,
            "Option 'posVerticalInBnds' must select a position at "
            "the top (-1), midpoint (0), or bottom (1) of soil layer cells "
            "but the value is %d.",
            SW_netCDFOut->posVerticalInBnds
        );
        goto closeFile;
    }


    SW_netCDFOut->coordinate_system =
        (SW_netCDFOut->primary_crs_is_geographic) ?
            Str_Dup(SW_netCDFOut->crs_geogsc.long_name, LogInfo) :
            Str_Dup(SW_netCDFOut->crs_projsc.long_name, LogInfo);

    if (SW_netCDFOut->enableExpSimTime && SW_netCDFOut->trimOutToSimTime) {
        LogError(
            LogInfo,
            LOGERROR,
            "Cannot trim output simulation files and expand "
            "simulation time simultaneously."
        );
    }

closeFile: { CloseFile(&f, LogInfo); }
}

/**
@brief Calculate
    1) Total number of characters in dynamically allocated arrays
       found within SW_PATH_OUTPUTS
    2) Total size of each enabled output variable for a single site
    3) Total size of SW_NETCDF_OUT

@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
    temporal/spatial information for a set of simulation runs

@return Estimated required memory for output information that's
netCDF-related
*/
size_t SW_NCOUT_calc_output_sizes(SW_DOMAIN *SW_Domain) {
    SW_OUT_DOM *OutDom = &SW_Domain->OutDom;
    SW_OUT_RUN *OutRun = &SW_Domain->SW_ConstInfo.OutRun;
    SW_PATH_OUTPUTS *SW_PathOutputs = &SW_Domain->SW_ConstInfo.SW_PathOutputs;

    const IntU numOutFiles = SW_PathOutputs->numOutFiles;
    const size_t nSites = SW_Domain->nSitesInSubDom;
    const char *outPrefix = SW_Domain->SW_PathInputs.outputPrefix;
    const size_t maxOutBufferLen = 10;

    int outKey;
    int outVar;
    size_t largestPOUT = 0;
    OutPeriod outPd;

    size_t totSize = 0;

    // Note: colnames_OUT within SW_OUT_DOM is not allocated in SWNETCDF
    // mode

    ForEachOutKey(outKey) {
        // reqOutputVars
        totSize +=
            (OutDom->nvar_OUT[outKey] *
             sizeof(SW_Domain->OutDom.netCDFOutput.reqOutputVars[outKey]));

        if (!OutDom->use[outKey]) {
            continue;
        }

        ForEachOutPeriod(outPd) {
            if (!OutDom->netCDFOutput.outPdHasActVar[outKey][outPd]) {
                continue;
            }

            // Estimate the output string lengths
            totSize +=
                (sizeof(char) * (strlen(key2str[outKey]) + 1) * numOutFiles);
            totSize += (sizeof(char) * (strlen(outPrefix) + 1) * numOutFiles);
            totSize += (sizeof(char) * maxOutBufferLen * numOutFiles);
            totSize += (sizeof(char) * (strlen(pd2longstr[outPd]) + 1));

            // Total memory for each output variable
            totSize +=
                (sizeof(double) * ((OutRun->nP_OUT[outKey][outPd] + 1) * nSites)
                );
            largestPOUT = (OutRun->nP_OUT[outKey][outPd] > largestPOUT) ?
                              OutRun->nP_OUT[outKey][outPd] :
                              largestPOUT;

            // Number of output file IDs in output key/pd
            totSize += (sizeof(int) * numOutFiles);
        }

        for (outVar = 0; outVar < OutDom->nvar_OUT[outKey]; outVar++) {
            if (OutDom->netCDFOutput.reqOutputVars[outKey][outVar]) {
                // Include add_offset and scale_factor sizes
                totSize += (sizeof(double) * 2);
            }
        }

        // Number of variables within output key
        totSize += (sizeof(int) * OutDom->nvar_OUT[outKey]);
    }

    // Number of output file sizes
    totSize += (sizeof(size_t) * OutDom->used_OUTNPERIODS * numOutFiles);

    // Size of each temporary packed output value arrays
    totSize += (sizeof(short) * largestPOUT);
    totSize += (sizeof(int) * largestPOUT);

    return totSize;
}
