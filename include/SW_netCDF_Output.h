#ifndef SWNETCDF_OUT_H
#define SWNETCDF_OUT_H

#include "include/generic.h"        // for Bool, IntUS
#include "include/SW_datastructs.h" // for SW_DOMAIN, SW_NETCDF_OUT, S...
#include "include/SW_Defines.h"     // for OutPeriod, SW_OUTNPERIODS, SW_OUTN...
#include <stdio.h>                  // for size_t

#ifdef __cplusplus
extern "C" {
#endif

/* =================================================== */
/*                  Local Definitions                  */
/* --------------------------------------------------- */

/** Maximum number of attributes an output variable may have */
#define MAX_NATTS 7

/** Number of columns within the output variable netCDF of interest */
#define NUM_OUTPUT_INFO 9

extern const unsigned int outTimes[SW_OUTNPERIODS];

/* =================================================== */
/*             Global Function Declarations            */
/* --------------------------------------------------- */

void SW_NCOUT_handle_packed_arrs(
    Bool allocate,
    SW_OUT_DOM *OutDom,
    size_t nP_OUT[][SW_OUTNPERIODS],
    short **tempShortVals,
    int **tempIntVals,
    LOG_INFO *LogInfo
);

TimeInt SW_NCOUT_calc_weeks(TimeInt rangeStart, TimeInt rangeEnd);

void SW_NCOUT_check_chunks(
    const char *fileName,
    const size_t fileChunks[],
    const size_t runSizes[],
    Bool checkSpace,
    Bool report,
    Bool *timeMismatch,
    Bool *spaceMismatch,
    LOG_INFO *LogInfo
);

void SW_NCOUT_set_block_size(
    SW_NETCDF_OUT *netCDFOutput,
    int key,
    OutPeriod pd,
    size_t nrow_OUT,
    unsigned int numFiles,
    const size_t timeSizes[],
    const size_t timeChunks[]
);

void SW_NCOUT_init_write_positions(SW_DOMAIN *SW_Domain);

void SW_NCOUT_calc_numTimeDays(
    size_t timeSize,
    OutPeriod pd,
    TimeInt startYr,
    int posTimeInBnds,
    Bool calcDaysBeforeSim,
    double *bndsVals,
    double *dimVarVals,
    double *startTime
);

double SW_NCOUT_calc_file_startTime(
    OutPeriod pd, TimeInt baseCalendarYear, TimeInt rangeStart
);

unsigned int SW_NCOUT_calc_timeSize(
    SW_DOMAIN *SW_Domain,
    unsigned int rangeStart,
    unsigned int rangeEnd,
    unsigned int baseTime,
    Bool trimTime,
    OutPeriod pd,
    TimeInt numDaysInMonth[],
    TimeInt cumDaysInMonth[]
);

void SW_NCOUT_reset_failed_sites(
    SW_DOMAIN *SW_Domain, size_t siteIndex, double *p_OUT[][SW_OUTNPERIODS]
);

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
);

void SW_NCOUT_read_out_vars(
    SW_OUT_DOM *OutDom,
    char *txtInFiles[],
    SW_VEGESTAB_INFO_INPUTS *parmsIn,
    LOG_INFO *LogInfo
);

void SW_NCOUT_alloc_files(
    char ***ncOutFiles, unsigned int numFiles, LOG_INFO *LogInfo
);

void SW_NCOUT_alloc_varids(int ***ncVarIDs, IntUS numVars, LOG_INFO *LogInfo);

void SW_NCOUT_alloc_timeSizes(
    unsigned int numFiles, size_t **timeSizes, LOG_INFO *LogInfo
);

void SW_NCOUT_alloc_outfile_ids(
    unsigned int numFiles, int **fileIDs, LOG_INFO *LogInfo
);

void SW_NCOUT_init_ptrs(SW_NETCDF_OUT *SW_netCDFOut);

void SW_NCOUT_alloc_output_var_info(SW_OUT_DOM *OutDom, LOG_INFO *LogInfo);

void SW_NCOUT_alloc_outputkey_var_info(
    SW_OUT_DOM *OutDom, int key, LOG_INFO *LogInfo
);

void SW_NCOUT_dealloc_outputkey_var_info(SW_OUT_DOM *OutDom, IntUS k);

void SW_NCOUT_close_out_files(int openOutFileIDs[][SW_OUTNPERIODS]);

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
);

void SW_NCOUT_create_units_converters(SW_OUT_DOM *OutDom, LOG_INFO *LogInfo);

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
);

void SW_NCOUT_deconstruct(SW_NETCDF_OUT *SW_netCDFOut);

void SW_NCOUT_deepCopy(
    SW_NETCDF_OUT *source_output, SW_NETCDF_OUT *dest_output, LOG_INFO *LogInfo
);

void SW_NCOUT_read_atts(
    TimeInt startYr,
    SW_NETCDF_OUT *SW_netCDFOut,
    SW_PATH_INPUTS *SW_PathInputs,
    LOG_INFO *LogInfo
);

size_t SW_NCOUT_calc_output_sizes(SW_DOMAIN *SW_Domain);

#ifdef __cplusplus
}
#endif

#endif // SWNETCDF_OUT_H
