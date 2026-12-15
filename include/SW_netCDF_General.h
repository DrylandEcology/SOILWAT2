#ifndef SWNETCDF_GEN_H
#define SWNETCDF_GEN_H

#include "include/generic.h"        // for Bool, IntUS
#include "include/SW_datastructs.h" // for SW_DOMAIN, SW_NETCDF_OUT, S...
#include "include/SW_Defines.h"     // for OutPeriod, SW_OUTNPERIODS, SW_OUTN...
#include <netcdf.h>                 // for nc_type
#include <stdio.h>                  // for size_t

#if defined(SWMPI)
#include <mpi.h> // for MPI_Comm
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* =================================================== */
/*                  Local Definitions                  */
/* --------------------------------------------------- */

// Enumerations for netCDF domain, progress status and progress day
// file respectively
typedef enum { vNCdom, vNCprogStatus, vNCNumDomFiles } ncDomFile;

#define MAX_NUM_DIMS 5

/** Number of possible keys within `attributes_nc.in` */
#define NUM_ATT_IN_KEYS 38

#define MAX_ATTVAL_SIZE 256

/* Memory uncertainty fractions */
#define OUT_MEM_DIV (double) 10

/* Maximum output variable chunk size (MB) */
#define MAX_CHUNK_MEM 16

/** Suffix of the temporary file that holds a netCDF file while it is
    created or rewritten (see `SW_NC_tmp_name()`) */
#define SW_NC_TMP_SUFFIX ".tmp"

/* When calling `SW_NC_get_values()` do don't convert to double */
#define SW_NC_CONV_TO_DOUBLE swTRUE
#define SW_NC_NO_CONV_TO_DOUBLE swFALSE

/**
@brief Fill value of packed output variables of type short

The fill value is the minimum of the type, i.e., -2^(16 - 1), which is
thus reserved and excluded from the range of valid packed values
(see NetCDF Users Guide, Best Practices, "Packed Data Values").
It is used for the attribute `"_FillValue"` and for the packed values
of missing output.

Note: this differs from netCDF's default fill value `NC_FILL_SHORT`
(= `NC_MIN_SHORT + 1`).
*/
#define SW_NC_PACKED_FILL_SHORT ((short) NC_MIN_SHORT)

/**
@brief Fill value of packed output variables of type integer

The fill value is the minimum of the type, i.e., -2^(32 - 1).

Note: this differs from netCDF's default fill value `NC_FILL_INT`
(= `NC_MIN_INT + 1`).

@sa #SW_NC_PACKED_FILL_SHORT
*/
#define SW_NC_PACKED_FILL_INT ((int) NC_MIN_INT)

/* =================================================== */
/*             Global Function Declarations            */
/* --------------------------------------------------- */

void SW_NC_get_nc_filename_for_msg(
    int ncFileID, char **fileName, char filePath[], LOG_INFO *LogInfo
);
void SW_NC_get_nc_varname_for_msg(
    int ncFileID, int varID, char *varName, LOG_INFO *LogInfo
);

#if defined(SWMPI)
void SW_NC_toggle_par_access(
    int ncFileID, int ncVarID, int newAccess, LOG_INFO *LogInfo
);
#endif

void SW_NC_get_att_type(
    int ncFileID,
    int varID,
    const char *attName,
    nc_type *attType,
    LOG_INFO *LogInfo
);

void SW_NC_get_dimlen_from_dimid(
    int ncFileID, int dimID, size_t *dimVal, LOG_INFO *LogInfo
);

void SW_NC_get_index_vals(
    int fileID,
    const char *varName,
    const size_t start[],
    const size_t count[],
    size_t nVals,
    unsigned int *values,
    LOG_INFO *LogInfo
);

void SW_NC_get_vardimids(
    int ncFileID,
    int varID,
    char *varName,
    int dimIDs[],
    int *nDims,
    LOG_INFO *LogInfo
);

void SW_NC_get_dim_identifier(
    int ncFileID, const char *dimName, int *dimID, LOG_INFO *LogInfo
);

void SW_NC_check(
    SW_DOMAIN *SW_Domain,
    int *ncFileID,
    const char *fileName,
    Bool openInPar,
    int openMode,
    LOG_INFO *LogInfo
);

void SW_NC_get_single_val(
    int ncFileID,
    int *varID,
    const char *varName,
    const size_t index[],
    void *value,
    LOG_INFO *LogInfo
);

void SW_NC_write_att(
    const char *attName,
    void *attVal,
    int varID,
    int ncFileID,
    size_t numVals,
    int ncType,
    LOG_INFO *LogInfo
);

const char *SW_NC_time_coverage_resolution(const char *freqAtt);

void SW_NC_write_string_att(
    const char *attName,
    const char *attStr,
    int varID,
    int ncFileID,
    LOG_INFO *LogInfo
);

Bool SW_NC_dimExists(const char *targetDim, int ncFileID);

Bool SW_NC_varExists(int ncFileID, const char *varName);

void SW_NC_write_vals(
    int *varID,
    int ncFileID,
    const char *varName,
    void *values,
    size_t start[],
    size_t count[],
    LOG_INFO *LogInfo
);

void SW_NC_get_str_att_val(
    int ncFileID,
    const char *varName,
    const char *attName,
    char **strVal,
    LOG_INFO *LogInfo
);

void SW_NC_create_netCDF_dim(
    const char *dimName,
    size_t size,
    const int *ncFileID,
    int *dimID,
    LOG_INFO *LogInfo
);

void SW_NC_get_var_identifier(
    int ncFileID, const char *varName, int *varID, LOG_INFO *LogInfo
);

void SW_NC_get_dimlen_from_dimname(
    int ncFileID, const char *dimName, size_t *dimVal, LOG_INFO *LogInfo
);

void SW_NC_create_full_var(
    int *ncFileID,
    Bool isSimDomDiscrete,
    Bool uTimeDim,
    int newVarType,
    size_t timeSize,
    size_t vertSize,
    size_t pftSize,
    size_t latSChunkSize,
    size_t lonChunkSize,
    size_t timeChunkSize,
    const char *varName,
    const char *attNames[],
    const char *attVals[],
    unsigned int numAtts,
    Bool hasConsistentSoilLayerDepths,
    int posVerticalInBnds,
    double lyrDepths[],
    int posTimeInBnds,
    double *startTime,
    double scaleFactor,
    double addOffset,
    unsigned int baseCalendarYear,
    unsigned int startYr,
    OutPeriod pd,
    int deflateLevel,
    const char *yName,
    const char *xName,
    const char *siteName,
    const int coordAttIndex,
    Bool useDefaultChunking,
    Bool addFillValueAttribute,
    LOG_INFO *LogInfo
);

void SW_NC_dealloc_outputkey_var_info(SW_OUT_DOM *OutDom, IntUS k);

void SW_NC_create_netCDF_var(
    int *varID,
    const char *varName,
    int *dimIDs,
    const int *ncFileID,
    int varType,
    int numDims,
    size_t chunkSizes[],
    int deflateLevel,
    LOG_INFO *LogInfo
);

void SW_NC_create_template(
    Bool isSimDomDiscrete,
    const char *domFile,
    const char *fileName,
    int *newFileID,
    Bool isInput,
    const char *freq,
    Bool parOpen,
    LOG_INFO *LogInfo
);

char *SW_NC_tmp_name(const char *fileName, LOG_INFO *LogInfo);

void SW_NC_close_new_file(int *fileID, const char *fileName, LOG_INFO *LogInfo);

void SW_NC_commit_tmp(
    const char *tmpName, const char *fileName, LOG_INFO *LogInfo
);

void SW_NC_deconstruct(SW_NETCDF_OUT *SW_netCDFOut);

void SW_NC_deepCopy(
    size_t nSites,
    SW_NETCDF_OUT *source_output,
    SW_NETCDF_IN *source_input,
    SW_NETCDF_OUT *dest_output,
    SW_NETCDF_IN *dest_input,
    LOG_INFO *LogInfo
);

void SW_NC_read(SW_DOMAIN *SW_Domain, LOG_INFO *LogInfo);

void SW_NC_alloc_unitssw(char ***units_sw, int nVar, LOG_INFO *LogInfo);

void SW_NC_alloc_uconv(sw_converter_t ***uconv, int nVar, LOG_INFO *LogInfo);

void SW_NC_alloc_req(Bool **reqOutVar, int nVar, LOG_INFO *LogInfo);

void SW_NC_alloc_vars(
    char ****keyVars, int nVar, int numAtts, LOG_INFO *LogInfo
);

void SW_NC_create_units_converters(
    sw_converter_t **uconv[],
    char **units_sw[],
    Bool *reqVars[],
    char ***varInfo[],
    Bool out_use[],
    unsigned int numVars[],
    int varNameInd,
    int varUnitsInd,
    LOG_INFO *LogInfo
);

void SW_NC_get_vals(
    int ncFileID,
    int *varID,
    const char *varName,
    const size_t *start,
    const size_t *count,
    Bool destConvToDouble,
    void *values,
    LOG_INFO *LogInfo
);

void SW_NC_open(
    const char *ncFileName, int openMode, int *fileID, LOG_INFO *LogInfo
);

#if defined(SWMPI)
void SW_NC_open_par(const char *fileName, int mode, int *id, LOG_INFO *LogInfo);
#endif

void SW_NC_open_mode(
    const char *fileName, int mode, int *id, LOG_INFO *LogInfo
);

void SW_NC_proc_sites(SW_DOMAIN *SW_Domain, LOG_INFO *LogInfo);

void SW_NC_calc_read_write_sizes(
    int worldSize, SW_DOMAIN *SW_Domain, LOG_INFO *LogInfo
);

#ifdef __cplusplus
}
#endif

#endif // SWNETCDF_GEN_H
