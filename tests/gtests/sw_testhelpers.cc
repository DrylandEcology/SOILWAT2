
#include "tests/gtests/sw_testhelpers.h"
#include "include/generic.h"            // for swFALSE, swTRUE
#include "include/myMemory.h"           // for Str_Dup
#include "include/SW_Carbon.h"          // for SW_CBN_alloc_ppm
#include "include/SW_Control.h"         // for SW_CTL_clear_m...
#include "include/SW_Files.h"           // for eFirst
#include "include/SW_Main_lib.h"        // for sw_print_version
#include "include/SW_Model.h"           // for SW_MDL_get_ModelRun
#include "include/SW_Output.h"          // for SW_OUT_set_out_counts
#include "include/SW_Output_outarray.h" // for SW_OUT_calc_iOUToffset
#include "include/SW_Site.h"    // for encode_str2ptf, encode_str2swrc, set...
#include "include/SW_Weather.h" // for SW_WTH_finalize_all_weather
#include "include/Times.h"      // for Time_get_lastdoy_y
#include <stdio.h>              // for NULL, fprintf, stderr
#include <stdlib.h>             // for exit
#include <string.h>             // for strcpy

#if defined(SWNETCDF)
#include "include/SW_netCDF_General.h"
#include "include/SW_netCDF_Input.h"
#include "include/SW_netCDF_Output.h"
#include <netcdf.h>
#endif


// NOLINTBEGIN(cppcoreguidelines-avoid-non-const-global-variables)
SW_RUN template_SW_Run;
SW_DOMAIN template_SW_Domain;

// NOLINTEND(cppcoreguidelines-avoid-non-const-global-variables)

/**
@brief Creates soil layers based on function arguments (instead of reading
them from an input file as _read_layers() does)

For details, see set_soillayers().

@note
Soil moisture values must be properly initialized before running a
simulation after this function has set soil layers, e.g., SW_SWC_init_run()
*/
void create_test_soillayers(
    unsigned int nlayers,
    SW_VEGPROD_INPUTS *SW_VegProdIn,
    SW_VEGPROD_SIM *SW_VegProdSim,
    SW_SITE_INPUTS *SW_SiteIn,
    SW_SITE_RUN_INPUTS *SW_SiteRunIn,
    SW_SITE_SIM *SW_SiteSim,
    SW_SOIL_RUN_INPUTS *SW_SoilRunIn,
    LOG_INFO *LogInfo
) {

    if (nlayers <= 0 || nlayers > MAX_LAYERS) {
        (void) fprintf(
            stderr,
            "create_test_soillayers(): "
            "requested number of soil layers (n = %d) is not accepted.\n",
            nlayers
        );

        exit(-1);
    }

    double dmax[MAX_LAYERS] = {5,  6,  10, 11, 12, 20,  21, 22, 25,
                               30, 40, 41, 42, 50, 51,  52, 53, 54,
                               55, 60, 70, 80, 90, 110, 150};
    double bulkd[MAX_LAYERS] = {1.430, 1.410, 1.390, 1.390, 1.380, 1.150, 1.130,
                                1.130, 1.430, 1.410, 1.390, 1.390, 1.380, 1.150,
                                1.130, 1.130, 1.430, 1.410, 1.390, 1.390, 1.380,
                                1.150, 1.130, 1.130, 1.400};
    double f_gravel[MAX_LAYERS] = {0.1, 0.1, 0.1, 0.1, 0.2, 0.2, 0.2, 0.2, 0.2,
                                   0.2, 0.2, 0.2, 0.2, 0.2, 0.2, 0.2, 0.2, 0.2,
                                   0.2, 0.2, 0.2, 0.2, 0.2, 0.2, 0.2};
    double evco[MAX_LAYERS] = {0.813, 0.153, 0.034, 0, 0, 0, 0, 0, 0,
                               0,     0,     0,     0, 0, 0, 0, 0, 0,
                               0,     0,     0,     0, 0, 0, 0};
    double trco_grass[MAX_LAYERS] = {0.0158, 0.0155, 0.0314, 0.0314, 0.0314,
                                     0.0624, 0.0624, 0.0624, 0.0155, 0.0155,
                                     0.0314, 0.0314, 0.0314, 0.0624, 0.0624,
                                     0.0624, 0.0155, 0.0155, 0.0314, 0.0314,
                                     0.0314, 0.0624, 0.0624, 0.0624, 0.0625};
    double trco_shrub[MAX_LAYERS] = {0.0413, 0.0294, 0.055,  0.0547, 0.0344,
                                     0.0341, 0.0316, 0.0316, 0.0419, 0.0294,
                                     0.055,  0.0547, 0.0344, 0.0341, 0.0316,
                                     0.0316, 0.0419, 0.0294, 0.0550, 0.0547,
                                     0.0344, 0.0341, 0.0316, 0.0316, 0.0625};
    double trco_tree[MAX_LAYERS] = {0.0158, 0.0155, 0.0314, 0.0314, 0.0314,
                                    0.0624, 0.0624, 0.0624, 0.0155, 0.0155,
                                    0.0314, 0.0314, 0.0314, 0.0624, 0.0624,
                                    0.0624, 0.0155, 0.0155, 0.0314, 0.0314,
                                    0.0314, 0.0624, 0.0624, 0.0624, 0.0625};
    double trco_forb[MAX_LAYERS] = {0.0413, 0.0294, 0.055,  0.0547, 0.0344,
                                    0.0341, 0.0316, 0.0316, 0.0419, 0.0294,
                                    0.055,  0.0547, 0.0344, 0.0341, 0.0316,
                                    0.0316, 0.0419, 0.0294, 0.0550, 0.0547,
                                    0.0344, 0.0341, 0.0316, 0.0316, 0.0625};
    double psand[MAX_LAYERS] = {0.51, 0.44, 0.35, 0.32, 0.31, 0.32, 0.57,
                                0.57, 0.51, 0.44, 0.35, 0.32, 0.31, 0.32,
                                0.57, 0.57, 0.51, 0.44, 0.35, 0.32, 0.31,
                                0.32, 0.57, 0.57, 0.58};
    double pclay[MAX_LAYERS] = {0.15, 0.26, 0.41, 0.45, 0.47, 0.47, 0.28,
                                0.28, 0.15, 0.26, 0.41, 0.45, 0.47, 0.47,
                                0.28, 0.28, 0.15, 0.26, 0.41, 0.45, 0.47,
                                0.47, 0.28, 0.28, 0.29};
    double imperm[MAX_LAYERS] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    double soiltemp[MAX_LAYERS] = {-1, -1, -1, -1, 0, 0, 1, 1, 1, 1, 1, 1, 1,
                                   1,  1,  1,  2,  2, 2, 2, 2, 2, 2, 2, 2};
    double om[MAX_LAYERS] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                             0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};

    LyrIndex const nRegions = 3;
    double regionLowerBounds[3] = {20., 50., 100.};

    set_soillayers(
        SW_VegProdIn,
        SW_VegProdSim,
        SW_SiteIn,
        SW_SiteRunIn,
        SW_SiteSim,
        SW_SoilRunIn,
        nlayers,
        dmax,
        bulkd,
        SW_BULK,
        f_gravel,
        evco,
        trco_tree,
        trco_tree,
        trco_shrub,
        trco_forb,
        trco_grass,
        trco_grass,
        psand,
        pclay,
        imperm,
        soiltemp,
        om,
        nRegions,
        regionLowerBounds,
        &nlayers,
        LogInfo
    );
}

void setup_SW_Site_for_tests(
    SW_SITE_INPUTS *SW_SiteIn,
    SW_SITE_RUN_INPUTS *SW_SiteRunIn,
    SW_SITE_SIM *SW_SiteSim
) {
    LOG_INFO LogInfo;
    // Initialize logs and silence warn/error reporting
    sw_init_logs(NULL, &LogInfo);

    SW_SiteIn->deepdrain = swTRUE;

    SW_SiteIn->SWCMinVal = 100;
    SW_SiteIn->SWCWetVal = 15;
    SW_SiteIn->SWCInitVal = 15;

    SW_SiteIn->stMaxDepth = 990;
    SW_SiteIn->stDeltaX = 15;
    SW_SiteIn->use_soil_temp = swTRUE;

    SW_SiteIn->slow_drain_coeff = 0.02;

    SW_SiteIn->methodEvCo = 0;
    SW_SiteIn->methodTrCo = 0;
    SW_SiteIn->methodAlbedo = 0;

    SW_SiteRunIn->alpha_soil_dry = 0;
    SW_SiteRunIn->alpha_soil_sat = 0;
    SW_SiteRunIn->paramSoilAlbedoDarkening = 1;

    SW_SiteSim->site_has_swrcpMineralSoil = swFALSE;
    SW_SiteIn->inputsProvideSWRCp = swFALSE;

    (void) snprintf(
        SW_SiteIn->site_swrc_name,
        sizeof SW_SiteIn->site_swrc_name,
        "%s",
        "Campbell1974"
    );
    SW_SiteIn->site_swrc_type =
        encode_str2swrc(SW_SiteIn->site_swrc_name, &LogInfo);
    (void) snprintf(
        SW_SiteIn->site_ptf_name,
        sizeof SW_SiteIn->site_ptf_name,
        "%s",
        "Cosby1984AndOthers"
    );
    SW_SiteIn->site_ptf_type = encode_str2ptf(SW_SiteIn->site_ptf_name);

    SW_SiteIn->swrcpOM[0][0] = 1.03;
    SW_SiteIn->swrcpOM[1][0] = 1.01;

    SW_SiteIn->swrcpOM[0][1] = 0.93;
    SW_SiteIn->swrcpOM[1][1] = 0.83;

    SW_SiteIn->swrcpOM[0][2] = 2.7;
    SW_SiteIn->swrcpOM[1][2] = 12.0;

    SW_SiteIn->swrcpOM[0][3] = 2419.2;
    SW_SiteIn->swrcpOM[1][3] = 0.864;
}

/** Set the simulation period of a test

The first and last simulation year and the last day of the last year are
set in the domain and copied to the model inputs (as SW_MDL_get_ModelRun()
does), i.e., both describe the same simulation period. Weather inputs that
are already held remain unchanged.

Call this function before reading weather inputs, SW_VPD_init_run_mem(),
and SW_CTL_prepare_simulation() to keep the number of years consistent.

@param[in,out] SW_Domain Struct of type SW_DOMAIN holding constant
    temporal/spatial information for a set of simulation runs (including
    the model inputs, SW_DOMAIN_CONST.ModelIn)
@param[in] startyr First simulation year
@param[in] endyr Last simulation year
*/
void swtest_set_simulation_years(
    SW_DOMAIN *SW_Domain, TimeInt startyr, TimeInt endyr
) {
    SW_MODEL_INPUTS *SW_ModelIn = &SW_Domain->SW_ConstInfo.ModelIn;

    SW_Domain->startyr = startyr;
    SW_Domain->endyr = endyr;
    SW_Domain->endend = Time_get_lastdoy_y(endyr);

    SW_ModelIn->startyr = SW_Domain->startyr;
    SW_ModelIn->endyr = SW_Domain->endyr;
    SW_ModelIn->endend = SW_Domain->endend;
}

/** Shorten the simulation period of a test to its first years

The first simulation year remains unchanged; the last simulation year
and its last day are adjusted (see swtest_set_simulation_years()).
Weather inputs that are already held remain unchanged, i.e., the
simulation uses the inputs of the first `nYears` years.

Call this function before SW_VPD_init_run_mem() and SW_VPD_init_run_calc()
(and before reading weather inputs, if a test does so) to keep the number of
years consistent.

@param[in,out] SW_Domain Struct of type SW_DOMAIN holding constant
    temporal/spatial information for a set of simulation runs (including
    the model inputs, SW_DOMAIN_CONST.ModelIn)
@param[in] nYears Number of simulation years (must not exceed the number of
    years of the current simulation period)

@return Number of simulation years.
*/
TimeInt swtest_shorten_simulation(SW_DOMAIN *SW_Domain, TimeInt nYears) {
    swtest_set_simulation_years(
        SW_Domain, SW_Domain->startyr, SW_Domain->startyr + nYears - 1
    );

    return nYears;
}

/** Check command line arguments of sw_test

Command line arguments are not altered; they will be passed on to GoogleTest.

Currently implemented options:
    - `-v`, print version and capabilities.

@param[in] argc Number (count) of command line arguments.
@param[in] argv Values of command line arguments.
@param[out] printVersionOnly A flag specifying if the SOILWAT2 test program
    should print version information and end without executing the tests.
*/
void swtest_init_args(int argc, char **argv, int *printVersionOnly) {
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-v") == 0) {
            *printVersionOnly = 1;
            sw_print_version();
        }
    }
}

void swtest_deepCopy(
    SW_DOMAIN *SW_Domain,
    SW_RUN *src,
    SW_RUN *dest,
    SW_RUN *local_template,
    LOG_INFO *LogInfo
) {
    const TimeInt n_years = SW_Domain->endyr - SW_Domain->startyr + 1;

    // Set pointers to new constant information specific to the test fixture
    dest->WeatherIn = &SW_Domain->SW_ConstInfo.WeatherIn;
    dest->CarbonIn = &SW_Domain->SW_ConstInfo.CarbonIn;
    dest->VegProdIn = &SW_Domain->SW_ConstInfo.VegProdIn;
    dest->ModelIn = &SW_Domain->SW_ConstInfo.ModelIn;
    dest->SoilWatIn = &SW_Domain->SW_ConstInfo.SoilWatIn;
    dest->SiteIn = &SW_Domain->SW_ConstInfo.SiteIn;
    dest->ModelSim = &SW_Domain->SW_ConstInfo.ModelSim;
    dest->OutRun = &SW_Domain->SW_ConstInfo.OutRun;
    dest->SW_PathOutputs = &SW_Domain->SW_ConstInfo.SW_PathOutputs;

    // Set local template pointers to new constant information specific to
    // the test fixture
    local_template->WeatherIn = &SW_Domain->SW_ConstInfo.WeatherIn;
    local_template->CarbonIn = &SW_Domain->SW_ConstInfo.CarbonIn;
    local_template->VegProdIn = &SW_Domain->SW_ConstInfo.VegProdIn;
    local_template->ModelIn = &SW_Domain->SW_ConstInfo.ModelIn;
    local_template->SoilWatIn = &SW_Domain->SW_ConstInfo.SoilWatIn;
    local_template->SiteIn = &SW_Domain->SW_ConstInfo.SiteIn;
    local_template->ModelSim = &SW_Domain->SW_ConstInfo.ModelSim;
    local_template->OutRun = &SW_Domain->SW_ConstInfo.OutRun;
    local_template->SW_PathOutputs = &SW_Domain->SW_ConstInfo.SW_PathOutputs;

    // Copy over all static information from the template to the test fixture's
    // SW_RUN struct
    memcpy(dest->WeatherIn, src->WeatherIn, sizeof(SW_WEATHER_INPUTS));
    memcpy(dest->CarbonIn, src->CarbonIn, sizeof(SW_CARBON_INPUTS));
    memcpy(dest->VegProdIn, src->VegProdIn, sizeof(SW_VEGPROD_INPUTS));
    memcpy(dest->ModelIn, src->ModelIn, sizeof(SW_MODEL_INPUTS));
    memcpy(dest->SoilWatIn, src->SoilWatIn, sizeof(SW_SOILWAT_INPUTS));
    memcpy(dest->SiteIn, src->SiteIn, sizeof(SW_SITE_INPUTS));
    memcpy(dest->ModelSim, src->ModelSim, sizeof(SW_MODEL_SIM));
    memcpy(dest->OutRun, src->OutRun, sizeof(SW_OUT_RUN));
    memcpy(dest->SW_PathOutputs, src->SW_PathOutputs, sizeof(SW_PATH_OUTPUTS));

    // Copy over all static information from the global template to the
    // test fixture template
    memcpy(
        local_template->WeatherIn, src->WeatherIn, sizeof(SW_WEATHER_INPUTS)
    );
    memcpy(local_template->CarbonIn, src->CarbonIn, sizeof(SW_CARBON_INPUTS));
    memcpy(
        local_template->VegProdIn, src->VegProdIn, sizeof(SW_VEGPROD_INPUTS)
    );
    memcpy(local_template->ModelIn, src->ModelIn, sizeof(SW_MODEL_INPUTS));
    memcpy(
        local_template->SoilWatIn, src->SoilWatIn, sizeof(SW_SOILWAT_INPUTS)
    );
    memcpy(local_template->SiteIn, src->SiteIn, sizeof(SW_SITE_INPUTS));
    memcpy(local_template->ModelSim, src->ModelSim, sizeof(SW_MODEL_SIM));
    memcpy(local_template->OutRun, src->OutRun, sizeof(SW_OUT_RUN));
    memcpy(
        local_template->SW_PathOutputs,
        src->SW_PathOutputs,
        sizeof(SW_PATH_OUTPUTS)
    );

    // Copy over all dynamic information from the template to the test fixture's
    // SW_RUN struct and local template
    if (!isnull(src->CarbonIn->ppm)) {
        SW_CBN_alloc_ppm(n_years, &dest->CarbonIn->ppm, LogInfo);
        if (LogInfo->stopRun != 0u) {
            return;
        }

        memcpy(
            local_template->CarbonIn->ppm,
            src->CarbonIn->ppm,
            n_years * sizeof(double)
        );
    }

    if (!isnull(src->SoilWatIn->hist.file_prefix)) {
        dest->SoilWatIn->hist.file_prefix =
            Str_Dup(src->SoilWatIn->hist.file_prefix, LogInfo);
        if (LogInfo->stopRun != 0u) {
            return;
        }
    }
}

/** Setup output information/description

@param[in] tLayers Number of soil layers
@param[in] count Number of species to check
@param[in] totNSites Total number of sites in the process' subdomain
@param[in] parmsIn Struct for inputs of vegetation establishment for each
    species
@param[in] SW_PathInputs Struct of type SW_PATH_INPUTS that holds input
    information that do not change throughout simulation runs
@param[out] SW_Domain Struct of type SW_DOMAIN holding constant
temporal/spatial information for a set of simulation runs
@param[out] LogInfo Holds information on warnings and errors
*/
void swtest_setup_output(
    unsigned int tLayers,
    unsigned int count,
    size_t totNSites,
    SW_VEGESTAB_INFO_INPUTS *parmsIn,
    SW_PATH_INPUTS *SW_PathInputs,
    SW_DOMAIN *SW_Domain,
    LOG_INFO *LogInfo
) {
#if defined(SWNETCDF)
    const size_t numSites = SW_Domain->nActiveSuidsProc;
#endif

    SW_OUT_DOM *OutDom = &SW_Domain->OutDom;

    SW_OUT_set_out_counts(tLayers, count, OutDom);
    if (LogInfo->stopRun != 0u) {
        return;
    }

#if defined(SWNETCDF)
    SW_NCOUT_read_out_vars(OutDom, SW_PathInputs->txtInFiles, parmsIn, LogInfo);
    if (LogInfo->stopRun != 0u) {
        return;
    }

    SW_Domain->netCDFInput.progVals = (signed char *) Mem_Malloc(
        sizeof(signed char) * numSites, "find_active_sites", LogInfo
    );
    if (LogInfo->stopRun != 0u) {
        return;
    }
    SW_Domain->netCDFInput.progVals[0] = PRGRSS_READY;

    SW_Domain->actSiteIdx[eSW_InDomain] =
        (size_t *) Mem_Malloc(sizeof(size_t), "swtest_setup_output", LogInfo);
    if (LogInfo->stopRun != 0u) {
        return;
    }

    SW_Domain->actSiteIdx[eSW_InDomain][0] = 0;

    SW_OUT_calc_iOUToffset(
        OutDom->nrow_OUT,
        OutDom->nvar_OUT,
        totNSites,
        OutDom->use,
        SW_Domain->OutDom.netCDFOutput.activeOutPeriod,
        OutDom->nsl_OUT,
        OutDom->npft_OUT,
        OutDom->netCDFOutput.reqOutputVars,
        OutDom->netCDFOutput.iOUToffset
    );
    (void) parmsIn;

#else
    SW_OUT_set_colnames(
        tLayers, parmsIn, OutDom->ncol_OUT, OutDom->colnames_OUT, LogInfo
    );

    (void) totNSites;
    (void) SW_PathInputs;
#endif // !SWNETCDF
}

/* Set up global variables for testing and read in values from SOILWAT2 example

  Prepares global variables `template_SW_Domain`, `template_SW_Run`.

  The purpose is to read in text files once, and then have `AllTestFixture`
  create deep copies for each test.

  @return 0 if successful; 1 otherwise
  (i.e., same behavior as `RUN_ALL_TESTS()`)
*/
int setup_testGlobalSoilwatTemplate() {
    const size_t nSites = 1;
    int success = 0;
    const int worldSize = 1;
    LOG_INFO LogInfo;
    const Bool renameDomainTemplateNC = swTRUE;
    const int runSimLen = 0; // Entire simulation
    TimeInt n_years;

#if defined(SWNETCDF)
    int key;
#endif

    // Initialize SOILWAT2 variables and read values from example input file
    sw_init_logs(NULL, &LogInfo);

    SW_DOM_init_ptrs(&template_SW_Domain);
    SW_CTL_init_ptrs(&template_SW_Domain, &template_SW_Run);

    template_SW_Domain.nActiveSuidsProc = 1;

    template_SW_Domain.SW_PathInputs.txtInFiles[eFirst] =
        Str_Dup(DFLT_FIRSTFILE, &LogInfo);
    if (LogInfo.stopRun != 0u) {
        goto finishProgram;
    }

    SW_CTL_setup_domain(
        0,
        worldSize,
        renameDomainTemplateNC,
        runSimLen,
        &template_SW_Domain,
        &LogInfo
    );
    if (LogInfo.stopRun != 0u) {
        goto finishProgram;
    }

#if defined(SWNETCDF)
    /* Close domain and progress files */
    /* This avoids a locked file issue arising from death test (threads) */
    /* Our tests are currently not set up to handle netCDF input/output */
    nc_close(template_SW_Domain.SW_PathInputs.ncDomFileIDs[vNCdom]);
    nc_close(template_SW_Domain.SW_PathInputs.ncDomFileIDs[vNCprogStatus]);

    /* Turn off weather inputs if SWNETCDF and nc-weather is enabled */
    if (template_SW_Domain.netCDFInput.readInVars[eSW_InWeather][0] !=
        swFALSE) {
        template_SW_Domain.netCDFInput.readInVars[eSW_InWeather][0] = swFALSE;
    }
#endif

    SW_CTL_setup_model(&template_SW_Run, swTRUE, &LogInfo);
    if (LogInfo.stopRun != 0u) {
        goto finishProgram;
    }

    /* turn off output during tests */
    template_SW_Domain.SW_ConstInfo.ModelSim.doOutput = swFALSE;

    SW_MDL_get_ModelRun(
        template_SW_Run.ModelIn, &template_SW_Domain, NULL, &LogInfo
    );
    if (LogInfo.stopRun != 0u) {
        goto finishProgram;
    }

    SW_CTL_read_inputs_from_disk(
        &template_SW_Run,
        &template_SW_Domain,
        &template_SW_Domain.hasConsistentSoilLayerDepths,
        &LogInfo
    );
    if (LogInfo.stopRun != 0u) {
        goto finishProgram;
    }

    /* Notes on messages during tests
        - `SW_F_read()`, via SW_CTL_read_inputs_from_disk(), opens the file
        "example/logs/logfile.log" on disk (based on content of "files.in")
        - we close "logs/logfile.log"
        - we set `logfp` to NULL to silence all non-error messages during tests
        - error messages go directly to stderr (which DeathTests use to match
       against)
    */
    sw_wrapup_logs(0, 1, &LogInfo);
    sw_init_logs(NULL, &LogInfo);

    n_years = template_SW_Domain.endyr - template_SW_Domain.startyr + 1;
    SW_WTH_finalize_yearly_weather(
        &template_SW_Run.MarkovIn,
        template_SW_Run.WeatherIn,
        template_SW_Run.RunIn.weathRunAllHist,
        &template_SW_Run.WeatherSim,
        template_SW_Domain.SW_ConstInfo.ModelSim.cum_monthdays,
        template_SW_Domain.SW_ConstInfo.ModelSim.days_in_month,
        template_SW_Domain.startyr,
        n_years,
        template_SW_Domain.startstart,
        template_SW_Domain.endend,
        template_SW_Domain.startyr,
        template_SW_Domain.endyr,
        template_SW_Run.WeatherSim.trivialScaling,
        &LogInfo
    );
    if (LogInfo.stopRun != 0u) {
        goto finishProgram;
    }

    SW_CTL_init_run(&template_SW_Run, &LogInfo, &LogInfo);
    if (LogInfo.stopRun != 0u) {
        goto finishProgram;
    }

    swtest_setup_output(
        template_SW_Run.RunIn.SiteRunIn.n_layers,
        template_SW_Run.VegEstabIn.count,
        nSites,
        &template_SW_Run.VegEstabIn.parms,
        &template_SW_Domain.SW_PathInputs,
        &template_SW_Domain,
        &LogInfo
    );
    if (LogInfo.stopRun != 0u) {
        goto finishProgram;
    }

    template_SW_Domain.SW_ConstInfo.ModelSim.year =
        template_SW_Run.ModelIn->startyr;

#if defined(SWNETCDF)
    ForEachOutKey(key) {
        SW_NCOUT_dealloc_outputkey_var_info(&template_SW_Domain.OutDom, key);
    }
#endif

finishProgram: {
    if (LogInfo.stopRun != 0u) {
        sw_printf("Setup of SOILWAT2 tests failed.\n");
        success = 1; // failure
    }
}
    return success;
}

/* Free allocated memory of global test variables
 */
void teardown_testGlobalSoilwatTemplate() {
    SW_DOM_deconstruct(&template_SW_Domain);
    SW_CTL_clear_model(
        swTRUE, template_SW_Domain.OutDom.nvar_OUT, &template_SW_Run
    );
}
