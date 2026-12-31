/********************************************************/
/********************************************************/
/*  Application: SOILWAT - soilwater dynamics simulator
 *  Source file: Main.c
 *  Type: main module
 *  Purpose: Contains the main loops and initializations.
 *
 06/24/2013	(rjm)	included "SW_Site.h" and "SW_Weather.h";
 added calls at end of main() to SW_SIT_clear_layers() and
 SW_WTH_clear_runavg_list() to free memory
 */
/********************************************************/
/********************************************************/

/* =================================================== */
/*                INCLUDES / DEFINES                   */
/* --------------------------------------------------- */

/* Declarations of sigaction() (POSIX), not provided by -std=c99 on all
   platforms; 200809L (POSIX.1-2008) is needed for SA_RESTART, which,
   e.g., glibc declares only from that level (or with XSI) on;
   this must precede the first include */
#if !defined(_POSIX_C_SOURCE)
// NOLINTNEXTLINE(bugprone-reserved-identifier,cert-dcl37-c,cert-dcl51-cpp)
#define _POSIX_C_SOURCE 200809L
#endif

#include "include/filefuncs.h"      // for sw_message via SW_MSG_ROOT
#include "include/generic.h"        // for Bool, swFALSE, swTRUE
#include "include/SW_Control.h"     // for SW_CTL_RunSimSet, SW_CTL_clear...
#include "include/SW_datastructs.h" // for LOG_INFO, SW_DOMAIN, SW_RUN
#include "include/SW_Defines.h"     // for ROOT_PROC, SW_EXIT_STOPPED
#include "include/SW_Domain.h"      // for SW_DOM_deconstruct, SW_DOM_ini...
#include "include/SW_Files.h"       // for eFirst
#include "include/SW_Main_lib.h"    // for sw_fail_on_error, sw_init_args
#include "include/SW_Markov.h"      // for SW_MKV_check_wgen_setup
#include "include/SW_Model.h"       // for SW_MDL_get_ModelRun
#include "include/SW_Output.h"      // for SW_OUT_close_files, SW_OUT_cre...
#include "include/Times.h"          // for SW_WT_ReportTime, SW_WT_StartTime
#include <signal.h>                 // for sigaction, SIGINT, SIGTERM, SIGUSR1
#include <stdio.h>                  // for NULL, FILENAME_MAX, size_t, stdout
#include <stdlib.h>                 // for EXIT_SUCCESS
#include <string.h>                 // for memset


#if defined(SWNETCDF)
#include "include/SW_netCDF_Input.h" // for SW_NCIN_check_input_config
#endif

#if defined(SWMPI)
#include "include/SW_MPI.h" // for SW_MPI_setup_fail
#include <mpi.h>            // for MPI_COMM_WORLD
#endif


/* =================================================== */
/*             Local Function Definitions              */
/* --------------------------------------------------- */

/**
@brief Install SW_CTL_handle_interrupt() as handler of SIGINT, SIGTERM,
and SIGUSR1

SIGUSR1 provides a stop request that reaches the SOILWAT2 processes through
Open MPI's `mpirun`, which forwards SIGUSR1 to all processes, whereas it
ends the processes itself (without a cache file) when it receives SIGINT or
SIGTERM.

The handler is installed at the start of the program, so that a signal
during setup does not end the program while it creates files (e.g., an
incomplete output file would make later runs fail); a stop request takes
effect at the next call of SW_CTL_stop_requested().

sigaction() keeps the handler installed after the first signal (e.g., for a
second SIGTERM), unlike signal() with System V semantics, and restarts
system calls that a signal interrupted (`SA_RESTART`).

@param[out] LogInfo Holds information on warnings and errors
*/
static void install_signal_handlers(LOG_INFO *LogInfo) {
    const int stopSignals[] = {SIGINT, SIGTERM, SIGUSR1};
    const int nStopSignals = 3;

    struct sigaction action;
    int sig;

    (void) memset(&action, 0, sizeof action);
    action.sa_handler = SW_CTL_handle_interrupt;
    action.sa_flags = SA_RESTART;
    (void) sigemptyset(&action.sa_mask);

    for (sig = 0; sig < nStopSignals; sig++) {
        if (sigaction(stopSignals[sig], &action, NULL) != 0) {
            LogError(
                LogInfo,
                LOGWARN,
                "Could not install the handler of signal %d: "
                "this signal will end the program at once.",
                stopSignals[sig]
            );
        }
    }
}

/* =================================================== */
/*             Global Function Definitions             */
/* --------------------------------------------------- */

/************  Main() ************************/
int main(int argc, char **argv) {
    /* =================================================== */
    SW_WALLTIME SW_WallTime;
    SW_RUN sw_template;
    SW_DOMAIN SW_Domain;
    LOG_INFO LogInfo;
    Bool EchoInits = swFALSE;
    Bool renameDomainTemplateNC = swFALSE;
    Bool prepareFiles = swFALSE;
    Bool endQuietly = swFALSE;
    Bool stopInSetup = swFALSE;
    Bool stoppedEarly = swFALSE;
    TimeInt runSimDayLen = 0;

    int rank = 0;
    int size = 1;

    // Start overall wall time
    SW_WT_StartTime(&SW_WallTime);

#if defined(SWMPI)
    SW_MPI_initialize(&argc, &argv, &rank, &size);
#endif

    // Initialize logs and pointer objects
    sw_init_logs(stdout, &LogInfo);
    formatLogStage(LogInfo.logStage, sizeof LogInfo.logStage, "setup");

    /* After MPI_Init(), which may install handlers of its own;
       a stop request during setup is honored between steps that create
       files (SW_CTL_stop_requested(), with SWMPI at the same point by all
       processes) or, at the latest, before the first simulated day */
    install_signal_handlers(&LogInfo);

    SW_DOM_init_ptrs(&SW_Domain);
    SW_CTL_init_ptrs(&SW_Domain, &sw_template);

    // Obtain user input from the command line
    sw_init_args(
        argc,
        argv,
        rank,
        &EchoInits,
        &SW_Domain.SW_PathInputs.txtInFiles[eFirst],
        &SW_WallTime.wallTimeLimit,
        &renameDomainTemplateNC,
        &prepareFiles,
        &endQuietly,
        &runSimDayLen,
        &LogInfo
    );
    checkJumpToLabel(endQuietly || LogInfo.stopRun, finishProgram);

    // SOILWAT2: do print progress to console unless user requests quiet
    LogInfo.printProgressMsg = (Bool) (!LogInfo.QuietMode);

    if (LogInfo.printProgressMsg) {
        SW_MSG_ROOT("started.", rank);
        if (rank == ROOT_PROC) {
            sw_print_version();
        }
    }

    // setup and construct domain
    SW_CTL_setup_domain(
        rank, size, renameDomainTemplateNC, runSimDayLen, &SW_Domain, &LogInfo
    );
    checkJumpToLabel(LogInfo.stopRun, finishProgram);

    stopInSetup = SW_CTL_stop_requested();
    if (stopInSetup) {
        goto finishProgram;
    }

    // setup and construct model template (independent of inputs)
    SW_CTL_setup_model(&sw_template, swTRUE, &LogInfo);
    checkJumpToLabel(LogInfo.stopRun, finishProgram);

    SW_MDL_get_ModelRun(sw_template.ModelIn, &SW_Domain, NULL, &LogInfo);
    checkJumpToLabel(LogInfo.stopRun, finishProgram);

    // read user inputs
    SW_CTL_read_inputs_from_disk(
        &sw_template,
        &SW_Domain,
        &SW_Domain.hasConsistentSoilLayerDepths,
        &LogInfo
    );
    checkJumpToLabel(LogInfo.stopRun, finishProgram);

    SW_MKV_check_wgen_setup(&SW_Domain, &LogInfo);
    checkJumpToLabel(LogInfo.stopRun, finishProgram);

#if defined(SWNETCDF)
    SW_NCIN_check_input_config(
        &SW_Domain.netCDFInput,
        SW_Domain.hasConsistentSoilLayerDepths,
        sw_template.SiteIn->inputsProvideSWRCp,
        (Bool) (sw_template.SiteIn->methodEvCo == 0),
        (Bool) (sw_template.SiteIn->methodTrCo == 0),
        &LogInfo
    );
    checkJumpToLabel(LogInfo.stopRun, finishProgram);

    SW_NCIN_precalc_lookups(&SW_Domain, sw_template.WeatherIn, &LogInfo);
    checkJumpToLabel(LogInfo.stopRun, finishProgram);
#endif

    // identify domain-wide soil profile information
    SW_DOM_soilProfile(
        &SW_Domain.netCDFInput,
        &SW_Domain.SW_PathInputs,
        SW_Domain.hasConsistentSoilLayerDepths,
        &SW_Domain.nMaxSoilLayers,
        SW_Domain.depthsAllSoilLayers,
        sw_template.RunIn.SiteRunIn.n_layers,
        sw_template.RunIn.SoilRunIn.depths,
        &LogInfo
    );
    checkJumpToLabel(LogInfo.stopRun, finishProgram);

    sw_setup_prog_data(size, prepareFiles, &sw_template, &SW_Domain, &LogInfo);
    checkJumpToLabel(LogInfo.stopRun, finishProgram);

    stopInSetup = SW_CTL_stop_requested();
    if (stopInSetup) {
        goto finishProgram;
    }

    /* Returns early, without error, on a stop request between files */
    SW_OUT_create_files(sw_template.SW_PathOutputs, &SW_Domain, &LogInfo);
    checkJumpToLabel(LogInfo.stopRun, closeFiles);

    stopInSetup = SW_CTL_stop_requested();
    if (stopInSetup) {
        goto closeFiles;
    }

#if defined(SWNETCDF)
    if (rank == ROOT_PROC) {
        SW_NCIN_create_cache_file(&SW_Domain, &sw_template, &LogInfo);
    }
    checkJumpToLabel(LogInfo.stopRun, closeFiles);
#endif

    if (prepareFiles) {
        if (LogInfo.printProgressMsg) {
            SW_MSG_ROOT("completed simulation preparations.", rank);
        }
        goto closeFiles;
    }

    /* Skip the reading of the inputs of all simulation units; a stop request
       after this point takes effect before the first simulated day */
    stopInSetup = SW_CTL_stop_requested();
    if (stopInSetup) {
        goto closeFiles;
    }

    // run simulations: loop over simulation set
    SW_CTL_RunSimSet(
        size,
        EchoInits,
        &sw_template,
        &SW_Domain,
        &SW_WallTime,
        &stoppedEarly,
        &LogInfo
    );

closeFiles: {
    // finish-up output (not used with rSOILWAT2)
    SW_OUT_close_files(sw_template.SW_PathOutputs, &SW_Domain.OutDom, &LogInfo);
}

finishProgram: {
    formatLogStage(LogInfo.logStage, sizeof LogInfo.logStage, "wrapup");

    // de-allocate all memory
    SW_DOM_deconstruct(&SW_Domain); // Includes closing netCDF files if needed
    SW_CTL_clear_model(swTRUE, SW_Domain.OutDom.nvar_OUT, &sw_template);

    sw_finalize_program(
        rank,
        size,
        SW_Domain.nActiveSuidsProc,
        SW_Domain.nActiveSuidsTot,
        &SW_WallTime,
        endQuietly,
        &LogInfo
    );
    /* Reached only without an error: sw_finalize_program() exits with
       EXIT_FAILURE after an error (with SWMPI, after an error of any process);
       a stop request is known to all processes */
    if (!endQuietly && LogInfo.printProgressMsg) {
        if (stopInSetup) {
            SW_MSG_ROOT("stopped on request before the simulation.", rank);
        } else if (stoppedEarly) {
#if defined(SWNETCDF)
            SW_MSG_ROOT(
                "stopped on request before the end of the simulation; "
                "the next run continues from the cache file.",
                rank
            );
#else
            SW_MSG_ROOT(
                "stopped on request before the end of the simulation; "
                "output is incomplete.",
                rank
            );
#endif
        }
        SW_MSG_ROOT("ended.", rank);
    }
}

    return (stopInSetup || stoppedEarly) ? SW_EXIT_STOPPED : EXIT_SUCCESS;
}

/*********** End of Main() *******************/
