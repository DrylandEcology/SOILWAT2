/********************************************************/
/********************************************************/
/*  Source file: Control.c
 *  Type: module
 *  Application: SOILWAT - soilwater dynamics simulator
 *  Purpose: This module controls the flow of the model.
 *           Previously this was done in main() but to
 *           combine the model with other code (eg STEPPE)
 *           there needs to be separate callable routines
 *           for initializing, model flow, and output.
 *
 *  History:
 *     (10-May-02) -- INITIAL CODING - cwb
 *
 * 02/04/2012	(drs)	in function '_read_inputs()' moved order of
 * 'SW_VPD_read' from after 'SW_VES_read' to before 'SW_SIT_read': SWPcrit is
 * read in in 'SW_VPD_read' and then calculated SWC_atSWPcrit is assigned to
 * each layer in 'SW_SIT_read'
 *
 * 06/24/2013	(rjm)	added call to SW_FLW_construct() in function
 * SW_CTL_init_model()
 */
/********************************************************/
/********************************************************/

/* =================================================== */
/*                INCLUDES / DEFINES                   */
/* --------------------------------------------------- */

#include "include/SW_Control.h"      // for SW_RUN_deepCopy, SW_CTL_RunSimSet
#include "include/filefuncs.h"       // for LogError, sw_message via SW_MSG_ROOT
#include "include/generic.h"         // for swTRUE, Bool, swFALSE, GT, IntU
#include "include/myMemory.h"        // for Mem_Malloc
#include "include/rands.h"           // for RandUniIntRange
#include "include/SW_Carbon.h"       // for SW_CBN_construct, SW_CBN_decons...
#include "include/SW_datastructs.h"  // for SW_RUN, LOG_INFO, SW_OUTPUT_POI...
#include "include/SW_Defines.h"      // for TimeInt, WallTimeSpec, SW_WRAPU...
#include "include/SW_Domain.h"       // for SW_DOM_CheckProgress, SW_DOM_Cr...
#include "include/SW_Files.h"        // for SW_F_construct, SW_F_read, eFirst
#include "include/SW_Flow.h"         // for SW_FLW_init_run
#include "include/SW_Flow_lib.h"     // for SW_ST_init_run
#include "include/SW_Flow_lib_PET.h" // for SW_PET_init_run
#include "include/SW_Main_lib.h"     // for sw_init_logs, sw_write_warnings
#include "include/SW_Markov.h"       // for SW_MKV_init_ptrs, SW_MKV_decons...
#include "include/SW_Model.h"        // for SW_MDL_construct, SW_MDL_decons...
#include "include/SW_Output.h"       // for SW_GENOUT_deepCopy, SW_GENOUT_i...
#include "include/SW_Site.h"         // for SW_LYR_read, SW_SIT_construct
#include "include/SW_Sky.h"          // for SW_SKY_new_year, SW_SKY_read
#include "include/SW_SoilWater.h"    // for SW_SWC_co...
#include "include/SW_VegEstab.h"     // for SW_VES_init_ptrs, SW_VES_alloc_...
#include "include/SW_VegProd.h"      // for SW_VPD_co...
#include "include/SW_Weather.h"      // for SW_WTH_co...
#include "include/Times.h"           // for Time_get_sim_doys, diff_wallt...
#include <signal.h>                  // for sig_atomic_t
#include <stdio.h>                   // for NULL, snprintf
#include <stdlib.h>                  // for free
#include <string.h>                  // for memcpy, NULL


#if defined(SWNETCDF)
#include "include/SW_netCDF_General.h"
#include "include/SW_netCDF_Input.h"
#include "include/SW_netCDF_Output.h"
#include "include/SW_Output_outarray.h"
#include <netcdf.h> // for NC_NOWRITE, nc_close

#if defined(SWMPI)
#include "include/SW_MPI.h" // for SW_MPI_Allreduce, SW_MPI_setup_fail, ...
#endif
#endif

// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
volatile sig_atomic_t runSims = 1;

/* =================================================== */
/*             Local Function Definitions              */
/* --------------------------------------------------- */

/**
@brief Initialize all simulation run log (LOG_INFO) instances

@param[in] nActiveSites Number of active sites to initialize log
information for
@param[in] globDomSuids A list of size nsites by NC_DIMS to
    hold precalculated global domain suids based on the assigned
    subdomain
@param[in] logfp The log file pointer used by the programs main instance
of LOG_INFO
@param[out] siteLogs A list of LOG_INFO instances of size "nActiveSites" that
will be returned with all instances initialized
*/
static void init_all_logs(
    size_t nActiveSites, size_t **globDomSuids, FILE *logfp, LOG_INFO *siteLogs
) {
    size_t site;

#if defined(SWNETCDF)
    size_t *suid;
#else
    size_t baseSuid[] = {0, 0}; // Zeroes for y/s and x dimensions
    size_t *suid = baseSuid;

    (void) globDomSuids;
#endif

    for (site = 0; site < nActiveSites; site++) {
#if defined(SWNETCDF)
        suid = globDomSuids[site];
#endif

        sw_init_logs(logfp, &siteLogs[site]);
        formatLogStage(
            siteLogs[site].logStage, sizeof siteLogs[site].logStage, "setup"
        );

        updateLogSUID(&siteLogs[site], suid);
    }
}

/**
@brief Set pointers within SW_RUN (that will be set to ones in SW_DOMAIN)
to NULL in case of an early exit before initialzing everything

@param[in] nActiveSites Number of active sites to initialize pointers for
@param[out] SW_Runs A list of SW_RUN instances of size "nActiveSites" that
will be returned with NULL-ed pointers
*/
static void null_run_ptrs(size_t nActiveSites, SW_RUN *SW_Runs) {
    for (size_t site = 0; site < nActiveSites; site++) {
        SW_Runs[site].WeatherIn = NULL;
        SW_Runs[site].CarbonIn = NULL;
        SW_Runs[site].VegProdIn = NULL;
        SW_Runs[site].ModelIn = NULL;
        SW_Runs[site].SoilWatIn = NULL;
        SW_Runs[site].SiteIn = NULL;
        SW_Runs[site].ModelSim = NULL;
        SW_Runs[site].OutRun = NULL;
        SW_Runs[site].SW_PathOutputs = NULL;

        SW_WTH_init_ptrs(&SW_Runs[site].RunIn.weathRunAllHist);
        SW_MKV_init_ptrs(&SW_Runs[site].MarkovIn);
        SW_VPD_init_ptrs(&SW_Runs[site].VegProdSim);
        SW_VES_init_ptrs(
            &SW_Runs[site].VegEstabIn,
            SW_Runs[site].ves_p_accu,
            SW_Runs[site].ves_p_oagg
        );
        SW_OUT_init_ptrs(SW_Runs[site].OutRun, SW_Runs[site].SW_PathOutputs);
        SW_SWC_init_ptrs(SW_Runs[site].SoilWatIn, &SW_Runs[site].SoilWatSim);
        SW_CBN_init_ptrs(SW_Runs[site].CarbonIn);
    }
}

/**
@brief Initialize all site simulation information

@param[in] copyWeatherHist Specifies if the weather data should be copied;
this only has the chance to be false when the program is dealing with
nc inputs
@param[in] EchoInits Report inputs/initial values to the user (swTRUE); will
    only report the first site within rank 0
@param[in] nActiveSites Number of active sites to initialize log
information for
@param[in] tempVals An allocated space to store temporary input values
for converting and setting into proper location
@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
temporal/spatial information for a set of simulation runs
@param[in] sw_template Template SW_RUN for the function to use as a
reference for local versions of SW_RUN
@param[out] SW_Runs A list of SW_RUN instances of size "nActiveSites" that
will be returned with deep copied information from the main SW_RUN
and initialized runs
@param[out] newSoils A single (no SWMPI) or a list (SWMPI) of instances of
    SW_SOIL_RUN_INPUTS used as temporary storage when reading inputs
@param[out] siteLogs A list of LOG_INFO of size [n active sites] that will
be returned with any site-specific errors/warnings
@param[out] main_LogInfo The main LOG_INFO instance for the program
*/
static void init_all_runs(
    Bool copyWeatherHist,
    Bool EchoInits,
    size_t nActiveSites,
    double *tempVals,
    SW_DOMAIN *SW_Domain,
    SW_RUN *sw_template,
    SW_RUN *SW_Runs,
    SW_SOIL_RUN_INPUTS *newSoils,
    LOG_INFO *siteLogs,
    LOG_INFO *main_LogInfo
) {
    const Bool propMissing = swFALSE;
    const IntU imputeSpan = 5;
    char *typeCFTemp = (char *) "all";

    size_t site;
    Bool fatalError = swTRUE;

#if defined(SWNETCDF)
    const Bool callForEstWeathCoeff = swFALSE;
    const Bool readConstInfo = swTRUE;
    const Bool readTempPPTOnly = swFALSE;
    const TimeInt copy_nWeathYears = 1;

    SW_OUT_construct_outarray(
        &SW_Domain->OutDom,
        SW_Domain->nActiveSuidsProc,
        sw_template->OutRun,
        main_LogInfo
    );
#else
    const TimeInt copy_nWeathYears = SW_Domain->endyr - SW_Domain->startyr + 1;

    (void) SW_Domain;
#endif

    /*
        Consideration for future development: Modify the program so that
        one allocation call is necessary for all site information, so we
        don't do many smaller allocations
    */
    for (site = 0; site < nActiveSites && !main_LogInfo->stopRun; site++) {
        SW_RUN_deepCopy(
            sw_template,
            &SW_Runs[site],
            copyWeatherHist,
            copy_nWeathYears,
            main_LogInfo
        );

#if defined(SWNETCDF)
        SW_Runs[site].RunInfo.siteIndex =
            SW_Domain->actSiteIdx[eSW_InDomain][site];
#endif

        SW_Runs[site].RunInfo.nSites = SW_Domain->nSitesInSubDom;
    }
    checkJumpToLabel(main_LogInfo->stopRun, checkLogs);

#if defined(SWNETCDF)
    SW_NCIN_read_inputs(
        SW_Runs,
        SW_Domain,
        readConstInfo,
        callForEstWeathCoeff,
        SW_Domain->SW_ConstInfo.ModelSim.year,
        SW_Domain->SW_ConstInfo.ModelSim.yearIdx,
        tempVals,
        readTempPPTOnly,
        nActiveSites,
        newSoils,
        siteLogs,
        main_LogInfo
    );
    checkJumpToLabel(main_LogInfo->stopRun, checkLogs);
#else
    (void) newSoils;
#endif

    for (site = 0; site < nActiveSites && !main_LogInfo->stopRun; site++) {
#if defined(SWNETCDF)
        SW_Runs[site].SiteSim.site_has_swrcpMineralSoil =
            sw_template->SiteIn->inputsProvideSWRCp;
#endif

        SW_CTL_init_run(&SW_Runs[site], &siteLogs[site], main_LogInfo);
    }
    checkJumpToLabel(main_LogInfo->stopRun, checkLogs);

    if (SW_Domain->SW_ConstInfo.WeatherIn.estWeathGenCoeff) {
        SW_MKV_handle_wgen_coeffs(
            SW_Domain,
            sw_template,
            SW_Runs,
            tempVals,
            nActiveSites,
            SW2_WET_LIMIT_CM,
            typeCFTemp,
            SW_Domain->SW_ConstInfo.WeatherIn.imputeType,
            imputeSpan,
            propMissing,
            siteLogs,
            main_LogInfo
        );

        checkJumpToLabel(main_LogInfo->stopRun, checkLogs);
    }

    SW_CTL_prepare_simulation(
        SW_Domain, tempVals, sw_template, SW_Runs, siteLogs, main_LogInfo
    );
    checkJumpToLabel(main_LogInfo->stopRun, checkLogs);

    if (SW_Domain->SW_SpinUp.spinup) {
        for (site = 0; site < nActiveSites; site++) {
            formatLogStage(
                siteLogs[site].logStage,
                sizeof siteLogs[site].logStage,
                "spinup"
            );
        }
    }

    if (SW_Domain->rank == ROOT_PROC && EchoInits) {
        // NOLINTNEXTLINE(clang-analyzer-core.NullDereference)
        if (siteLogs[0].stopRun) {
            LogError(
                main_LogInfo,
                LOGWARN,
                "Cannot echo site inputs/initial values due to failing during "
                "first site setup."
            );
        } else {
            echo_all_inputs(&SW_Runs[0], &SW_Domain->OutDom, main_LogInfo);
        }
    }

    if (SW_Domain->SW_SpinUp.spinup &&
        !SW_Domain->SW_ConstInfo.ModelSim.progRestarted) {

        SW_CTL_run_spinup(
            SW_Domain, tempVals, sw_template, SW_Runs, siteLogs, main_LogInfo
        );
    }

    fatalError = swFALSE;

checkLogs:
    SW_F_check_site_logs(fatalError, SW_Domain, siteLogs, main_LogInfo);
}

/**
@brief Allocate/deallocate information necessary for running simulations, i.e.,
SW_RUN, SW_RUN_INPUTS, LOG_INFO for each active site

@param[in] allocate A flag specifying if the structs should be allocated
(swTRUE) or deallocated (swFALSE)
@param[in] nActiveSites Number of active sites to allocate for
@param[in] nOutVars Array holding the number of output variables we write
out for each output key
@param[out] SW_Runs A list of SW_RUN instances of size "nActiveSites"
@param[out] siteLogs A list of LOG_INFO instances of size "nActiveSites"
@param[out] validAllocation Flag specifying if all allocation went well
@param[out] mainLogInfo The main LOG_INFO instance for the program
*/
static void handle_sim_structs_mem(
    Bool allocate,
    size_t nActiveSites,
    IntUS nOutVars[],
    SW_RUN **SW_Runs,
    LOG_INFO **siteLogs,
    Bool *validAllocation,
    LOG_INFO *main_LogInfo
) {
    const Bool fullReset = swFALSE;
    const int runIndex = 0;
    const int numDeallocArrays = 2;
    void **deallocArrays[] = {(void **) SW_Runs, (void **) siteLogs};

#if defined(SWNETCDF)
    size_t n_years = 1;
#endif

    int arr;
    size_t site;

    if (allocate) {
        *SW_Runs = (SW_RUN *) Mem_Calloc(
            nActiveSites, sizeof(SW_RUN), "alloc_sim_structs", main_LogInfo
        );
        checkReturn(main_LogInfo->stopRun);

        null_run_ptrs(nActiveSites, *SW_Runs);

#if defined(SWNETCDF)
        for (site = 0; site < nActiveSites && !main_LogInfo->stopRun; site++) {
            SW_WTH_allocateAllWeather(
                &(*SW_Runs)[site].RunIn.weathRunAllHist, n_years, main_LogInfo
            );
        }
        checkReturn(main_LogInfo->stopRun);
#endif

        *siteLogs = (LOG_INFO *) Mem_Calloc(
            nActiveSites, sizeof(LOG_INFO), "alloc_sim_structs", main_LogInfo
        );

        for (site = 0; site < nActiveSites && !main_LogInfo->stopRun; site++) {
            (*siteLogs)[site].logfp = NULL;
        }

        *validAllocation = (Bool) !main_LogInfo->stopRun;
    } else {
        for (arr = 0; arr < numDeallocArrays; arr++) {
            if (!isnull(*(deallocArrays[arr]))) {
                if (arr == runIndex) {
                    for (site = 0; site < nActiveSites; site++) {
                        SW_CTL_clear_model(
                            fullReset, nOutVars, &(*SW_Runs)[site]
                        );
                    }
                }

                free(*(deallocArrays[arr]));
                *(deallocArrays[arr]) = NULL;
            }
        }
    }
}

/**
@brief Wrapper function to report that the program is running simulations
across the domain; this is handled differently when SWMPI is enabled

@note The message reported with SWMPI enabled resembles the format:
    "is running simulations across the domain (<n active sites> active sites)
    with <n spawned processes> process(es)..."

@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
    temporal/spatial information for a set of simulation runs
@param[in] worldSize Total number of processes that the MPI run has created
*/
static void report_sim_start(SW_DOMAIN *SW_Domain, int worldSize) {
#if !defined(SWMPI)
    SW_MSG_ROOT(
        "is running simulations across the domain ...", SW_Domain->rank
    );

    (void) SW_Domain;
    (void) worldSize;
#else
    char reportStr[MAX_FILENAMESIZE] = "\0";

    if (SW_Domain->rank == ROOT_PROC) {
        (void) snprintf(
            reportStr,
            MAX_FILENAMESIZE,
            "is running simulations across the domain (%zu active sites) with "
            "%d %s ...",
            SW_Domain->nActiveSuidsTot,
            worldSize,
            (worldSize > 1) ? "processes" : "process"
        );

        SW_MSG_ROOT(reportStr, SW_Domain->rank);
    }
#endif
}

#if defined(SOILWAT) && defined(SWNETCDF)
/**
@brief Report that this program run continues from a cache file

@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
    temporal/spatial information for a set of simulation runs
@param[in] cacheFileName Name of the program's generated cache file
@param[in] year Calendar year of the first day to be simulated
@param[in] doy Day of year [1-366] of the first day to be simulated
*/
static void report_cache_restart(
    const SW_DOMAIN *SW_Domain,
    const char *cacheFileName,
    TimeInt year,
    TimeInt doy
) {
    char reportStr[MAX_FILENAMESIZE] = "\0";

    if (SW_Domain->rank == ROOT_PROC) {
        (void) snprintf(
            reportStr,
            MAX_FILENAMESIZE,
            "continues on day %u (%04u-%03u) from cache file '%s' ...",
            SW_Domain->startSimDay,
            year,
            doy,
            cacheFileName
        );

        SW_MSG_ROOT(reportStr, SW_Domain->rank);
    }
}

/**
@brief Display the number of years that have been simulated by using
a displace of consecutive periods

@param[in] rank Process number known to MPI for the current process (aka rank);
    defaults to 0 (main process) if we are running sequentially
@param[in] printProgressMsg A flag specifying if the program is being run
in a situation in which the yearly progress values can be printed (GoogleTests,
STEPWAT2 and rSOILWAT2)
@param[in] nYears Number of years to display
@param[in] startup A flag specifying if the program is starting up
@param[in] inSpinup Whether the simulation is currently in spinup
@param[in] finalYear A flag specifying if the last year that was simulated
is the last in the simulation
@param[in] displayYears A flag specifying if it is the end of the program
and thus should print out how many years should be printed out
@param[in] finalSpinupYear Specifies if the current year dot is going to be
meant for the last year of the spinup year
*/
static void display_yearly_progress(
    int rank,
    Bool printProgressMsg,
    TimeInt nYears,
    Bool startup,
    Bool inSpinup,
    Bool finalYear,
    Bool displayYears,
    Bool finalSpinupYear
) {
    TimeInt year;
    TimeInt numPrintYears = (finalYear || finalSpinupYear) ? 1 : nYears;

    if (rank == ROOT_PROC && printProgressMsg) {
        if (startup) {
            if (inSpinup) {
                SW_MSG_ROOT("Spinup status", ROOT_PROC);
            } else {
                SW_MSG_ROOT("Yearly simulation status", ROOT_PROC);
            }
        }

        if (!displayYears || finalYear) {
            for (year = 0; year < numPrintYears; year++) {
#if defined(SWMPI)
                sw_printf(".\n");
#else
                sw_printf(".");
#endif
            }
        }

        if (displayYears || finalSpinupYear) {
            sw_printf(
                " (%u %s completed)\n", nYears, (nYears == 1) ? "year" : "years"
            );
        } else if (finalSpinupYear) {
            // Create new line for following dots representing simulation years
            sw_printf("\n");
        }

        (void) fflush(stdout);
    }
}
#endif

/**
@brief Initiate/update variables for a new simulation year. This
function only updates constant simulation information once for
all sites. In addition to the timekeeper (Model), usually only modules
that read input yearly or produce output need to have this call.

@param[in,out] sw Comprehensive struct of type SW_RUN containing all
  information in the simulation
@param[out] LogInfo Holds information on warnings and errors
*/
static void begin_year_const(SW_RUN *sw, LOG_INFO *LogInfo) {
    // SW_F_new_year() not needed

    // call SW_MDL_new_year() first to set up time-related arrays for this
    // year
    SW_MDL_new_year(sw->ModelIn, sw->ModelSim);

    // SW_MKV_new_year() not needed

    SW_VES_new_year(sw->VegEstabIn.count);

    SW_SWC_new_year_const(sw->SoilWatIn, sw->ModelSim->year, LogInfo);

    // SW_CBN_new_year() not needed
    // SW_OUT_new_year() not needed
}

/**
@brief Initiate/update variables for a new simulation year. This
function only updates site-based simulation information. This usually
only modules that read input yearly or produce output need to have this call.

@param[in,out] sw Comprehensive struct of type SW_RUN containing all
  information in the simulation
@param[out] siteLog Site-specific instance of LOG_INFO
*/
static void begin_year_site(SW_RUN *sw, LOG_INFO *siteLog) {
    SW_SWC_new_year_site(
        &sw->SoilWatSim,
        &sw->SiteSim,
        sw->SiteIn->reset_yr,
        sw->RunIn.SiteRunIn.n_layers
    );

    // SW_VPD_new_year(): Dynamic CO2 effects on vegetation
    if (!sw->ModelSim->progRestarted || sw->ModelSim->doy == 1) {
        SW_VPD_new_year(
            sw->RunIn.weathRunAllHist,
            sw->ModelSim,
            &sw->VegProdSim,
            &sw->SoilSim,
            sw->VegProdIn->isBiomAsIf100Cover,
            sw->VegProdIn->veg_method,
            sw->ModelSim->inputYearIdx,
            sw->VegProdIn->nYearsDynamicShort,
            sw->VegProdIn->nYearsDynamicLong,
            sw->SiteIn->methodMaxDepthSoilTemperature,
            &sw->RunIn.VegProdRunIn,
            &sw->VegProdSim.veg,
            &sw->VegProdIn->veg,
            siteLog
        );
    } else {
        // Restart within a year: recalculate annual predictors of this year
        SW_VPD_restart_within_year(
            sw->RunIn.weathRunAllHist,
            sw->ModelSim,
            sw->VegProdIn->veg_method,
            sw->ModelSim->inputYearIdx,
            sw->SiteIn->methodMaxDepthSoilTemperature,
            &sw->VegProdSim
        );

        // Daily vegetation of this year is not cached: recalculate it from
        // the monthly values and the cover of this year (inputs, or cached
        // for dynamic vegetation)
        SW_VPD_calc_daily_veg(
            sw->ModelSim,
            &sw->RunIn.VegProdRunIn,
            sw->VegProdIn->isBiomAsIf100Cover,
            &sw->VegProdSim.veg,
            &sw->VegProdIn->veg
        );
    }

    // SW_SKY_new_year(): Update daily climate variables from monthly values
    SW_SKY_new_year(
        sw->ModelSim,
        &sw->RunIn.SkyRunIn,
        sw->WeatherIn->use_shortWaveRadMonthly,
        siteLog
    );
    if (siteLog->stopRun) {
        return; // Exit function prematurely due to error
    }

    // SW_FLW_new_year() not needed
    SW_SIT_new_year(
        sw->SiteIn->methodMaxDepthSoilTemperature,
        sw->VegProdSim.annTempLongAvg,
        &sw->RunIn.SiteRunIn.Tsoil_constant
    );
}

static void begin_day_const(
    SW_MODEL_SIM *SW_ModelSim,
    SW_OUT_RUN *OutRun,
    TimeInt firstOutYr,
    TimeInt firstOutDoy
) {
    SW_MDL_new_day(SW_ModelSim);
    SW_OUT_new_day(SW_ModelSim, OutRun, firstOutYr, firstOutDoy);
}

static void begin_day_site(SW_RUN *sw, LOG_INFO *LogInfo) {
    SW_WTH_new_day(
        sw->WeatherIn,
        &sw->WeatherSim,
        sw->RunIn.weathRunAllHist,
        sw->SiteIn,
        sw->SoilWatSim.snowpack,
        sw->RunIn.ModelRunIn.isnorth,
        sw->ModelSim->doy,
        sw->ModelSim->inputYearIdx,
        sw->ModelSim->lastdoy,
        LogInfo
    );
}

static void end_day(SW_RUN *sw, SW_OUT_DOM *OutDom, LOG_INFO *LogInfo) {
    if (sw->ModelSim->doOutput) {
        collect_values(sw, OutDom, LogInfo);
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }
    }

    SW_SWC_end_day(&sw->SoilWatSim, sw->RunIn.SiteRunIn.n_layers);
}

/**
@brief Interface function to reduce the complexity of running multiple sites
if only one site is needed, namely when using STEPWAT2/rSOILWAT2 and testing

@param[in] startYear Start year of the simulation
@param[in] endYear End year of the simulation (inclusive)
@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
temporal/spatial information for a set of simulation runs
@param[in] sw_template Template SW_RUN for the function to use as a
reference for local versions of SW_RUN
@param[out] SW_Run Single instance of SW_RUN to simulate
@param[out] LogInfo Holds information on warnings and errors
*/
void SW_CTL_run_single_site(
    TimeInt startYear,
    TimeInt endYear,
    SW_DOMAIN *SW_Domain,
    SW_RUN *sw_template,
    SW_RUN *SW_Run,
    LOG_INFO *LogInfo
) {
    const TimeInt startDay = 1;

    double *tempVals = NULL;
    short *tempShortVals = NULL;
    int *tempIntVals = NULL;
    SW_WALLTIME *wt = NULL;

    TimeInt year;
    TimeInt firstdoy;
    TimeInt lastdoy;
    TimeInt nDays = 0;

    for (year = startYear; year <= endYear; year++) {
        Time_get_sim_doys(
            year,
            SW_Domain->startyr,
            SW_Domain->endyr,
            SW_Domain->firstSimDoy,
            SW_Domain->endend,
            &firstdoy,
            &lastdoy
        );

        nDays += lastdoy - firstdoy + 1;
    }

    SW_CTL_run_daily_timesteps(
        sw_template,
        startDay,
        nDays,
        NO_IO_TIMING,
        tempVals,
        tempShortVals,
        tempIntVals,
        SW_Domain,
        SW_Run,
        LogInfo,
        wt,
        NULL,
        LogInfo
    );
}

/**
@brief Copy dynamic memory from a template SW_RUN to a new instance

@param[in] source Source struct of type SW_RUN to copy
@param[out] dest Destination struct of type SW_RUN to be copied into
@param[in] copyWeatherHist Specifies if the weather data should be copied;
this only has the chance to be false when the program is dealing with
nc inputs
@param[in] n_weathYears Number of years of weather to copy
@param[out] LogInfo Holds information on warnings and errors
*/
void SW_RUN_deepCopy(
    SW_RUN *source,
    SW_RUN *dest,
    Bool copyWeatherHist,
    TimeInt n_weathYears,
    LOG_INFO *LogInfo
) {
    TimeInt year;

#if defined(SWNETCDF)
    SW_WEATHER_HIST *weathPtr = dest->RunIn.weathRunAllHist;
#endif
    const IntU prevEstabCount = source->VegEstabIn.count;

    memcpy(dest, source, sizeof(*dest));

    /* Copy vegetation parameters */
    SW_VPD_init_ptrs(&dest->VegProdSim);

    /* Copy vegetation establishment parameters */
    SW_VES_init_ptrs(&dest->VegEstabIn, dest->ves_p_accu, dest->ves_p_oagg);
    dest->VegEstabIn.count = prevEstabCount;

    SW_MKV_init_ptrs(&dest->MarkovIn);

#if defined(SWNETCDF)
    dest->RunIn.weathRunAllHist = weathPtr;
#else
    /* Allocate memory and copy daily weather */
    dest->RunIn.weathRunAllHist = NULL;

    SW_WTH_allocateAllWeather(
        &dest->RunIn.weathRunAllHist, n_weathYears, LogInfo
    );
    checkReturn(LogInfo->stopRun);
#endif

    memcpy(
        &dest->VegEstabSim.parms,
        &source->VegEstabSim.parms,
        sizeof(dest->VegEstabSim.parms)
    );

    SW_VegEstab_alloc_outptrs(
        dest->ves_p_accu, dest->ves_p_oagg, source->VegEstabIn.count, LogInfo
    );

    if (copyWeatherHist) {
        for (year = 0; year < n_weathYears; year++) {
            Mem_Copy(
                &dest->RunIn.weathRunAllHist[year],
                &source->RunIn.weathRunAllHist[year],
                sizeof(SW_WEATHER_HIST)
            );
        }
    }

    /* Copy weather generator parameters */
    if (dest->WeatherIn->generateWeatherMethod == wgMKV) {
        allocateMKV(&dest->MarkovIn, LogInfo);
        if (LogInfo->stopRun) {
            return;
        }

        copyMKV(&dest->MarkovIn, &source->MarkovIn);
    }
}

/**
@brief Fill weather of days before StartDoy from a complete year and check
weather of days after EndDoy

Two blocks of days lie outside the output period:
  - Block A: days `1 ... StartDoy - 1` of the first year (if StartDoy > 1)
  - Block B: days `EndDoy + 1 ... 365|366` of the last year
    (if EndDoy is before December 31)

Annual climate predictors are calculated from the full calendar year
(see calc_yearly_hist_vals()) and used by
  - (i) `veg_method = 1` (\ref VEG_METHOD_LONG_EST, vegetation estimated from
    long-term climate): calcSiteClimate() uses all days of all years,
    before the spin-up and the simulation start
    (see SW_CTL_prepare_simulation());
  - (ii) `veg_method = 2` (\ref VEG_METHOD_DYN_EST, dynamic vegetation) and
  - (iii) the soil temperature boundary from annual air temperature
    (`use_soil_temp` and `methodMaxDepthSoilTemperature = 1`):
    a year uses the predictors of the previous year, the first simulated
    year its own predictors (see update_veg_yearly()).

A block is needed (per site) as follows:
  - Block A: if it is simulated, i.e., spin-up continues through it into
    StartDoy (see SW_DOM_calc_firstSimDoy()), or for (i), (ii), and (iii).
  - Block B: for (i); for (ii) and (iii) only if the last year is also the
    first simulated year (StartYear = EndYear; spin-up is then not possible,
    see SW_DOM_check_time()), otherwise the predictors of the last year are
    never used. Block B is not needed for `veg_method = 0`
    (\ref VEG_METHOD_FILE) without (iii).

If any day of a needed block A is missing after imputation
(see SW_WTH_is_day_missing()), all days of the block are copied by calendar
date from a complete, finalized year (warning): the last sampled spin-up
year, otherwise the first complete simulation year. A source year that is not
yet finalized is finalized as a copy
(see SW_WTH_finalize_weather_out_of_order()), i.e., the simulated years are
finalized in order. If any day of a needed block B is missing, the site stops
with an error. Needed blocks are then checked (see checkYearlyWeather()).

If all years are held (not with netCDF-based modes or STEPWAT2),
SW_CTL_prepare_simulation() calls this function for the first and the last
year before the spin-up and before the vegetation is estimated (i), i.e.,
block A is filled and block B is checked once; the calls when these years are
prepared for simulation then find no missing days.

Block B is not filled: in a single-year simulation, there is no complete year
to fill from. A possible future option is to fill block B in the same
way as block A, from the last sampled spin-up year or the last complete
simulation year.

@param[in] sw_template Template SW_RUN (holds all years of weather if
    weather is not read from netCDF in nc mode)
@param[in,out] SW_Domain Struct of type SW_DOMAIN holding constant
    temporal/spatial information for a set of simulation runs
@param[in,out] SW_Runs A list of SW_RUN instances of size "nActiveSites"
@param[in,out] siteLogs A list of LOG_INFO instances of size "nActiveSites"
@param[in] tempVals An allocated space to store temporary input values
@param[in] year Calendar year whose blocks are handled
@param[in] inputYearIdx Index of `year` in \ref SW_RUN_INPUTS.weathRunAllHist
@param[out] main_LogInfo Holds information on warnings and errors
*/
static void fill_weather_blocks(
    SW_RUN *sw_template,
    SW_DOMAIN *SW_Domain,
    SW_RUN *SW_Runs,
    LOG_INFO *siteLogs,
    const double *tempVals,
    TimeInt year,
    TimeInt inputYearIdx,
    LOG_INFO *main_LogInfo
) {
    const size_t nActiveSites = SW_Domain->nActiveSuidsProc;
    const TimeInt lastCalDoy = Time_get_lastdoy_y(year);
    const Bool hasBlockA =
        (Bool) (year == SW_Domain->startyr && SW_Domain->startstart > 1);
    const Bool hasBlockB =
        (Bool) (year == SW_Domain->endyr && SW_Domain->endend < lastCalDoy);
    const Bool bridge = (Bool) (SW_Domain->firstSimDoy < SW_Domain->startstart);
    /* The last year is the first simulated year (spin-up requires a complete
       year, see SW_DOM_check_time()) */
    const Bool lastIsFirstYr = (Bool) (SW_Domain->startyr == SW_Domain->endyr);

#if defined(SWNETCDF)
    const Bool callForEstWeathCoeff = swFALSE;
    const Bool readWeather =
        SW_Domain->netCDFInput.readInVars[eSW_InWeather][0];
    const Bool readConstInfo = swFALSE;
    const SW_WEATHER_INPUTS *weathIn = &SW_Domain->SW_ConstInfo.WeatherIn;
    /* Site-specific monthly climate values exist only if read from nc */
    const Bool setSiteClimate =
        (Bool) (SW_Domain->netCDFInput.readInVars[eSW_InClimate][0] &&
                (weathIn->use_cloudCoverMonthly ||
                 weathIn->use_humidityMonthly || weathIn->use_windSpeedMonthly)
        );
    SW_SOIL_RUN_INPUTS *nullSoils = NULL;
    SW_WEATHER_HIST *savedTargets = NULL;
    TimeInt savedYear;
    TimeInt savedYearIdx;
    IntU savedWeathFileIndex;
    TimeInt days_in_month[MAX_MONTHS];
    TimeInt cum_monthdays[MAX_MONTHS];

    const Bool readTempPPTOnly = swFALSE;
#if defined(SWMPI)
    const int numReduceElem = 1;
#endif
#else
    (void) tempVals;
    (void) sw_template;
#endif

    TimeInt blockFirst[2];
    TimeInt blockLast[2];
    TimeInt firstCompleteYr;
    TimeInt lastCompleteYr;
    TimeInt nComplete;
    TimeInt sourceYear;
    int block;
    size_t site;
    Bool climateAllYrs;
    Bool predictors;
    Bool missingDays;
    Bool copyFinalized;
    Bool needs[2];
    Bool *needed = NULL;
    Bool *fills = NULL;
    int anyFill = 0;
    int anyFillAll = 0;
    SW_WEATHER_HIST *target;
    SW_WEATHER_HIST sourceWeather;
    const SW_WEATHER_HIST *source;

    if (!hasBlockA && !hasBlockB) {
        return;
    }

    blockFirst[0] = 1;
    blockLast[0] = SW_Domain->startstart - 1;
    blockFirst[1] = SW_Domain->endend + 1;
    blockLast[1] = lastCalDoy;

    nComplete = Time_get_complete_years(
        SW_Domain->startyr,
        SW_Domain->endyr,
        SW_Domain->startstart,
        SW_Domain->endend,
        &firstCompleteYr,
        &lastCompleteYr
    );
    // Use the last spin-up year only if it is a complete simulation year
    sourceYear =
        (nComplete > 0 && SW_Domain->SW_SpinUp.lastYear >= firstCompleteYr &&
         SW_Domain->SW_SpinUp.lastYear <= lastCompleteYr) ?
            SW_Domain->SW_SpinUp.lastYear :
            firstCompleteYr;

    // Which sites need a block (two flags per site) and fill block A
    needed = (Bool *) Mem_Malloc(
        sizeof(Bool) * 2 * nActiveSites, "fill_weather_blocks", main_LogInfo
    );
    if (!main_LogInfo->stopRun) {
        fills = (Bool *) Mem_Malloc(
            sizeof(Bool) * nActiveSites, "fill_weather_blocks", main_LogInfo
        );
    }
    // All processes stop if one failed (before any collective call)
    checkJumpToLabel(main_LogInfo->stopRun, freeMem);

    for (site = 0; site < nActiveSites; site++) {
        target = &SW_Runs[site].RunIn.weathRunAllHist[inputYearIdx];
        climateAllYrs =
            (Bool) (SW_Runs[site].VegProdIn->veg_method == VEG_METHOD_LONG_EST);
        predictors =
            (Bool) (climateAllYrs ||
                    SW_Runs[site].VegProdIn->veg_method == VEG_METHOD_DYN_EST ||
                    (SW_Runs[site].SiteIn->use_soil_temp &&
                     SW_Runs[site].SiteIn->methodMaxDepthSoilTemperature == 1));
        needs[0] = (Bool) (hasBlockA && (bridge || predictors));
        needs[1] = (Bool) (hasBlockB &&
                           (climateAllYrs || (predictors && lastIsFirstYr)));
        // NOLINTNEXTLINE(clang-analyzer-core.NullDereference)
        fills[site] = swFALSE;

        for (block = 0; block < 2; block++) {
            needed[(2 * site) + block] =
                (Bool) (!siteLogs[site].stopRun && needs[block]);
            // Scan for missing days only if the block is needed
            missingDays =
                (Bool) (needed[(2 * site) + block] &&
                        SW_WTH_any_day_missing(
                            target,
                            blockFirst[block],
                            blockLast[block],
                            SW_Runs[site].WeatherIn->use_shortWaveRadMonthly
                        ));

            if (missingDays && block == 1) {
                LogError(
                    &siteLogs[site],
                    LOGERROR,
                    "Weather of days %u-%u of year %u (after EndDoy) is "
                    "missing; it is needed for %s and is not filled.",
                    blockFirst[block],
                    blockLast[block],
                    year,
                    (climateAllYrs) ? "vegetation estimated from climate "
                                      "(veg_method 1)" :
                                      "annual climate predictors"
                );
            } else if (missingDays && nComplete == 0) {
                LogError(
                    &siteLogs[site],
                    LOGERROR,
                    "Weather of days %u-%u of year %u is missing and "
                    "there is no complete simulation year to fill them.",
                    blockFirst[block],
                    blockLast[block],
                    year
                );
            } else if (missingDays) {
#if defined(STEPWAT)
                // STEPWAT2 holds weather of the current year only
                LogError(
                    &siteLogs[site],
                    LOGERROR,
                    "Weather of days %u-%u of year %u is missing "
                    "(filling from another year is not supported).",
                    blockFirst[block],
                    blockLast[block],
                    year
                );
#else
                fills[site] = swTRUE;
#endif
            }
        }

        anyFill = (anyFill || fills[site]);
    }

#if defined(SWMPI)
    SW_MPI_Allreduce(
        &anyFill, &anyFillAll, numReduceElem, MPI_INT, MPI_MAX, MPI_COMM_WORLD
    );
#else
    anyFillAll = anyFill;
#endif

    if (anyFillAll) {
#if defined(SWNETCDF)
        if (readWeather) {
            /* Read the source year for all sites (collective read), keep the
               current year aside */
            savedTargets = (SW_WEATHER_HIST *) Mem_Malloc(
                sizeof(SW_WEATHER_HIST) * nActiveSites,
                "fill_weather_blocks",
                main_LogInfo
            );
            checkJumpToLabel(main_LogInfo->stopRun, freeMem);

            for (site = 0; site < nActiveSites; site++) {
                savedTargets[site] = SW_Runs[site].RunIn.weathRunAllHist[0];
            }

            savedYear = SW_Domain->SW_ConstInfo.ModelSim.year;
            savedYearIdx = SW_Domain->SW_ConstInfo.ModelSim.yearIdx;
            savedWeathFileIndex = SW_Domain->SW_PathInputs.weathStartFileIndex;
            SW_Domain->SW_ConstInfo.ModelSim.year = sourceYear;
            SW_Domain->SW_ConstInfo.ModelSim.yearIdx =
                sourceYear - SW_Domain->startyr;
            SW_Domain->SW_PathInputs.weathStartFileIndex = 0;
            Time_new_year(
                sourceYear,
                SW_Domain->SW_ConstInfo.ModelSim.days_in_month,
                SW_Domain->SW_ConstInfo.ModelSim.cum_monthdays
            );

            /* Weather files are re-opened only if the file index changes;
               close them so that the files of the source year are opened
               (and, below, again those of the current year) */
            SW_NCIN_close_in_files(SW_Domain->SW_PathInputs.openInWeathFileID);

            SW_NCIN_read_inputs(
                SW_Runs,
                SW_Domain,
                readConstInfo,
                callForEstWeathCoeff,
                SW_Domain->SW_ConstInfo.ModelSim.year,
                SW_Domain->SW_ConstInfo.ModelSim.yearIdx,
                (double *) tempVals,
                readTempPPTOnly,
                nActiveSites,
                nullSoils,
                siteLogs,
                main_LogInfo
            );

            SW_NCIN_close_in_files(SW_Domain->SW_PathInputs.openInWeathFileID);

            SW_Domain->SW_ConstInfo.ModelSim.year = savedYear;
            SW_Domain->SW_ConstInfo.ModelSim.yearIdx = savedYearIdx;
            SW_Domain->SW_PathInputs.weathStartFileIndex = savedWeathFileIndex;
            Time_new_year(
                savedYear,
                SW_Domain->SW_ConstInfo.ModelSim.days_in_month,
                SW_Domain->SW_ConstInfo.ModelSim.cum_monthdays
            );
            checkJumpToLabel(main_LogInfo->stopRun, freeMem);
        }
#endif

        for (site = 0; site < nActiveSites; site++) {
            if (!fills[site] || siteLogs[site].stopRun) {
                continue;
            }

            target = &SW_Runs[site].RunIn.weathRunAllHist[inputYearIdx];

#if defined(SWNETCDF)
            if (readWeather) {
                sourceWeather = SW_Runs[site].RunIn.weathRunAllHist[0];
                target = &savedTargets[site];
            } else {
                // Template holds all years as read (weather not from nc)
                sourceWeather =
                    sw_template->RunIn
                        .weathRunAllHist[sourceYear - SW_Domain->startyr];

                /* Replace the template's monthly climate values with the
                   site's values (as for the current year) */
                if (setSiteClimate) {
                    Time_init_model(days_in_month);
                    Time_new_year(sourceYear, days_in_month, cum_monthdays);
                    SW_WTH_setWeathUsingClimate(
                        &sourceWeather,
                        sourceYear,
                        weathIn->use_cloudCoverMonthly,
                        weathIn->use_humidityMonthly,
                        weathIn->use_windSpeedMonthly,
                        cum_monthdays,
                        days_in_month,
                        SW_Runs[site].RunIn.SkyRunIn.cloudcov,
                        SW_Runs[site].RunIn.SkyRunIn.windspeed,
                        SW_Runs[site].RunIn.SkyRunIn.r_humidity
                    );
                }
            }
            sourceWeather.finalized = swFALSE;
#else
            sourceWeather =
                SW_Runs[site]
                    .RunIn.weathRunAllHist[sourceYear - SW_Domain->startyr];
#endif

            // Finalize a copy (the source year itself is finalized in order)
            copyFinalized = (Bool) !sourceWeather.finalized;
            if (copyFinalized) {
                SW_WTH_finalize_weather_out_of_order(
                    &SW_Runs[site].MarkovIn,
                    SW_Runs[site].WeatherIn,
                    &sourceWeather,
                    &SW_Runs[site].WeatherSim,
                    sourceYear,
                    SW_Domain->startstart,
                    SW_Domain->endend,
                    SW_Domain->startyr,
                    SW_Domain->endyr,
                    &siteLogs[site]
                );
            }
            source = &sourceWeather;

            if (siteLogs[site].stopRun) {
                continue;
            }

            SW_WTH_copy_days_by_date(
                target, year, source, sourceYear, blockFirst[0], blockLast[0]
            );

            LogError(
                &siteLogs[site],
                LOGWARN,
                "Weather of days %u-%u of year %u (outside the output "
                "period) has missing values; filled with the same calendar "
                "dates of year %u%s.",
                blockFirst[0],
                blockLast[0],
                year,
                sourceYear,
                (copyFinalized) ? " (imputed values may differ from those "
                                  "used when that year is simulated)" :
                                  ""
            );
        }

#if defined(SWNETCDF)
        if (readWeather) {
            for (site = 0; site < nActiveSites; site++) {
                SW_Runs[site].RunIn.weathRunAllHist[0] = savedTargets[site];
            }
            free(savedTargets);
            savedTargets = NULL;
        }
#endif
    }

    // Check needed blocks (output days are checked when finalized)
    for (site = 0; site < nActiveSites; site++) {
        for (block = 0; block < 2; block++) {
            if (siteLogs[site].stopRun || !needed[(2 * site) + block]) {
                continue;
            }
            checkYearlyWeather(
                &SW_Runs[site].RunIn.weathRunAllHist[inputYearIdx],
                blockFirst[block],
                blockLast[block],
                year,
                year,
                year,
                1,
                &siteLogs[site]
            );
        }
    }

freeMem:
#if defined(SWNETCDF)
    if (!isnull(savedTargets)) {
        free(savedTargets);
    }
#endif
    if (!isnull(needed)) {
        free(needed);
    }
    if (!isnull(fills)) {
        free(fills);
    }
}

#if !defined(STEPWAT)
/**
@brief Draw the spin-up years

Mode 1 samples each year at random (with replacement) from the first
`scope` complete simulation years; mode 2 repeats the sequence of the first
`scope` complete simulation years until `duration` years are reached.
A partial first or last year is not complete (see SW_DOM_check_time()).

The years are stored in \ref SW_DOMAIN.SW_SpinUp (see \ref SW_SPINUP.years),
which replaces years drawn earlier. The last sampled year is stored as
\ref SW_SPINUP.lastYear, the source of weather that fills days outside the
output period (see fill_weather_blocks()).

Mode 1 draws with `spinup_rng`, or, in rSOILWAT2, with R's random number
generator, which the weather generator shares; hence, the years are drawn
before any weather is finalized and are stored instead of drawn again.

@param[in,out] SW_Domain Struct of type SW_DOMAIN holding constant
    temporal/spatial information for a set of simulation runs
@param[out] LogInfo Holds information on warnings and errors
*/
static void draw_spinup_years(SW_DOMAIN *SW_Domain, LOG_INFO *LogInfo) {
#ifdef SWDEBUG
    int debug = 0;
#endif

    SW_SPINUP *spinIn = &SW_Domain->SW_ConstInfo.ModelIn.SW_SpinUp;
    SW_SPINUP *spinDom = &SW_Domain->SW_SpinUp;
    const TimeInt duration = spinIn->duration;
    const TimeInt scope = spinIn->scope;

    unsigned int i;
    unsigned int k;
    unsigned int quotient = 0;
    unsigned int remainder = 0;
    TimeInt firstyr;
    TimeInt lastCompleteYr;
    TimeInt finalyr;
    TimeInt nComplete;
    TimeInt *years;

    if (!isnull(spinDom->years)) {
        free((void *) spinDom->years);
        spinDom->years = NULL;
    }
    spinDom->nYears = 0;

    if (duration == 0) {
        return; // No spin-up
    }

    nComplete = Time_get_complete_years(
        SW_Domain->SW_ConstInfo.ModelIn.startyr,
        SW_Domain->SW_ConstInfo.ModelIn.endyr,
        SW_Domain->SW_ConstInfo.ModelIn.startstart,
        SW_Domain->SW_ConstInfo.ModelIn.endend,
        &firstyr,
        &lastCompleteYr
    );
    if (nComplete < scope) {
        LogError(
            LogInfo,
            LOGERROR,
            "Spin-up scope (%u) exceeds the number of complete simulation "
            "years.",
            scope
        );
        return; // Exit function prematurely due to error
    }
    finalyr = firstyr + scope - 1;

    years = (TimeInt *) Mem_Malloc(
        sizeof(TimeInt) * duration, "draw_spinup_years", LogInfo
    );
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }

#ifdef SWDEBUG
    if (debug) {
        sw_printf(
            "'draw_spinup_years': "
            "mode = %d, duration = %d (# years), "
            "scope = %d [# calendar years out of %d-%d]\n",
            spinIn->mode,
            duration,
            scope,
            firstyr,
            finalyr
        );
    }
#endif

    switch (spinIn->mode) {
    case 2:
        // initialize structured array
        if (duration <= scope) {
            // 1:m
            for (i = 0; i < duration; i++) {
                years[i] = firstyr + i;
            }
        } else {
            // { {1:n}_(m//n), 1:(m%n) }
            quotient = duration / scope;
            remainder = duration % scope;
            for (i = 0; i < quotient * scope; i++) {
                years[i] = firstyr + (i % scope);
            }
            for (i = 0; i < remainder; i++) {
                k = i + (scope * quotient);
                years[k] = firstyr + i;
            }
        }

        break;
    default: // same as case 1
        // initialize random array
        for (i = 0; i < duration; i++) {
            years[i] = (TimeInt
            ) RandUniIntRange(firstyr, finalyr, &spinIn->spinup_rng);
        }
        break;
    }

    spinDom->years = years;
    spinDom->nYears = duration;

    // Last sampled year: source of weather for days outside the output
    // period (see fill_weather_blocks())
    spinDom->lastYear = years[duration - 1];
    // Keep the template's copy (SW_ConstInfo.ModelIn) equal to
    // SW_Domain->SW_SpinUp; currently, nothing reads it. A resumed run
    // does not draw, but the copy is still correct:
    // SW_DOM_SimSet() restores SW_Domain->SW_SpinUp.lastYear from the
    // cache, then SW_MDL_get_ModelRun() copies SW_Domain->SW_SpinUp
    // into the template
    spinIn->lastYear = spinDom->lastYear;
}
#endif

/**
@brief Finalize the daily weather of one year of a site, unless the year is
already finalized (see SW_WTH_finalize_yearly_weather())

@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
    temporal/spatial information for a set of simulation runs
@param[in,out] sw Comprehensive struct of type SW_RUN (one site)
@param[in] year Calendar year
@param[in] inputYearIdx Index of `year` in \ref SW_RUN_INPUTS.weathRunAllHist
@param[in] cum_monthdays Cumulative number of days per month of `year`
@param[in] days_in_month Number of days per month of `year`
@param[out] LogInfo Holds information on warnings and errors
*/
static void finalize_site_year(
    const SW_DOMAIN *SW_Domain,
    SW_RUN *sw,
    TimeInt year,
    TimeInt inputYearIdx,
    TimeInt cum_monthdays[],
    TimeInt days_in_month[],
    LOG_INFO *LogInfo
) {
    const TimeInt n_years = 1;
    SW_WEATHER_HIST *yearWeather = &sw->RunIn.weathRunAllHist[inputYearIdx];

    if (LogInfo->stopRun || yearWeather->finalized) {
        return;
    }

    SW_WTH_finalize_yearly_weather(
        &sw->MarkovIn,
        sw->WeatherIn,
        yearWeather,
        &sw->WeatherSim,
        cum_monthdays,
        days_in_month,
        year,
        n_years,
        SW_Domain->startstart,
        SW_Domain->endend,
        SW_Domain->startyr,
        SW_Domain->endyr,
        sw->WeatherSim.trivialScaling,
        LogInfo
    );
}

#if !defined(SWNETCDF) && !defined(STEPWAT)
/**
@brief Finalize the weather of all simulation years and handle the days
outside the output period

Years that are not yet finalized are finalized in calendar order, with the
state of the weather generator and of LOCF imputation carried from year to
year (see SW_WTH_finalize_yearly_weather()): each year starts from the last
day of the previous year (see SW_WTH_set_eoy_weather()), as in a simulation
without spin-up. Hence, the imputed weather is one realization that does not
depend on the spin-up years nor on `veg_method`; the spin-up, the
simulation, and vegetation estimated from climate
(`veg_method = 1`, \ref VEG_METHOD_LONG_EST) use the same weather.
The end-of-year weather is left at the last day of the last year;
it is not used again because all years are finalized. Then, block A of the
first year is filled and block B of the last year is checked
(see fill_weather_blocks()).

Not available with netCDF-based modes and STEPWAT2 (weather is held one year
at a time).

@param[in] sw_template Template SW_RUN
@param[in,out] SW_Domain Struct of type SW_DOMAIN holding constant
    temporal/spatial information for a set of simulation runs
@param[in,out] SW_Runs A list of SW_RUN instances of size "nActiveSites"
@param[in,out] siteLogs A list of LOG_INFO instances of size "nActiveSites"
@param[in] tempVals An allocated space to store temporary input values
@param[out] main_LogInfo Holds information on warnings and errors
*/
static void prepare_weather_all_years(
    SW_RUN *sw_template,
    SW_DOMAIN *SW_Domain,
    SW_RUN *SW_Runs,
    LOG_INFO *siteLogs,
    const double *tempVals,
    LOG_INFO *main_LogInfo
) {
    const size_t nActiveSites = SW_Domain->nActiveSuidsProc;
    const TimeInt startyr = SW_Domain->startyr;
    const TimeInt endyr = SW_Domain->endyr;
    const TimeInt nYears = endyr - startyr + 1;
    const TimeInt blockYears[2] = {startyr, endyr};
    const int nBlockYears = (startyr == endyr) ? 1 : 2;

    size_t site;
    int i;
    TimeInt yearIdx;
    TimeInt days_in_month[MAX_MONTHS];
    TimeInt cum_monthdays[MAX_MONTHS];

    Time_init_model(days_in_month);

    for (yearIdx = 0; yearIdx < nYears; yearIdx++) {
        Time_new_year(startyr + yearIdx, days_in_month, cum_monthdays);

        for (site = 0; site < nActiveSites; site++) {
            finalize_site_year(
                SW_Domain,
                &SW_Runs[site],
                startyr + yearIdx,
                yearIdx,
                cum_monthdays,
                days_in_month,
                &siteLogs[site]
            );

            // The next year starts from the last day of this year
            SW_WTH_set_eoy_weather(
                &SW_Runs[site].WeatherSim,
                &SW_Runs[site].RunIn.weathRunAllHist[yearIdx],
                Time_get_lastdoy_y(startyr + yearIdx) - 1
            );
        }
    }

    // Fill block A of the first year, check block B of the last year
    for (i = 0; i < nBlockYears && !main_LogInfo->stopRun; i++) {
        fill_weather_blocks(
            sw_template,
            SW_Domain,
            SW_Runs,
            siteLogs,
            tempVals,
            blockYears[i],
            blockYears[i] - startyr,
            main_LogInfo
        );
    }
}
#endif

/**
@brief Prepare all sites for the spin-up and the simulation

Called once after SW_CTL_init_run() has run for all sites, and before
SW_CTL_run_spinup() and the first simulated day (e.g., by
SW_CTL_run_single_site()); required by both (see
\ref SW_MODEL_SIM.simPrepared). A repeated call draws new spin-up years.
Steps:
  1. Draw the spin-up years (see draw_spinup_years()); this is the first use
     of a random number generator after SW_CTL_init_run().
  2. Finalize the weather of all years in calendar order, fill block A, and
     check block B (see prepare_weather_all_years()).
  3. Initialize vegetation once per site (see SW_VPD_init_run_calc()),
     i.e., spin-up and simulation use the same vegetation.

Steps carried out by mode:
  - text-based mode and rSOILWAT2: step 1 if spin-up is turned on;
    steps 2 and 3.
  - netCDF-based modes (nc, mpi): step 1 if spin-up is turned on and the
    program is not restarted (a restarted run skips the spin-up); step 3.
    Step 2 is an error if `veg_method = 1` and skipped otherwise: these modes
    hold the weather of one year at a time and finalize each year when it is
    simulated.
  - STEPWAT2: step 3 only (`veg_method = 0`); STEPWAT2 does not run a
    spin-up and finalizes the weather of each year when it is simulated.

@param[in,out] SW_Domain Struct of type SW_DOMAIN holding constant
    temporal/spatial information for a set of simulation runs
@param[in] tempVals An allocated space to store temporary input values
    (may be NULL if not used)
@param[in] sw_template Template SW_RUN for the function to use as a
    reference for local versions of SW_RUN
@param[in,out] SW_Runs A list of SW_RUN instances of size "nActiveSites"
@param[in,out] siteLogs A list of LOG_INFO instances of size "nActiveSites"
@param[out] main_LogInfo Holds information on warnings and errors
*/
void SW_CTL_prepare_simulation(
    SW_DOMAIN *SW_Domain,
    const double *tempVals,
    SW_RUN *sw_template,
    SW_RUN *SW_Runs,
    LOG_INFO *siteLogs,
    LOG_INFO *main_LogInfo
) {
    const size_t nActiveSites = SW_Domain->nActiveSuidsProc;

    size_t site;

    SW_Domain->SW_ConstInfo.ModelSim.simPrepared = swFALSE;

#if !defined(STEPWAT)
    // Step 1: draw spin-up years
    if (SW_Domain->SW_ConstInfo.ModelIn.SW_SpinUp.spinup &&
        !SW_Domain->SW_ConstInfo.ModelSim.progRestarted) {
        draw_spinup_years(SW_Domain, main_LogInfo);
        if (main_LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }
    }
#endif

    // Step 2: weather of all years
#if defined(SWNETCDF)
    /* Weather is read one year at a time, but vegetation estimated from
       climate needs all years; SW_VPD_read() rejects `veg_method` 1 earlier,
       this check covers callers that set it otherwise (`veg_method` is a
       domain-wide setting) */
    if (SW_Domain->SW_ConstInfo.VegProdIn.veg_method == VEG_METHOD_LONG_EST) {
        LogError(
            main_LogInfo,
            LOGERROR,
            "Vegetation estimated from climate ('veg_method' 1) is not "
            "available with netCDF-based modes."
        );
        return; // Exit function prematurely due to error
    }
    (void) tempVals;
    (void) sw_template;
#elif defined(STEPWAT)
    (void) tempVals;
    (void) sw_template;
#else
    prepare_weather_all_years(
        sw_template, SW_Domain, SW_Runs, siteLogs, tempVals, main_LogInfo
    );
    if (main_LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }
#endif

    // Step 3: initialize vegetation
    for (site = 0; site < nActiveSites; site++) {
        // NOLINTNEXTLINE(clang-analyzer-core.NullDereference)
        if (!siteLogs[site].stopRun) {
            SW_VPD_init_run_calc(&SW_Runs[site], &siteLogs[site]);
        }
    }

    // A failed site does not stop other sites (nc, mpi); see siteLogs
    SW_Domain->SW_ConstInfo.ModelSim.simPrepared =
        (Bool) !main_LogInfo->stopRun;
}

/**
@brief Prepare necessary information for the next day of the simulation

@param[in] sw_template Template SW_RUN for the function to use as a
reference for local versions of SW_RUN
@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
temporal/spatial information for a set of simulation runs
@param[in] siteLogs A list of LOG_INFO instances of size "nActiveSites" that
will be used to store site log information through all daily runs
@param[in] tempVals An allocated space to store temporary input values
for converting and setting into proper location
@param[in] initYear A flag specifying if it is the first day of the
program run and we need to read and/or setup weather
@param[in] doIOPlusTiming A flag specifying that this function is to perform
I/O and timing operations
@param[in,out] SW_Runs A list of SW_RUN instances of size "nActiveSites" that
will be used for holding all information for the simulation
@param[out] SW_WallTime Struct of type SW_WALLTIME that holds timing
information for the program run
@param[out] main_LogInfo Holds information on warnings and errors
*/
static void prepare_next_day(
    SW_RUN *sw_template,
    SW_DOMAIN *SW_Domain,
    LOG_INFO *siteLogs,
    const double *tempVals,
    Bool initYear,
    Bool doIOPlusTiming,
    SW_RUN *SW_Runs,
    SW_WALLTIME *SW_WallTime,
    LOG_INFO *main_LogInfo
) {
#ifdef SWDEBUG
    int debug = 0;
#endif

#if defined(SWNETCDF)
    const Bool readWeather =
        SW_Domain->netCDFInput.readInVars[eSW_InWeather][0];
    const Bool readConstInfo = swFALSE;
    const Bool readTempPPTOnly = swFALSE;
    const Bool callForEstWeathCoeff = swFALSE;

    WallTimeSpec tsr;
    Bool ok_tsr = swFALSE;
    SW_SOIL_RUN_INPUTS *nullSoils = NULL;
    TimeInt *yearIdx = &SW_Domain->SW_ConstInfo.ModelSim.yearIdx;
    TimeInt inputIdx;
    const SW_WEATHER_INPUTS *weathIn = &SW_Domain->SW_ConstInfo.WeatherIn;
    /* Site-specific monthly climate values exist only if read from nc */
    const Bool setSiteClimate =
        (Bool) (SW_Domain->netCDFInput.readInVars[eSW_InClimate][0] &&
                (weathIn->use_cloudCoverMonthly ||
                 weathIn->use_humidityMonthly || weathIn->use_windSpeedMonthly)
        );
#endif

    size_t site;
    size_t nActiveSites = SW_Domain->nActiveSuidsProc;
    TimeInt inputYearIdx = SW_Domain->SW_ConstInfo.ModelSim.inputYearIdx;

    TimeInt *doy = &SW_Domain->SW_ConstInfo.ModelSim.doy;
    TimeInt lastDoy = SW_Domain->SW_ConstInfo.ModelSim.lastdoy;
#if !defined(STEPWAT)
    // STEPWAT2 sets the year (one year per call)
    TimeInt *year = &SW_Domain->SW_ConstInfo.ModelSim.year;
#endif
    Bool fatalError = swTRUE;
    Bool newYear = (Bool) (initYear || *doy == lastDoy + 1);

#ifdef SWDEBUG
    if (debug) {
        sw_printf("\t: begin day = %d ... ", *doy);
    }
#endif

    if (initYear && !SW_Domain->SW_ConstInfo.ModelSim.simPrepared) {
        LogError(
            main_LogInfo,
            LOGERROR,
            "SW_CTL_prepare_simulation() must be called after "
            "SW_CTL_init_run() and before the first simulated day."
        );
        return; // Exit function prematurely due to error
    }

    if (newYear) {
#if !defined(STEPWAT)
        if (!initYear && *doy == lastDoy + 1) {
            (*year)++;
            *doy = 1; // SW_MDL_new_year() sets first day of new year
        }
#endif

        begin_year_const(sw_template, main_LogInfo);
        checkReturn(main_LogInfo->stopRun);

#if defined(SWNETCDF)
        inputIdx = (readWeather) ? inputYearIdx : *yearIdx;

        for (site = 0; site < nActiveSites; site++) {
            formatLogStage(
                siteLogs[site].logStage, sizeof siteLogs[site].logStage, "input"
            );
        }

        if (readWeather) {
            if (doIOPlusTiming) {
                set_walltime(&tsr, &ok_tsr);
            }
            SW_NCIN_read_inputs(
                SW_Runs,
                SW_Domain,
                readConstInfo,
                callForEstWeathCoeff,
                SW_Domain->SW_ConstInfo.ModelSim.year,
                SW_Domain->SW_ConstInfo.ModelSim.yearIdx,
                (double *) tempVals,
                readTempPPTOnly,
                SW_Domain->nActiveSuidsProc,
                nullSoils,
                siteLogs,
                main_LogInfo
            );
            if (doIOPlusTiming) {
                SW_WT_TimeRun(tsr, ok_tsr, TIME_IO_IN, SW_WallTime);
            }
            checkJumpToLabel(main_LogInfo->stopRun, handleLogs);
        } else {
            for (site = 0; site < nActiveSites; site++) {
                memcpy(
                    &SW_Runs[site].RunIn.weathRunAllHist[0],
                    &sw_template->RunIn.weathRunAllHist[inputIdx],
                    sizeof(SW_WEATHER_HIST)
                );

                /* Daily weather of the template interpolated the template's
                   monthly climate values; replace them with the site's
                   values if those are site-specific (nc inputs) */
                if (setSiteClimate) {
                    SW_WTH_setWeathUsingClimate(
                        &SW_Runs[site].RunIn.weathRunAllHist[0],
                        *year,
                        weathIn->use_cloudCoverMonthly,
                        weathIn->use_humidityMonthly,
                        weathIn->use_windSpeedMonthly,
                        SW_Domain->SW_ConstInfo.ModelSim.cum_monthdays,
                        SW_Domain->SW_ConstInfo.ModelSim.days_in_month,
                        SW_Runs[site].RunIn.SkyRunIn.cloudcov,
                        SW_Runs[site].RunIn.SkyRunIn.windspeed,
                        SW_Runs[site].RunIn.SkyRunIn.r_humidity
                    );
                }
            }
        }
#endif

        for (site = 0; site < nActiveSites; site++) {
#if !defined(SWNETCDF)
            formatLogStage(
                siteLogs[site].logStage, sizeof siteLogs[site].logStage, "input"
            );
#endif

            // finalize daily weather once per year (as read), i.e.,
            // not again if SW_CTL_prepare_simulation() (all years held),
            // spin-up, or an earlier run already did
            finalize_site_year(
                SW_Domain,
                &SW_Runs[site],
                SW_Domain->SW_ConstInfo.ModelSim.year,
                inputYearIdx,
                SW_Domain->SW_ConstInfo.ModelSim.cum_monthdays,
                SW_Domain->SW_ConstInfo.ModelSim.days_in_month,
                &siteLogs[site]
            );
        }

        // Weather of days outside the output period (first and last year)
        fill_weather_blocks(
            sw_template,
            SW_Domain,
            SW_Runs,
            siteLogs,
            tempVals,
            SW_Domain->SW_ConstInfo.ModelSim.year,
            inputYearIdx,
            main_LogInfo
        );
#if defined(SWNETCDF)
        checkJumpToLabel(main_LogInfo->stopRun, handleLogs);
#else
        checkReturn(main_LogInfo->stopRun);
#endif
    }
    fatalError = swFALSE;

    begin_day_const(
        &SW_Domain->SW_ConstInfo.ModelSim,
        &SW_Domain->SW_ConstInfo.OutRun,
        SW_Domain->startyr,
        SW_Domain->startstart
    );

#if defined(SWNETCDF)
handleLogs:
#endif

#if defined(SWMPI)
    // Collective: processes wait here for the slowest one
    if (doIOPlusTiming) {
        set_walltime(&tsr, &ok_tsr);
    }
#endif
    SW_F_check_site_logs(fatalError, SW_Domain, siteLogs, main_LogInfo);
#if defined(SWMPI)
    if (doIOPlusTiming) {
        SW_WT_TimeRun(tsr, ok_tsr, TIME_WAIT, SW_WallTime);
    }
#endif

#if !defined(SWNETCDF)
    (void) doIOPlusTiming;
    (void) sw_template;
    (void) tempVals;
    (void) main_LogInfo;
    (void) SW_WallTime;
#endif
}

/**
@brief Attempt to output values if necessary (SWNETCDF mode only)

@param[in] forceOutput A flag specifying if output should be forced due to it
    being the last simulated day (end of simulation or requested stop)
@param[in] tempShortVals An allocated space to store temporary packed output
variables of type short
@param[in] tempIntVals An allocated space to store temporary packed output
variables of type int
@param[in] sw_template Template SW_RUN for the function to use as a
reference for local versions of SW_RUN
@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
temporal/spatial information for a set of simulation runs
@param[in] nActiveSites Number of active sites to initialize log
information for
@param[out] SW_WallTime Struct of type SW_WALLTIME that holds timing
information for the program run
@param[out] main_LogInfo Holds information on warnings and errors
*/
static void finalize_sites_day(
    Bool forceOutput,
    const short *tempShortVals,
    const int *tempIntVals,
    SW_RUN *sw_template,
    SW_DOMAIN *SW_Domain,
    SW_WALLTIME *SW_WallTime,
    LOG_INFO *main_LogInfo
) {
    const TimeInt *doy = &SW_Domain->SW_ConstInfo.ModelSim.doy;
    const TimeInt lastDoy = SW_Domain->SW_ConstInfo.ModelSim.lastdoy;

#if defined(SWNETCDF)
    const Bool inSpinup = SW_Domain->SW_ConstInfo.ModelSim.inSpinup;

    const TimeInt input_n_years = 1;
    const Bool displayNYears = swFALSE;
    const Bool startupPrint = swFALSE;
    const Bool finalYear = swFALSE;
    const Bool finalSpinupYear =
        (Bool) (inSpinup && SW_Domain->SW_ConstInfo.ModelSim.yearIdxSpinSim ==
                                (int) SW_Domain->SW_SpinUp.duration - 1);
    const Bool doOutput = SW_Domain->SW_ConstInfo.ModelSim.doOutput;

    const TimeInt nYears =
        (finalSpinupYear) ? SW_Domain->SW_SpinUp.duration : 1;

    WallTimeSpec tsr;
    Bool ok_tsr = swFALSE;

    Bool forceWriteOut = (Bool) (forceOutput || main_LogInfo->stopRun);

    if (!inSpinup && doOutput) {
        formatLogStage(
            main_LogInfo->logStage, sizeof main_LogInfo->logStage, "output"
        );

        set_walltime(&tsr, &ok_tsr);
        SW_NCOUT_write_output(
            &SW_Domain->OutDom,
            sw_template->OutRun->p_OUT,
            sw_template->SW_PathOutputs->numOutFiles,
            SW_Domain->nSitesInSubDom,
            SW_Domain->nActiveSuidsProc,
            SW_Domain->domStartIndex[eSW_InDomain],
            SW_Domain->domCounts[eSW_InDomain],
            tempShortVals,
            tempIntVals,
            sw_template->SW_PathOutputs->openOutFileIDs,
            sw_template->SW_PathOutputs->ncOutFiles,
            sw_template->SW_PathOutputs->ncOutVarIDs,
            SW_Domain->isSimDomDiscrete,
            forceWriteOut,
            SW_Domain->SW_ConstInfo.OutRun.writeit,
            SW_Domain->SW_ConstInfo.OutRun.irow_OUT,
            sw_template->SW_PathOutputs->outTimeSizes,
            sw_template->SW_PathOutputs->outTimeChunks,
            main_LogInfo
        );
        SW_WT_TimeRun(tsr, ok_tsr, TIME_IO_OUT, SW_WallTime);
    }
#endif

    if (*doy == lastDoy) {
#if !defined(STEPWAT)
        SW_Domain->SW_ConstInfo.ModelSim.inputYearIdx++;
#endif

#if defined(SWNETCDF)
        SW_Domain->SW_ConstInfo.ModelSim.inputYearIdx %= input_n_years;
#endif
    }

    SW_Domain->SW_ConstInfo.ModelSim.doy++;

#if defined(SWNETCDF)
    if (*doy == lastDoy + 1) {
        display_yearly_progress(
            SW_Domain->rank,
            main_LogInfo->printProgressMsg,
            nYears,
            startupPrint,
            inSpinup,
            finalYear,
            displayNYears,
            finalSpinupYear
        );
    }
#else
    (void) forceOutput;
    (void) tempShortVals;
    (void) tempIntVals;
    (void) sw_template;
    (void) SW_Domain;
    (void) main_LogInfo;
    (void) SW_WallTime;
#endif
}

/* =================================================== */
/*             Global Function Definitions             */
/* --------------------------------------------------- */

/**
@brief Handle a signal provided by the OS to stop the program;
the currently supported signals are terminations (SIGTERM),
interrupts (SIGINT, commonly CTRL+C on the keyboard), and SIGUSR1
(forwarded by `mpirun` to all processes)

The handler only records the request (see SW_CTL_stop_requested());
main() installs it at the start of the program, so that a signal during
setup does not end the program while it writes files.

@param[in] signal Numerical value of the signal that was received
(currently not used)
*/
void SW_CTL_handle_interrupt(int signal) {
    (void) signal; /* Silence compiler */
    runSims = 0;
}

/**
@brief Determine if the program was asked to stop
(see SW_CTL_handle_interrupt())

With SWMPI, all processes must call this function at the same point, and
all receive the same answer, i.e., true if any process was asked to stop.
A request is never withdrawn: a later call returns true as well.

@return swTRUE if the program should stop
*/
Bool SW_CTL_stop_requested(void) {
    int stop = (runSims) ? 0 : 1;

#if defined(SWMPI)
    int anyStop = 0;

    SW_MPI_Allreduce(&stop, &anyStop, 1, MPI_INT, MPI_MAX, MPI_COMM_WORLD);
    stop = anyStop;
#endif

    return (Bool) (stop != 0);
}

/**
@brief Calls 'SW_CTL_run_current_day' for each day in
the simulation start/end dates

The caller must check afterwards if too many sites failed, see
SW_F_check_fatal_log(). That check is not part of this function because it is
collective (with SWMPI), i.e., it includes the time to wait for other processes.

@param[in] sw_template Template SW_RUN for the function to use as a
reference for local versions of SW_RUN
@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
temporal/spatial information for a set of simulation runs
@param[in,out] SW_Runs A list of SW_RUN instances of size "nActiveSites" that
will be used for holding all information for the simulation
@param[in] siteLogs A list of LOG_INFO instances of size "nActiveSites" that
will be used to store site log information through all daily runs
@param[in] initYear A flag specifying if it is the first day of the
program run and we need to read and/or setup weather
@param[out] main_LogInfo Holds information on warnings and errors
*/
void SW_CTL_sim_sites(
    SW_RUN *sw_template,
    SW_DOMAIN *SW_Domain,
    SW_RUN *SW_Runs,
    Bool initYear,
    LOG_INFO *siteLogs,
    LOG_INFO *main_LogInfo
) {
#ifdef SWDEBUG
    int debug = 0;
#endif

    size_t nActiveSites = SW_Domain->nActiveSuidsProc;

    size_t site;
    TimeInt doy = SW_Domain->SW_ConstInfo.ModelSim.doy;
    TimeInt firstDoy = SW_Domain->SW_ConstInfo.ModelSim.firstdoy;
    signed char *runStatus = NULL;

#if defined(SWNETCDF)
    const Bool spinup = SW_Domain->SW_SpinUp.spinup;
    signed char *progVals = SW_Domain->netCDFInput.progVals;
    size_t siteIdx;
#else
    (void) sw_template;
#endif

    for (site = 0; site < nActiveSites; site++) {
        formatLogStage(
            main_LogInfo->logStage, sizeof main_LogInfo->logStage, "simulation"
        );

#if defined(SWNETCDF)
        siteIdx = SW_Runs[site].RunInfo.siteIndex;
        runStatus = &progVals[siteIdx];

        if (*runStatus == PRGRSS_FAIL) {
            continue;
        }
#endif

        if (initYear || doy == firstDoy) {
            begin_year_site(&SW_Runs[site], &siteLogs[site]);
            if (siteLogs[site].stopRun) {
                goto countLogs;
            }
        }

#ifdef SWDEBUG
        if (debug) {
            sw_printf("\n'SW_CTL_sim_sites': simulate site = %zu\n", site);
        }
#endif

        SW_CTL_run_current_day(
            &SW_Runs[site], &SW_Domain->OutDom, &siteLogs[site]
        );

    countLogs:
        SW_F_handle_log_counts(&siteLogs[site], runStatus, main_LogInfo);

#if defined(SWNETCDF)
        if (siteLogs[site].stopRun && !spinup) {
            SW_NCOUT_reset_failed_sites(
                SW_Domain, siteIdx, sw_template->OutRun->p_OUT
            );
        }
#endif
    }
}

/**
@brief Run through all daily time steps requested by the user, simulating
every site at once per daily time step

The loop ends early if the program was asked to stop (after the current day,
see SW_CTL_stop_requested()) or on an error; a day that could not be prepared
is not counted as simulated. With SWMPI, all processes must call this function
with the same days.

@param[in] sw_template Template SW_RUN for the function to use as a
reference for local versions of SW_RUN
@param[in] startDay Start day of the simulation
@param[in] endDay End day of the simulation
@param[in] doIOPlusTiming A flag specifying that this function is to perform
I/O and timing operations
@param[in] tempVals An allocated space to store temporary input values
for converting and setting into proper location
@param[in] tempShortVals An allocated space to store temporary packed output
variables of type short
@param[in] tempIntVals An allocated space to store temporary packed output
variables of type int
@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
temporal/spatial information for a set of simulation runs
@param[in,out] SW_Runs A list of SW_RUN instances of size "nActiveSites" that
will be used for holding all information for the simulation
@param[in] siteLogs A list of LOG_INFO instances of size "nActiveSites" that
will be used to store site log information through all daily runs
@param[out] SW_WallTime Struct of type SW_WALLTIME that holds timing
information for the program run
@param[out] stoppedEarly Set to swTRUE if a stop request ended the loop before
`endDay` was simulated, i.e., the requested days are incomplete; swFALSE
otherwise, including if a request arrived during the last day or if an error
ended the loop (may be NULL)
@param[out] main_LogInfo Holds information on warnings and errors
*/
void SW_CTL_run_daily_timesteps(
    SW_RUN *sw_template,
    TimeInt startDay,
    TimeInt endDay,
    Bool doIOPlusTiming,
    double *tempVals,
    short *tempShortVals,
    int *tempIntVals,
    SW_DOMAIN *SW_Domain,
    SW_RUN *SW_Runs,
    LOG_INFO *siteLogs,
    SW_WALLTIME *SW_WallTime,
    Bool *stoppedEarly,
    LOG_INFO *main_LogInfo
) {
#ifdef SWDEBUG
    int debug = 0;
#endif

    TimeInt day;
    Bool initYear = swFALSE;
    Bool stop;

#if defined(SWNETCDF)
    WallTimeSpec tsr;
    Bool ok_tsr = swFALSE;
#endif

    if (!isnull(stoppedEarly)) {
        *stoppedEarly = swFALSE;
    }

    /* A request to stop takes effect only between days, i.e., a day that was
       started is prepared, simulated, and output completely */
    stop = SW_CTL_stop_requested();

    for (day = startDay; day <= endDay && !stop; day++) {
        initYear = (Bool) (day == startDay);
        prepare_next_day(
            sw_template,
            SW_Domain,
            siteLogs,
            tempVals,
            initYear,
            doIOPlusTiming,
            SW_Runs,
            SW_WallTime,
            main_LogInfo
        );
        /* The day was not simulated: don't count it */
        checkReturn(main_LogInfo->stopRun);

#if defined(SWNETCDF)
        if (doIOPlusTiming) {
            set_walltime(&tsr, &ok_tsr);
        }
#endif
        SW_CTL_sim_sites(
            sw_template, SW_Domain, SW_Runs, initYear, siteLogs, main_LogInfo
        );
#if defined(SWNETCDF)
        if (doIOPlusTiming) {
            SW_WT_TimeRun(tsr, ok_tsr, TIME_COMPUTE, SW_WallTime);
        }
#endif

#if defined(SWMPI)
        // Collective: processes wait here for the slowest one
        if (doIOPlusTiming) {
            set_walltime(&tsr, &ok_tsr);
        }
#endif
        SW_F_check_fatal_log(SW_Domain, main_LogInfo);
        stop = SW_CTL_stop_requested();
#if defined(SWMPI)
        if (doIOPlusTiming) {
            SW_WT_TimeRun(tsr, ok_tsr, TIME_WAIT, SW_WallTime);
        }
#endif

#ifdef SWDEBUG
        if (debug) {
            sw_printf(
                "Day (Y-j) %d-%3d completed.\n",
                SW_Domain->SW_ConstInfo.ModelSim.year,
                SW_Domain->SW_ConstInfo.ModelSim.doy
            );
        }
#endif

        finalize_sites_day(
            (Bool) (day == endDay || stop),
            tempShortVals,
            tempIntVals,
            sw_template,
            SW_Domain,
            SW_WallTime,
            main_LogInfo
        );
        checkReturn(main_LogInfo->stopRun);
    }

    /* `day` is the next day: a request during the last day completed it */
    if (!isnull(stoppedEarly)) {
        *stoppedEarly = (Bool) (stop && day <= endDay);
    }
}

/**
@brief Run through simulations in a space-before-time approach, meaning instead
of simulating one site at a time, we simulate one day at a time through all
active sites

@param[in] worldSize Total number of processes that the MPI run has created
@param[in] EchoInits Report inputs/initial values to the user (swTRUE); will
    only report the first site within rank 0
@param[in] sw_template Template SW_RUN for the function to use as a
    reference for local versions of SW_RUN
@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
    temporal/spatial information for a set of simulation runs
@param[out] SW_WallTime Struct of type SW_WALLTIME that holds timing
    information for the program run
@param[out] stoppedEarly Set to swTRUE if a stop request ended the
    simulation before its last requested day (see
    SW_CTL_run_daily_timesteps()); swFALSE otherwise
@param[out] main_LogInfo Holds information on warnings and errors
*/
void SW_CTL_RunSimSet(
    int worldSize,
    Bool EchoInits,
    SW_RUN *sw_template,
    SW_DOMAIN *SW_Domain,
    SW_WALLTIME *SW_WallTime,
    Bool *stoppedEarly,
    LOG_INFO *main_LogInfo
) {
    const Bool alloc = swTRUE;
    const Bool dealloc = swFALSE;

    const size_t nActiveSites = SW_Domain->nActiveSuidsProc;

    SW_SOIL_RUN_INPUTS *newSoils = NULL;
    SW_RUN *siteRuns = NULL;
    LOG_INFO *siteLogs = NULL;
    double *tempVals = NULL;
    int *tempIntVals = NULL;
    short *tempShortVals = NULL;
    Bool copyWeatherHist = swTRUE;

    Bool progRestart = swFALSE;
    Bool validAllocation = swFALSE;

#if defined(SWNETCDF)
    const Bool readCache = swTRUE;
    const char *cacheFileName = SW_Domain->SW_PathInputs.txtInFiles[eNCCache];
    const Bool displayNYearsBeforeSim = swFALSE;
    const Bool displayNYearsAfterSim = swTRUE;
    const Bool finalSpinUpYr = swFALSE;
    const Bool inSpinup = swFALSE;
    const Bool setComp = swTRUE;
    Bool startupPrint;
    Bool freshRun = (Bool) (SW_Domain->startSimDay == 1);
    Bool readFromCacheFile = FileExists(cacheFileName);
    Bool fullFinalYear = swFALSE;
    Bool cacheAtEnd = swFALSE;
    Bool failBeforeSim = swTRUE;
    Bool progError = swFALSE;
    Bool simulatedDays = swFALSE;
    TimeInt yearBeforeSim = 0;
    TimeInt doyBeforeSim = 0;
    TimeInt *year = &SW_Domain->SW_ConstInfo.ModelSim.year;
    TimeInt nYears;
    TimeInt *doy = &SW_Domain->SW_ConstInfo.ModelSim.doy;
    TimeInt *lastDoy = &SW_Domain->SW_ConstInfo.ModelSim.lastdoy;

    copyWeatherHist =
        (Bool) !SW_Domain->netCDFInput.readInVars[eSW_InWeather][0];

    progRestart = (Bool) (readFromCacheFile && !freshRun);
    startupPrint = (Bool) (progRestart || !inSpinup);

#if defined(SWMPI)
    MPI_Barrier(MPI_COMM_WORLD);
#endif
#endif

    *stoppedEarly = swFALSE;

    handle_sim_structs_mem(
        alloc,
        nActiveSites,
        SW_Domain->OutDom.nvar_OUT,
        &siteRuns,
        &siteLogs,
        &validAllocation,
        main_LogInfo
    );
    checkJumpToLabel(main_LogInfo->stopRun, freeMem);

#if defined(SWNETCDF)
    SW_NCIN_handle_temp_inputs(
        alloc, SW_Domain, &tempVals, &newSoils, main_LogInfo
    );
    checkJumpToLabel(main_LogInfo->stopRun, freeMem);

    SW_NCOUT_handle_packed_arrs(
        alloc,
        &SW_Domain->OutDom,
        SW_Domain->SW_ConstInfo.OutRun.nP_OUT,
        &tempShortVals,
        &tempIntVals,
        main_LogInfo
    );
    checkJumpToLabel(main_LogInfo->stopRun, freeMem);
#endif

    init_all_logs(
        nActiveSites, SW_Domain->globDomSuids, main_LogInfo->logfp, siteLogs
    );

    SW_Domain->SW_ConstInfo.ModelSim.progRestarted = progRestart;
    init_all_runs(
        copyWeatherHist,
        EchoInits,
        nActiveSites,
        tempVals,
        SW_Domain,
        sw_template,
        siteRuns,
        newSoils,
        siteLogs,
        main_LogInfo
    );
    checkJumpToLabel(main_LogInfo->stopRun, freeMem);

#if defined(SWNETCDF)
    if (progRestart) {
        SW_NCIN_handle_cache_vals(
            readCache, SW_Domain, sw_template, siteRuns, siteLogs, main_LogInfo
        );
        checkJumpToLabel(main_LogInfo->stopRun, freeMem);
    }

    // First output time step and file (fresh or continued simulation)
    SW_NCOUT_init_write_positions(SW_Domain);
    failBeforeSim = swFALSE;
#endif

    if (main_LogInfo->printProgressMsg) {
        report_sim_start(SW_Domain, worldSize);
    }

#if defined(SWNETCDF)
    if (progRestart && main_LogInfo->printProgressMsg) {
        report_cache_restart(SW_Domain, cacheFileName, *year, *doy);
    }

    nYears = *year - SW_Domain->startyr;
    display_yearly_progress(
        SW_Domain->rank,
        main_LogInfo->printProgressMsg,
        nYears,
        startupPrint,
        inSpinup,
        fullFinalYear,
        displayNYearsBeforeSim,
        finalSpinUpYr
    );

    /* Each simulated day advances the date (see finalize_sites_day()) */
    yearBeforeSim = *year;
    doyBeforeSim = *doy;
#endif

    SW_CTL_run_daily_timesteps(
        sw_template,
        SW_Domain->startSimDay,
        SW_Domain->endSimDay,
        DO_IO_TIMING,
        tempVals,
        tempShortVals,
        tempIntVals,
        SW_Domain,
        siteRuns,
        siteLogs,
        SW_WallTime,
        stoppedEarly,
        main_LogInfo
    );

#if defined(SWNETCDF)
    simulatedDays = (Bool) (*year != yearBeforeSim || *doy != doyBeforeSim);
#endif

freeMem:
    if (validAllocation) {
        SW_F_report_logs(siteLogs, nActiveSites);
    }

#if defined(SWNETCDF)
    nYears = *year - SW_Domain->startyr + 1;

    formatLogStage(
        main_LogInfo->logStage, sizeof main_LogInfo->logStage, "wrapup"
    );

    // Don't include partial last year
    fullFinalYear = (Bool) (*doy == *lastDoy + 1);
    nYears -= (!fullFinalYear) ? 1 : 0;
    startupPrint = swFALSE;
    display_yearly_progress(
        SW_Domain->rank,
        main_LogInfo->printProgressMsg,
        nYears,
        startupPrint,
        inSpinup,
        fullFinalYear,
        displayNYearsAfterSim,
        finalSpinUpYr
    );

    /* A program-level error leaves the progress file as it was at the start
       of the run (all processes agree), so that the next run simulates again
       the sites that failed in this run (e.g., due to temporarily unavailable
       inputs). An error during the simulation leaves the cache file unchanged:
       the cached state and the output of the last day(s) may be incomplete,
       and the next run simulates again from the unchanged cache. An error
       before the simulation (`failBeforeSim`, implies `progError`) keeps the
       cache file of a restart and removes that of a fresh run (no day
       simulated before), see SW_NCIN_write_cache() */
#if defined(SWMPI)
    progError = SW_MPI_setup_fail(main_LogInfo->stopRun, MPI_COMM_WORLD);
#else
    progError = main_LogInfo->stopRun;
#endif

    if (!progError || failBeforeSim) {
        cacheAtEnd = (Bool) ((
            *year != SW_Domain->endyr || !fullFinalYear ||
            SW_Domain->OutDom.netCDFOutput.enableExpSimTime
        ));
        if (validAllocation) {
            SW_NCIN_write_cache(
                SW_Domain,
                sw_template,
                siteRuns,
                siteLogs,
                cacheAtEnd,
                failBeforeSim,
                simulatedDays,
                main_LogInfo
            );
        }

        if (!progError) {
            SW_NCIN_update_progress_status(SW_Domain, setComp, main_LogInfo);
        }
    }

    SW_NCIN_handle_temp_inputs(
        dealloc, SW_Domain, &tempVals, &newSoils, main_LogInfo
    );

    SW_NCOUT_handle_packed_arrs(
        dealloc,
        &SW_Domain->OutDom,
        SW_Domain->SW_ConstInfo.OutRun.nP_OUT,
        &tempShortVals,
        &tempIntVals,
        main_LogInfo
    );
#endif

    handle_sim_structs_mem(
        dealloc,
        nActiveSites,
        SW_Domain->OutDom.nvar_OUT,
        &siteRuns,
        &siteLogs,
        &validAllocation, // not used in deallocation
        main_LogInfo
    );
}

/**
@brief Initialize all possible pointers to NULL incase of an unexpected
program exit

@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
    temporal/spatial information for a set of simulation runs
@param[in,out] sw Comprehensive struct of type SW_RUN containing
    all information in the simulation
*/
void SW_CTL_init_ptrs(SW_DOMAIN *SW_Domain, SW_RUN *sw) {
    // Initialize pointers to structs held within SW_DOMAIN
    sw->WeatherIn = &SW_Domain->SW_ConstInfo.WeatherIn;
    sw->CarbonIn = &SW_Domain->SW_ConstInfo.CarbonIn;
    sw->VegProdIn = &SW_Domain->SW_ConstInfo.VegProdIn;
    sw->ModelIn = &SW_Domain->SW_ConstInfo.ModelIn;
    sw->SoilWatIn = &SW_Domain->SW_ConstInfo.SoilWatIn;
    sw->SiteIn = &SW_Domain->SW_ConstInfo.SiteIn;
    sw->ModelSim = &SW_Domain->SW_ConstInfo.ModelSim;
    sw->OutRun = &SW_Domain->SW_ConstInfo.OutRun;
    sw->SW_PathOutputs = &SW_Domain->SW_ConstInfo.SW_PathOutputs;

    // Initialize pointers within substructs
    SW_WTH_init_ptrs(&sw->RunIn.weathRunAllHist);
    SW_MKV_init_ptrs(&sw->MarkovIn);
    SW_VPD_init_ptrs(&sw->VegProdSim);
    SW_VES_init_ptrs(&sw->VegEstabIn, sw->ves_p_accu, sw->ves_p_oagg);
    SW_OUT_init_ptrs(sw->OutRun, sw->SW_PathOutputs);
    SW_SWC_init_ptrs(sw->SoilWatIn, &sw->SoilWatSim);
    SW_CBN_init_ptrs(sw->CarbonIn);
}

/**
@brief Construct, setup, and obtain inputs for SW_DOMAIN

@param[in] rank Process number known to MPI for the current process (aka rank)
@param[in] worldSize Total number of processes that the MPI run has created
(only relevant with SWMPI enabled)
@param[in] renameDomainTemp Specifies if the created domain netCDF file
will automatically be renamed
@param[in] runSimDayLen The number of days the simulations are to be run for
@param[out] SW_Domain Struct of type SW_DOMAIN holding constant
    temporal/spatial information for a set of simulation runs
@param[out] LogInfo Holds information on warnings and errors
*/
void SW_CTL_setup_domain(
    int rank,
    int worldSize,
    Bool renameDomainTemp,
    TimeInt runSimDayLen,
    SW_DOMAIN *SW_Domain,
    LOG_INFO *LogInfo
) {
#if defined(SWNETCDF)
    /* Combine both prog vars into one in this case */
    const int nUniqueDomVars = 2;
    const Bool openInPar = swFALSE;
    const int openMode = NC_NOWRITE;

    Bool domProgFileExists[vNCNumDomFiles] = {swFALSE};
    char ***ncInFiles = &SW_Domain->SW_PathInputs.ncInFiles[eSW_InDomain];
    int file;
#endif

    SW_F_construct(&SW_Domain->SW_PathInputs);

    SW_F_read(rank, &SW_Domain->SW_PathInputs, LogInfo);
    checkReturn(LogInfo->stopRun);

    SW_DOM_read(SW_Domain, LogInfo);
    checkReturn(LogInfo->stopRun);

    SW_DOM_construct(SW_Domain->SW_SpinUp.rng_seed, SW_Domain);

    SW_DOM_calc_nSUIDs(SW_Domain);

    SW_Domain->rank = rank;

#if defined(SWNETCDF)
    SW_NC_read(SW_Domain, LogInfo);
    checkReturn(LogInfo->stopRun);

    domProgFileExists[vNCdom] = FileExists((*ncInFiles)[vNCdom]);
    domProgFileExists[vNCprogStatus] = FileExists((*ncInFiles)[vNCprogStatus]);

    SW_NCIN_create_units_converters(&SW_Domain->netCDFInput, LogInfo);
    checkReturn(LogInfo->stopRun);

    // Create domain template if it does not exist (and exit)
    char *fnameDomainTemplateNC;

    fnameDomainTemplateNC =
        (renameDomainTemp) ?
            SW_Domain->SW_PathInputs.ncInFiles[eSW_InDomain][vNCdom] :
            NULL;

    for (file = 0; file < nUniqueDomVars; file++) {
        if (SW_Domain->rank == ROOT_PROC) {
            if (!domProgFileExists[file]) {
                switch (file) {
                case vNCdom:
                    SW_NCIN_create_domain_template(
                        SW_Domain, fnameDomainTemplateNC, LogInfo
                    );

                    if (!LogInfo->stopRun && !renameDomainTemp) {
                        LogError(
                            LogInfo,
                            LOGERROR,
                            "Domain netCDF template has been created. "
                            "Please modify it and rename it to "
                            "'domain.nc' when done and try again. "
                            "The template path is: %s",
                            DOMAIN_TEMP
                        );
                    }

                    if (!LogInfo->stopRun) {
                        /* The new domain file is complete and closed: open
                           it as an existing one (the progress file needs the
                           domain values) */
                        SW_NCIN_open_dom_temp(SW_Domain, LogInfo);
                    }
                    break;
                case vNCprogStatus:
                    SW_DOM_CreateProgress(SW_Domain, LogInfo);
                    break;
                default:
                    LogError(
                        LogInfo,
                        LOGERROR,
                        "Programmer: Unkown file when setting up domain."
                    );
                    break;
                }
            } else if (file == vNCdom) {
                SW_NCIN_open_dom_temp(SW_Domain, LogInfo);
                if (LogInfo->stopRun) {
                    goto checkLoop;
                }

                SW_NCIN_check_domain_dims(SW_Domain, LogInfo);
            } else {
                /* The progress file exists: add the progress variable if it
                   is missing (e.g., if the progress file is the domain file)
                   or check the file */
                SW_DOM_CreateProgress(SW_Domain, LogInfo);
            }
        }

    checkLoop:
        checkReturn(LogInfo->stopRun);
    }

    // Open necessary netCDF input files and check for consistency with
    // domain
    SW_NCIN_open_dom_prog_files(
        rank, &SW_Domain->netCDFInput, &SW_Domain->SW_PathInputs, LogInfo
    );
    checkReturn(LogInfo->stopRun);

    if (rank == ROOT_PROC) {
        SW_NC_check(
            SW_Domain,
            &SW_Domain->SW_PathInputs.ncDomFileIDs[vNCdom],
            SW_Domain->SW_PathInputs.ncInFiles[eSW_InDomain][vNCdom],
            openInPar,
            openMode,
            LogInfo
        );
    }
    checkReturn(LogInfo->stopRun);
#else
    (void) renameDomainTemp;
#endif

    SW_DOM_SimSet(worldSize, runSimDayLen, SW_Domain, LogInfo);
}

/**
@brief Setup and construct model (independent of inputs)

@param[in,out] sw Comprehensive struct of type SW_RUN containing all
    information in the simulation
@param[in] zeroOutInfo Specifies if SW_OUT_RUN should be zeroed-out
@param[out] LogInfo Holds information on warnings and errors
*/
void SW_CTL_setup_model(SW_RUN *sw, Bool zeroOutInfo, LOG_INFO *LogInfo) {
    SW_MDL_construct(sw->ModelSim);
    SW_WTH_construct(
        sw->WeatherIn, &sw->WeatherSim, sw->weath_p_accu, sw->weath_p_oagg
    );

    // delay SW_MKV_construct() until we know from inputs whether we need it
    // SW_SKY_construct() not need
    SW_SIT_construct(sw->SiteIn, &sw->SiteSim, &sw->RunIn.SiteRunIn.n_layers);
    SW_SOIL_construct(&sw->RunIn.SoilRunIn);
    SW_VES_construct(
        &sw->VegEstabIn, &sw->VegEstabSim, sw->ves_p_oagg, sw->ves_p_accu
    );
    SW_VPD_construct(
        sw->VegProdIn, &sw->RunIn.VegProdRunIn, sw->vp_p_oagg, sw->vp_p_accu
    );
    // SW_FLW_construct() not needed
    SW_OUT_construct(zeroOutInfo, sw->SW_PathOutputs, sw->OutRun);
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }
    SW_SWC_construct(
        sw->SoilWatIn, &sw->SoilWatSim, sw->sw_p_accu, sw->sw_p_oagg
    );
    SW_CBN_construct(sw->CarbonIn);
}

/**
@brief Free allocated memory for an SW_RUN instance

@param full_reset
    * If `FALSE`, de-allocate memory for `SOILWAT2` variables, but
        * do not reset output arrays `p_OUT` and `p_OUTsd` which are used under
          `SW_OUTARRAY` to pass output in-memory to `rSOILWAT2` and to
          `STEPWAT2`
    * if `TRUE`, de-allocate all memory including output arrays.
@param[in] nOutVars Array holding the number of output variables we write
out for each output key
@param[in,out] sw Comprehensive structure holding all information
    dealt with in SOILWAT2
*/
void SW_CTL_clear_model(Bool full_reset, IntUS nOutVars[], SW_RUN *sw) {

    SW_OUT_deconstruct(full_reset, nOutVars, sw);

    SW_MDL_deconstruct();
    SW_WTH_deconstruct(&sw->RunIn.weathRunAllHist);
    SW_MKV_deconstruct(&sw->MarkovIn);
    // SW_SKY_INPUTS_deconstruct() not needed
    // SW_SIT_deconstruct() not needed
    SW_VES_deconstruct(sw->VegEstabIn.count, sw->ves_p_accu, sw->ves_p_oagg);
    SW_VPD_deconstruct(&sw->VegProdSim);
    // SW_FLW_deconstruct() not needed
    SW_SWC_deconstruct(sw->SoilWatIn, &sw->SoilWatSim);
    SW_CBN_deconstruct(sw->CarbonIn);
}

/**
@brief Initialize simulation run (based on user inputs)

Call SW_CTL_prepare_simulation() afterwards (for all sites), before the
spin-up and the simulation.

Note: Time will only be set up correctly while carrying out a simulation year,
i.e., after calling begin_year()

@param[in,out] sw Comprehensive structure holding all information
    dealt with in SOILWAT2
@param[out] siteLog Site-specific instance of LOG_INFO
@param[out] main_LogInfo The main LOG_INFO instance for the program
*/
void SW_CTL_init_run(SW_RUN *sw, LOG_INFO *siteLog, LOG_INFO *main_LogInfo) {
    TimeInt n_years = sw->ModelIn->endyr - sw->ModelIn->startyr + 1;

    // SW_F_init_run() not needed
    SW_MDL_init_run(sw->ModelSim, sw->ModelIn->startyr);
    sw->ModelSim->simPrepared = swFALSE; // see SW_CTL_prepare_simulation()
    SW_WTH_init_run(sw->WeatherIn, &sw->WeatherSim);
    // SW_MKV_init_run() not needed
    SW_PET_init_run(&sw->AtmDemSim);

    // SW_SKY_init_run() must be called after `SW_PET_init_run()`
    SW_SKY_init_run(
        &sw->RunIn.SkyRunIn,
        sw->WeatherIn,
        &sw->RunIn.ModelRunIn,
        sw->ModelIn->startyr,
        &sw->AtmDemSim,
        siteLog
    );
    // False positive, incorrect path of execution is assumed by Clang Tidy
    // NOLINTNEXTLINE(clang-analyzer-core.NullDereference)
    if (siteLog->stopRun) {
        return; // Exit function prematurely due to error
    }

    SW_SIT_init_run(
        sw->VegProdIn,
        &sw->VegProdSim,
        sw->SiteIn,
        &sw->RunIn.SiteRunIn,
        &sw->SiteSim,
        &sw->RunIn.SoilRunIn,
        sw->RunIn.SiteRunIn.n_layers,
        siteLog
    );
    if (siteLog->stopRun) {
        return; // Exit function prematurely due to error
    }

    // SW_VES_init_run() must be called after `SW_SIT_init_run()`
    SW_VES_init_run(
        &sw->VegEstabIn.parms,
        &sw->RunIn.SoilRunIn,
        &sw->SiteSim,
        sw->VegEstabIn.count,
        siteLog
    );
    if (siteLog->stopRun) {
        return; // Exit function prematurely due to error
    }

    /*
        Note: `SW_VPD_init_run_calc()` is called by
        `SW_CTL_prepare_simulation()` because `veg_method 1` needs the weather
        of all years
    */
    SW_VPD_init_run_mem(
        sw->VegProdIn->veg_method,
        sw->SiteIn->methodMaxDepthSoilTemperature,
        n_years,
        sw->ModelIn->SW_SpinUp.duration,
        &sw->VegProdSim,
        main_LogInfo
    );
    if (main_LogInfo->stopRun) {
        return;
    }

    SW_FLW_init_run(&sw->SoilWatSim);
    SW_ST_init_run(&sw->StRegSimVals);
    // SW_OUT_init_run() handled separately so that SW_CTL_init_run() can be
    //   useful for unit tests, rSOILWAT2, and STEPWAT2 applications
    SW_SWC_init_run(
        &sw->SoilWatSim,
        &sw->SiteSim,
        &sw->WeatherSim.temp_snow,
        &sw->WeatherSim.snow_age,
        sw->RunIn.SiteRunIn.n_layers
    );
    SW_CBN_init_run(
        &sw->VegProdIn->veg,
        &sw->VegProdSim.veg,
        sw->CarbonIn,
        sw->ModelIn->startyr,
        sw->ModelIn->endyr,
        siteLog
    );
}

/**
@brief Calls 'SW_SWC_water_flow' for current day.

@param[in,out] sw Comprehensive struct of type SW_RUN containing
  all information in the simulation
@param[in,out] OutDom Struct of type SW_OUT_DOM that holds output
    information that do not change throughout simulation runs
@param[out] LogInfo Holds information on warnings and errors
*/
void SW_CTL_run_current_day(SW_RUN *sw, SW_OUT_DOM *OutDom, LOG_INFO *LogInfo) {
    /*=======================================================*/
#ifdef SWDEBUG
    int debug = 0;
#endif

#ifdef SWDEBUG
    if (debug) {
        sw_printf("\n'SW_CTL_run_current_day': begin year\n");
    }
#endif

    updateLogDate(LogInfo, sw->ModelSim->year, sw->ModelSim->doy);

    begin_day_site(sw, LogInfo);
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }
#ifdef SWDEBUG
    if (debug) {
        sw_printf("simulate water ... ");
    }
#endif
    SW_SWC_water_flow(sw, LogInfo);
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }

    // Only run this function if SWA output is asked for
    if (sw->VegProdIn->use_SWA) {
        calculate_repartitioned_soilwater(
            &sw->SoilWatSim,
            sw->SiteSim.swcBulk_atSWPcrit,
            &sw->VegProdSim,
            &sw->RunIn.VegProdRunIn.veg,
            sw->RunIn.SiteRunIn.n_layers
        );
    }

    if (sw->VegEstabIn.use) {
        SW_VES_checkestab(
            &sw->VegEstabIn.parms,
            &sw->VegEstabSim.parms,
            sw->WeatherSim.temp_avg,
            sw->SoilWatSim.swcBulk,
            sw->ModelSim->doy,
            sw->ModelSim->firstdoy,
            sw->VegEstabIn.count
        );
    }

    LogInfo->hasLogDate = swFALSE;

#ifdef SWDEBUG
    if (debug) {
        sw_printf("ending day ... ");
    }
#endif

    end_day(sw, OutDom, LogInfo);

#ifdef SWDEBUG
    if (debug) {
        sw_printf("'SW_CTL_run_current_day': completed.\n");
    }
#endif
}

/**
@brief Run a spin-up

  Calls 'SW_CTL_run_daily_timesteps' over an array of simulated years
          as specified by the given spinup scope and duration which
          then calls 'SW_SWC_water_flow' for each day.

  No output is produced during the spin-up; state variables including
  soil moisture and soil temperature are updated and handed off to the
  simulation run.

  The spin-up years are drawn by SW_CTL_prepare_simulation(), which must be
  called before this function (see \ref SW_SPINUP.years).
  A spin-up duration of 0 returns immediately (no spin-up).

  Stop signals and restarts (nc and mpi mode): a stop request
  (`SIGINT`, `SIGTERM`, `SIGUSR1`) takes effect after the current day (see
  SW_CTL_run_daily_timesteps()); the remaining spin-up years are then skipped
  and the simulation stops before its first day. The cache file, which is
  not written at the end of a run without a simulated day (see
  SW_NCIN_write_cache()), records simulation day 1 as the next day, so
  the next run is a fresh run (\ref SW_DOMAIN.startSimDay is 1) that repeats
  the whole spin-up; the state of the interrupted spin-up in the cache is not
  read. A run whose cache file records a next day later than 1
  (\ref SW_DOMAIN.startSimDay > 1) is a restart and does not call this
  function: its state, including the effect of the spin-up, comes from the
  cache file. A stop during the days before `StartDoy` of the first year
  (the spin-up "bridge", see SW_DOM_calc_firstSimDoy()) is a stop of the
  simulation itself: these days are counted, and the next run continues from
  the cache.
  See also \ref spinup_restarts.

  This function makes use of the template instance of SW_RUN to copy
  text weather information (if text mode) due to the finalization of weather.
  The instance will be modified but important information that is not reset
  upon starting the actual simulation run should be reset after spinup. This
  can be done through SW_DOMAIN since they need to point to the same constant
  information within SW_DOMAIN_CONST.

@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
temporal/spatial information for a set of simulation runs
@param[in] tempVals An allocated space to store temporary input values
for converting and setting into proper location
@param[in] sw_template Template SW_RUN for the function to use as a
reference for local versions of SW_RUN
@param[in,out] sw Comprehensive struct of type SW_RUN containing all
  information in the simulation
@param[out] siteLogs A list of LOG_INFO instances of size n active sites that
will be returned with any warnings/errors that occurred in spinup
@param[out] main_LogInfo Holds information dealing with logfile output
*/
void SW_CTL_run_spinup(
    SW_DOMAIN *SW_Domain,
    double *tempVals,
    SW_RUN *sw_template,
    SW_RUN *sw,
    LOG_INFO *siteLogs,
    LOG_INFO *main_LogInfo
) {
#ifdef SWDEBUG
    int debug = 0;
#endif

    SW_WALLTIME *SW_WallTime = NULL;

#if defined(SWNETCDF)
    const IntU nYears = 0;
    const Bool startupPrint = swTRUE;
    const Bool fullFinalYear = swFALSE;
    const Bool displayNYearsBeforeSim = swFALSE;
    const Bool finalSpinUpYr = swFALSE;
    const Bool inSpinup = swTRUE;
#endif

    short *tempShortVals = NULL;
    int *tempIntVals = NULL;

    const TimeInt duration = SW_Domain->SW_SpinUp.nYears;
    const TimeInt *years = SW_Domain->SW_SpinUp.years;
    TimeInt startDay = 1;
    TimeInt endDay = 0;
    TimeInt prevDoy = SW_Domain->SW_ConstInfo.ModelSim.doy;
#if defined(SWNETCDF)
    IntU prevWeathStartIndex = SW_Domain->SW_PathInputs.weathStartFileIndex;
#endif

    if (duration != SW_Domain->SW_ConstInfo.ModelIn.SW_SpinUp.duration) {
        LogError(
            main_LogInfo,
            LOGERROR,
            "Spin-up years were not drawn for the current spin-up duration: "
            "call SW_CTL_prepare_simulation() with spin-up turned on before "
            "SW_CTL_run_spinup()."
        );
        return; // Exit function prematurely due to error
    }

#if defined(SWNETCDF)
    if (SW_Domain->SW_ConstInfo.ModelSim.doOutput) {
        display_yearly_progress(
            SW_Domain->rank,
            main_LogInfo->printProgressMsg,
            nYears,
            startupPrint,
            inSpinup,
            fullFinalYear,
            displayNYearsBeforeSim,
            finalSpinUpYr
        );
    }
#endif

    TimeInt *cur_yr = &SW_Domain->SW_ConstInfo.ModelSim.year;
    TimeInt yrIdx;

    SW_Domain->SW_ConstInfo.ModelSim.doOutput =
        swFALSE; // turn output temporarily off
    SW_Domain->SW_ConstInfo.ModelSim.inSpinup = swTRUE;

    for (yrIdx = 0; yrIdx < duration; yrIdx++) {
        *cur_yr = years[yrIdx];
        endDay = Time_get_lastdoy_y(*cur_yr);

#ifdef SWDEBUG
        if (debug) {
            sw_printf(
                "'SW_CTL_run_spinup': simulate year = %d | %d\n",
                yrIdx + 1,
                *cur_yr
            );
        }
#endif

#if defined(SWNETCDF)
        SW_Domain->SW_ConstInfo.ModelSim.inputYearIdx = 0;
        SW_Domain->SW_PathInputs.weathStartFileIndex = 0;
        /* Weather files are re-opened only if the file index changes;
           close the files of the previous year because the index was reset */
        SW_NCIN_close_in_files(SW_Domain->SW_PathInputs.openInWeathFileID);
#else
        SW_Domain->SW_ConstInfo.ModelSim.inputYearIdx =
            *cur_yr - SW_Domain->startyr;
#endif

        SW_Domain->SW_ConstInfo.ModelSim.doy = 1;
        SW_Domain->SW_ConstInfo.ModelSim.year = *cur_yr;
        SW_Domain->SW_ConstInfo.ModelSim.lastdoy = endDay;
        SW_Domain->SW_ConstInfo.ModelSim.yearIdx =
            *cur_yr - SW_Domain->SW_ConstInfo.ModelIn.startyr;

        SW_CTL_run_daily_timesteps(
            sw_template,
            startDay,
            endDay,
            NO_IO_TIMING,
            tempVals,
            tempShortVals,
            tempIntVals,
            SW_Domain,
            sw,
            siteLogs,
            SW_WallTime,
            NULL,
            main_LogInfo
        );
        /* Collective with SWMPI: all processes leave if any has an error */
        checkJumpToLabel(main_LogInfo->stopRun, reSet);
    }

reSet: {
    /* Restore start day of simulation; otherwise, day after last spinup
       year (e.g., 366) would be a valid day of a leap start year */
    SW_Domain->SW_ConstInfo.ModelSim.doy = prevDoy;
    SW_Domain->SW_ConstInfo.ModelSim.year = SW_Domain->startyr;
    SW_Domain->SW_ConstInfo.ModelSim.yearIdx = 0;
    SW_Domain->SW_ConstInfo.ModelSim.inputYearIdx = 0;

#if defined(SWNETCDF)
    SW_Domain->SW_PathInputs.weathStartFileIndex = prevWeathStartIndex;
    /* Close the weather files of the last spin-up year (see above) */
    SW_NCIN_close_in_files(SW_Domain->SW_PathInputs.openInWeathFileID);
#endif

    SW_Domain->SW_ConstInfo.ModelSim.inSpinup = swFALSE;
    SW_Domain->SW_ConstInfo.ModelSim.doOutput = swTRUE;
    /* Note: don't reset SW_Domain->SW_ConstInfo.ModelSim.yearIdxSpinSim which
    is a continuous index across spinup and simulation years) */
}
}

/**
@brief Reads inputs from disk and makes a print statement if there is an error
        in doing so.

@param[in,out] sw Comprehensive struct of type SW_RUN containing
all information in the simulation
@param[in,out] SW_Domain Struct of type SW_DOMAIN holding constant
temporal/spatial information for a set of simulation runs
@param[out] hasConsistentSoilLayerDepths Holds the specification if the
input soil layers have the same depth throughout all inputs (only used
when dealing with nc inputs)
@param[out] LogInfo Holds information on warnings and errors
*/
void SW_CTL_read_inputs_from_disk(
    SW_RUN *sw,
    SW_DOMAIN *SW_Domain,
    Bool *hasConsistentSoilLayerDepths,
    LOG_INFO *LogInfo
) {
    SW_PATH_INPUTS *SW_PathInputs = &SW_Domain->SW_PathInputs;
#ifdef SWDEBUG
    int debug = 0;
#endif

    Bool readTextInputs = swTRUE;
    Bool readNCMKVInputs = swFALSE;

#if defined(SWNETCDF)
    readTextInputs =
        (Bool) !SW_Domain->netCDFInput.readInVars[eSW_InWeather][0];
    readNCMKVInputs = SW_Domain->netCDFInput.readInVars[eSW_InMarkov][0];
#endif

#ifdef SWDEBUG
    if (debug) {
        sw_printf("'SW_CTL_read_inputs_from_disk': Read input from disk:");
    }
#endif

    SW_MDL_read(&sw->RunIn.ModelRunIn, SW_PathInputs->txtInFiles, LogInfo);
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }
#ifdef SWDEBUG
    if (debug) {
        sw_printf(" > 'model'");
    }
#endif

    SW_WTH_setup(
        sw->WeatherIn,
        SW_PathInputs->txtInFiles,
        SW_PathInputs->txtWeatherPrefix,
        LogInfo
    );
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }

#ifdef SWDEBUG
    if (debug) {
        sw_printf(" > 'weather setup'");
    }
#endif
    SW_SKY_read(SW_PathInputs->txtInFiles, &sw->RunIn.SkyRunIn, LogInfo);
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }
#ifdef SWDEBUG
    if (debug) {
        sw_printf(" > 'climate'");
    }
#endif

    if (sw->WeatherIn->generateWeatherMethod == wgMKV) {
        SW_MKV_setup(
            &sw->MarkovIn,
            sw->WeatherIn->rng_seed,
            sw->WeatherIn->generateWeatherMethod,
            sw->WeatherIn->estWeathGenCoeff,
            readNCMKVInputs,
            SW_PathInputs->txtInFiles,
            LogInfo
        );
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }
#ifdef SWDEBUG
        if (debug) {
            sw_printf(" > 'weather generator'");
        }
#endif
    }

    SW_WTH_read(
        sw->WeatherIn,
        &sw->RunIn.weathRunAllHist,
        &sw->RunIn.SkyRunIn,
        sw->ModelIn,
        sw->RunIn.ModelRunIn.elevation,
        readTextInputs,
        SW_Domain->SW_ConstInfo.ModelSim.cum_monthdays,
        SW_Domain->SW_ConstInfo.ModelSim.days_in_month,
        LogInfo
    );
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }

#ifdef SWDEBUG
    if (debug) {
        sw_printf(" > 'weather read'");
    }
#endif

    SW_VPD_read(
        sw->VegProdIn,
        &sw->VegProdSim,
        &sw->RunIn.VegProdRunIn,
        SW_PathInputs->txtInFiles,
        LogInfo
    );
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }
#ifdef SWDEBUG
    if (debug) {
        sw_printf(" > 'veg'");
    }
#endif

    SW_SIT_read(
        sw->SiteIn,
        &sw->RunIn.SiteRunIn,
        SW_PathInputs->txtInFiles,
        sw->CarbonIn,
        hasConsistentSoilLayerDepths,
        LogInfo
    );
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }
#ifdef SWDEBUG
    if (debug) {
        sw_printf(" > 'site'");
    }
#endif

    SW_LYR_read(
        &sw->RunIn.SoilRunIn,
        &sw->RunIn.SiteRunIn.n_layers,
        SW_PathInputs->txtInFiles,
        LogInfo
    );
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }
#ifdef RSWDEBUG
    if (debug) {
        sw_printf(" > 'soils'");
    }
#endif

    SW_SWRC_read(
        &sw->SiteSim,
        sw->RunIn.SiteRunIn.n_layers,
        SW_PathInputs->txtInFiles,
        sw->SiteIn->inputsProvideSWRCp,
        sw->RunIn.SoilRunIn.swrcpMineralSoil,
        sw->SiteIn->swrcpOM,
        LogInfo
    );
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }
#ifdef SWDEBUG
    if (debug) {
        sw_printf(" > 'swrc parameters'");
    }
#endif

    SW_VES_read(
        &sw->VegEstabIn,
        &sw->VegEstabSim,
        sw->ves_p_accu,
        sw->ves_p_oagg,
        SW_PathInputs->txtInFiles,
        SW_PathInputs->SW_ProjDir,
        LogInfo
    );
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }
#ifdef SWDEBUG
    if (debug) {
        sw_printf(" > 'establishment'");
    }
#endif

    SW_OUT_read(
        sw,
        &SW_Domain->OutDom,
        SW_PathInputs->txtInFiles,
        SW_PathInputs->outputPrefix,
        LogInfo
    );
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }
#ifdef SWDEBUG
    if (debug) {
        sw_printf(" > 'ouput'");
    }
#endif

    SW_CBN_setup(
        sw->CarbonIn,
        sw->ModelIn->startyr,
        sw->ModelIn->endyr,
        SW_PathInputs->txtInFiles,
        sw->VegProdIn->vegYear,
        LogInfo
    );
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }
#ifdef SWDEBUG
    if (debug) {
        sw_printf(" > 'CO2'");
    }
#endif

    SW_SWC_read(
        sw->SoilWatIn, sw->ModelIn->endyr, SW_PathInputs->txtInFiles, LogInfo
    );
#ifdef SWDEBUG
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }
    if (debug) {
        sw_printf(" > 'swc'");
    }
    if (debug) {
        sw_printf(" completed.\n");
    }
#endif
}
