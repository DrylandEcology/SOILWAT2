/********************************************************/
/********************************************************/
/**
@file
@brief Read / write and otherwise manage the user-specified output

See the \ref out_algo "output algorithm documentation" for details.

History:
- 9/11/01 cwb -- INITIAL CODING

- 10-May-02 cwb -- Added conditionals for interfacing
  with STEPPE

- 27-Aug-03 (cwb) Just a comment that this code doesn't
  handle missing values in the summaries, especially
  the averages.  This really needs to be addressed
  sometime, but for now it's the user's responsibility
  to make sure there are no missing values.  The
  model doesn't generate any on its own, but it
  still needs to be fixed, although that will take
  a bit of work to keep track of the number of
  missing days, etc.

- 2018 June 04 (drs) -- complete overhaul of output code
*/
/********************************************************/
/********************************************************/

/* =================================================== */
/*                INCLUDES / DEFINES                   */
/* --------------------------------------------------- */

#include "include/SW_Output.h"      // for ForEachOutKey, SW_EVAPSOIL
#include "include/filefuncs.h"      // for LogError, CloseFile, GetALine
#include "include/generic.h"        // for IntUS, Bool, LOGERROR, MAX, Str_Co...
#include "include/myMemory.h"       // for Str_Dup
#include "include/SW_datastructs.h" // for SW_RUN, SW_OUTTEXT, LOG_INFO
#include "include/SW_Defines.h"     // for eSWC, OutPeriod, NVEGTYPES
#include "include/SW_DerivedMetrics.h" // for metric_cwd, metric_swa39bar000...
#include "include/SW_Files.h"          // for eOutput, eSite
#include "include/SW_Model.h"          // for SW_MDL_is_output_period
#include "include/SW_Site.h"           // for echo_inputs
#include "include/SW_Times.h"          // for Today, Yesterday
#include "include/SW_VegEstab.h"       // for echo_VegEstab
#include "include/SW_VegProd.h"        // for echo_VegProd
#include "include/Times.h"             // for Time_days_in_month, WKDAYS
#include <stdio.h>                     // for snprintf, fprintf
#include <stdlib.h>                    // for free
#include <string.h>                    // for strcmp, memccpy, memset

// Array-based output declarations:
#if defined(SW_OUTARRAY) || defined(SWNETCDF)
#include "include/SW_Output_outarray.h"
#endif

// Text-based output declarations:
#if defined(SW_OUTTEXT)
#include "include/SW_Output_outtext.h" // for SW_OUT_close_textfiles, SW_OU...
#endif

#if defined(SWNETCDF)
#include "include/SW_netCDF_General.h" // for vNCdom
#include "include/SW_netCDF_Output.h"  // for SW_NCOUT_alloc_files, SW_NCO...
#endif

/* Note: `get_XXX` functions are declared in `SW_Output.h`
    and defined/implemented in 'SW_Output_get_functions.c"
*/

/* converts an enum output key (OutKey type) to a module  */
/* or object type. see SW_Output.h for OutKey order.         */
/* MUST be SW_OUTNKEYS of these */
const ObjType key2obj[SW_OUTNKEYS] = {
    // weather/atmospheric quantities:
    eWTH,
    eWTH,
    eWTH,
    eWTH,
    eWTH,
    // soil related water quantities:
    eSWC,
    eSWC,
    eSWC,
    eSWC,
    eSWC,
    eSWC,
    eSWC,
    eSWC,
    eSWC,
    eSWC,
    eSWC,
    eSWC,
    eSWC,
    eSWC,
    eSWC,
    eSWC,
    eSWC,
    eSWC,
    eSWC,
    eSWC,
    eSWC,
    eSWC,
    eSWC,
    // vegetation quantities:
    eVES,
    eVES,
    // vegetation other:
    eVPD,
    eVPD,
    // derived metrics:
    eSWC,
    eSWC,
    // energy-related averages:
    eSWC
};


/* =================================================== */
/*                  Global Variables                   */
/* --------------------------------------------------- */

// Convert from IDs to strings
/* These MUST be in the same order as enum OutKey in
 * SW_Output.h */
const char *const key2str[] = {
    // weather/atmospheric quantities:
    SW_WETHR,
    SW_TEMP,
    SW_PRECIP,
    SW_SOILINF,
    SW_RUNOFF,
    // soil related water quantities:
    SW_ALLH2O,
    SW_VWCBULK,
    SW_VWCMATRIC,
    SW_SWCBULK,
    SW_SWABULK,
    SW_SWAMATRIC,
    SW_SWA,
    SW_SWPMATRIC,
    SW_SURFACEW,
    SW_TRANSP,
    SW_EVAPSOIL,
    SW_EVAPSURFACE,
    SW_INTERCEPTION,
    SW_LYRDRAIN,
    SW_HYDRED,
    SW_ET,
    SW_AET,
    SW_PET,
    SW_WETDAY,
    SW_SNOWPACK,
    SW_DEEPSWC,
    SW_SOILTEMP,
    SW_FROZEN,
    // vegetation quantities:
    SW_ALLVEG,
    SW_ESTAB,
    // vegetation other:
    SW_CO2EFFECTS,
    SW_BIOMASS,
    // derived metrics:
    SW_DERIVEDSUM,
    SW_DERIVEDAVG,
    // energy-related averages:
    SW_ENERGYAVG
};

const char *const pd2str[] = {SW_DAY, SW_WEEK, SW_MONTH, SW_SEASON, SW_YEAR};

const char *const pd2longstr[] = {
    SW_DAY_LONG, SW_WEEK_LONG, SW_MONTH_LONG, SW_SEASON_LONG, SW_YEAR_LONG
};

const char *const styp2str[] = {SW_SUM_OFF, SW_SUM_SUM, SW_SUM_AVG, SW_SUM_FNL};

const char *const styp2longstr[] = {
    SW_SUM_OFF, SW_SUM_SUM, SW_SUM_AVG_LONG, SW_SUM_FNL_LONG
};


/* =================================================== */
/*             Private Function Declarations            */
/* --------------------------------------------------- */

static OutPeriod str2period(char *s, LOG_INFO *LogInfo);
static OutKey str2key(char *s, LOG_INFO *LogInfo);
static OutSum str2stype(char *s, LOG_INFO *LogInfo);

static void collect_sums(
    SW_RUN *sw,
    SW_OUT_DOM *OutDom,
    ObjType otyp,
    OutPeriod op,
    LOG_INFO *LogInfo
);

static void sumof_wth(
    SW_WEATHER_SIM *v, SW_WEATHER_OUTPUTS *s, OutKey k, LOG_INFO *LogInfo
);

static void sumof_swc(
    SW_SOILWAT_SIM *v,
    SW_SOILWAT_OUTPUTS *s,
    OutKey k,
    SW_SITE_SIM *SW_SiteSim,
    SW_WEATHER_SIM *SW_WeatherSim,
    LyrIndex n_layers,
    LOG_INFO *LogInfo
);

static void sumof_ves(SW_VEGESTAB_SIM *v, SW_VEGESTAB_OUTPUTS *s, OutKey k);

static void sumof_vpd(
    SW_VEGPROD_OUTPUTS *s,
    VegTypeRunIn *vegRunIn,
    VegTypeSim *vegSim,
    OutKey k,
    TimeInt doy,
    LOG_INFO *LogInfo
);

static void average_for(
    SW_RUN *sw,
    SW_OUT_DOM *OutDom,
    ObjType otyp,
    OutPeriod pd,
    LOG_INFO *LogInfo
);

#ifdef STEPWAT
static void set_SXWrequests_helper(
    SW_OUT_DOM *OutDom,
    OutKey k,
    OutPeriod pd,
    OutSum aggfun,
    const char *str,
    LOG_INFO *LogInfo
);
#endif


/* =================================================== */
/*             Local Function Definitions              */
/* --------------------------------------------------- */

/**
@brief Check if a line in `outsetup.in` is for an output file name;
if so, get the index of the file name relative to the expected key
for said file name

@param[in] keyname The name of the output key to check
@param[in] possKey A list of possible keys preceeding output file names
in `outsetup.in`
@param[in] numPossKeys The number of possible keys in `possKey`
@param[out] outFileIndex The index of the output file name relative to the key
list

@return `TRUE` if the line is for an output file name; `FALSE` otherwise.
*/
static Bool get_output_file_index(
    const char *keyname,
    const char *possKey[],
    IntU numPossKeys,
    IntU *outFileIndex
) {
    Bool isFileLine = swFALSE;
    IntU i;

    for (i = 0; i < numPossKeys && !isFileLine; i++) {
        if (Str_CompareI((char *) keyname, (char *) possKey[i]) == 0) {
            isFileLine = swTRUE;
            *outFileIndex = i;
        }
    }

    return isFileLine;
}

/**
@brief Check if a time step string is valid by check if it only contains
a-z, A-Z, or space

@param str The timestep string to check
@param[out] LogInfo Holds information on warnings and errors
 */
static void checkTimeStepStr(const char *str, LOG_INFO *LogInfo) {
    const size_t strLen = strlen(str);

    Bool valid = swTRUE;
    size_t index;

    for (index = 0; index < strLen && valid; index++) {
        valid = (Bool) ((str[index] >= 'a' && str[index] <= 'z') ||
                        (str[index] >= 'A' && str[index] <= 'Z') ||
                        (str[index] == ' '));
    }

    if (!valid) {
        LogError(
            LogInfo,
            LOGERROR,
            "Timestep string contains characters other than a-z, A-Z, or space."
        );
    }
}

/** Convert string representation of time period to `OutPeriod` value.
 */
static OutPeriod str2period(char *s, LOG_INFO *LogInfo) {
    IntUS pd;
    for (pd = 0; pd < SW_OUTNPERIODS && Str_CompareI(s, (char *) pd2str[pd]);
         pd++)
        ;

    if (pd == SW_OUTNPERIODS) {
        LogError(
            LogInfo, LOGERROR, "Invalid period (%s) in 'outsetup.in'.\n", s
        );
    }

    return (OutPeriod) pd;
}

/** Convert string representation of output type to `OutKey` value.
 */
static OutKey str2key(char *s, LOG_INFO *LogInfo) {
    IntUS key;

    for (key = 0; key < SW_OUTNKEYS && Str_CompareI(s, (char *) key2str[key]);
         key++)
        ;

    if (key == SW_OUTNKEYS) {
        LogError(LogInfo, LOGERROR, "Invalid key (%s) in 'outsetup.in'.\n", s);
    }

    return (OutKey) key;
}

/** Convert string representation of output aggregation function to `OutSum`
 * value.
 */
static OutSum str2stype(char *s, LOG_INFO *LogInfo) {
    IntUS styp;

    for (styp = eSW_Off;
         styp < SW_NSUMTYPES && Str_CompareI(s, (char *) styp2str[styp]);
         styp++)
        ;
    if (styp == SW_NSUMTYPES) {
        LogError(
            LogInfo, LOGERROR, "'outsetup.in : Invalid summary type (%s).\n", s
        );
    }
    return (OutSum) styp;
}

/** Checks whether a output variable (key) comes with soil layer or not.

See also function `has_keyname_soillayers`.

@param k The key of output variable (key), i.e., one of `OutKey`.
\return `TRUE` if `var` comes with soil layers; `FALSE` otherwise.
*/
Bool has_key_soillayers(OutKey k) {
    Bool has;

    has = (k == eSW_VWCBulk || k == eSW_VWCMatric || k == eSW_SWCBulk ||
           k == eSW_SWABulk || k == eSW_SWAMatric || k == eSW_SWA ||
           k == eSW_SWPMatric || k == eSW_Transp || k == eSW_EvapSoil ||
           k == eSW_LyrDrain || k == eSW_HydRed || k == eSW_WetDays ||
           k == eSW_SoilTemp || k == eSW_Frozen) ?
              swTRUE :
              swFALSE;

    return (has);
}

/** Checks whether a output variable (key) comes with soil layer or not

See also function `has_key_soillayers`.

@param var The name of an output variable (key), i.e., one of `key2str`.
\return `TRUE` if `var` comes with soil layers; `FALSE` otherwise.
*/
Bool has_keyname_soillayers(const char *var) {
    Bool has;

    has = (strcmp(var, SW_VWCBULK) == 0 || strcmp(var, SW_VWCMATRIC) == 0 ||
           strcmp(var, SW_SWCBULK) == 0 || strcmp(var, SW_SWABULK) == 0 ||
           strcmp(var, SW_SWAMATRIC) == 0 || strcmp(var, SW_SWA) == 0 ||
           strcmp(var, SW_SWPMATRIC) == 0 || strcmp(var, SW_TRANSP) == 0 ||
           strcmp(var, SW_EVAPSOIL) == 0 || strcmp(var, SW_LYRDRAIN) == 0 ||
           strcmp(var, SW_HYDRED) == 0 || strcmp(var, SW_WETDAY) == 0 ||
           strcmp(var, SW_SOILTEMP) == 0 || strcmp(var, SW_FROZEN) == 0) ?
              swTRUE :
              swFALSE;

    return (has);
}

static void sumof_vpd(
    SW_VEGPROD_OUTPUTS *s,
    VegTypeRunIn *vegRunIn,
    VegTypeSim *vegSim,
    OutKey k,
    TimeInt doy,
    LOG_INFO *LogInfo
) {
    int ik;
    double tmp;

    switch (k) {
    case eSW_CO2Effects:
        break;

    // scale biomass by fCover to obtain biomass as observed in total vegetation
    case eSW_Biomass:
        ForEachVegType(ik) {
            tmp = vegSim->biomass_daily[ik][doy] * vegRunIn->cov[ik].fCover;
            s->veg.biomass_inveg[ik] += tmp;
            s->biomass_total += tmp;

            tmp = vegSim->litter_daily[ik][doy] * vegRunIn->cov[ik].fCover;
            s->veg.litter_inveg[ik] += tmp;
            s->litter_total += tmp;

            tmp = vegSim->biolive_daily[ik][doy] * vegRunIn->cov[ik].fCover;
            s->veg.biolive_inveg[ik] += tmp;
            s->biolive_total += tmp;

            s->LAI +=
                vegSim->lai_live_daily[ik][doy] * vegRunIn->cov[ik].fCover;
        }
        break;

    default:
        LogError(
            LogInfo, LOGERROR, "PGMR: Invalid key in sumof_vpd(%s)", key2str[k]
        );
        break;
    }
}

static void sumof_ves(SW_VEGESTAB_SIM *v, SW_VEGESTAB_OUTPUTS *s, OutKey k) {
    /* --------------------------------------------------- */
    /* k is always eSW_Estab, and this only gets called yearly */
    /* in fact, there's nothing to do here as the get_estab()
     * function does everything needed.  This stub is here only
     * to facilitate the loop everything else uses.
     * That is, until we need to start outputting as-yet-unknown
     * establishment variables.
     */

    // silence compile warnings [-Wunused-parameter]
    (void) *v;
    (void) *s;
    (void) k;
}

static void sumof_wth(
    SW_WEATHER_SIM *v, SW_WEATHER_OUTPUTS *s, OutKey k, LOG_INFO *LogInfo
) {
    switch (k) {

    case eSW_Temp:
        s->temp_max += v->temp_max;
        s->temp_min += v->temp_min;
        s->temp_avg += v->temp_avg;
        // added surfaceAvg for sum
        s->surfaceAvg += v->surfaceAvg;
        s->surfaceMax += v->surfaceMax;
        s->surfaceMin += v->surfaceMin;
        break;
    case eSW_Precip:
        s->ppt += v->ppt;
        s->rain += v->rain;
        s->snow += v->snow;
        s->snowmelt += v->snowmelt;
        s->snowloss += v->snowloss;
        break;
    case eSW_SoilInf:
        s->soil_inf += v->soil_inf;
        break;
    case eSW_Runoff:
        s->snowRunoff += v->snowRunoff;
        s->surfaceRunoff += v->surfaceRunoff;
        s->surfaceRunon += v->surfaceRunon;
        break;
    default:
        LogError(
            LogInfo, LOGERROR, "PGMR: Invalid key in sumof_wth(%s)", key2str[k]
        );
        break;
    }
}

static void sumof_swc(
    SW_SOILWAT_SIM *v,
    SW_SOILWAT_OUTPUTS *s,
    OutKey k,
    SW_SITE_SIM *SW_SiteSim,
    SW_WEATHER_SIM *SW_WeatherSim,
    LyrIndex n_layers,
    LOG_INFO *LogInfo
) {
    LyrIndex i;
    int j; // for use with ForEachVegType
    LyrIndex n_evap_layers = SW_SiteSim->n_evap_lyrs;

    switch (k) {

    case eSW_VWCBulk:
        /* get swcBulk and convert later */
        ForEachSoilLayer(i, n_layers) s->vwcBulk[i] += v->swcBulk[Today][i];
        break;

    case eSW_VWCMatric:
        /* get swcBulk and convert later */
        ForEachSoilLayer(i, n_layers) s->vwcMatric[i] += v->swcBulk[Today][i];
        break;

    case eSW_SWCBulk:
        ForEachSoilLayer(i, n_layers) s->swcBulk[i] += v->swcBulk[Today][i];
        break;

    case eSW_SWPMatric:
        /* can't avg swp so get swcBulk and convert later */
        ForEachSoilLayer(i, n_layers) s->swpMatric[i] += v->swcBulk[Today][i];
        break;

    case eSW_SWABulk:
        ForEachSoilLayer(i, n_layers) s->swaBulk[i] +=
            fmax(v->swcBulk[Today][i] - SW_SiteSim->swcBulk_wiltpt[i], 0.);
        break;

    case eSW_SWAMatric:
        /* get swaBulk and convert later */
        ForEachSoilLayer(i, n_layers) s->swaMatric[i] +=
            fmax(v->swcBulk[Today][i] - SW_SiteSim->swcBulk_wiltpt[i], 0.);
        break;

    case eSW_SWA:
        /* get swaBulk and convert later */
        ForEachSoilLayer(i, n_layers) {
            ForEachVegType(j) {
                s->SWA_VegType[j][i] += v->dSWA_repartitioned_sum[j][i];
            }
        }
        break;

    case eSW_SurfaceWater:
        s->surfaceWater += v->surfaceWater;
        break;

    case eSW_Transp:
        ForEachSoilLayer(i, n_layers) {
            ForEachVegType(j) {
                s->transp_total[i] += v->transpiration[j][i];
                s->transp[j][i] += v->transpiration[j][i];
            }
        }
        break;

    case eSW_EvapSoil:
        ForEachEvapLayer(i, n_evap_layers) {
            s->evap_baresoil[i] += v->evap_baresoil[i];
        }
        break;

    case eSW_EvapSurface:
        ForEachVegType(j) {
            s->total_evap += v->evap_veg[j];
            s->evap_veg[j] += v->evap_veg[j];
        }
        s->total_evap += v->litter_evap + v->surfaceWater_evap;
        s->litter_evap += v->litter_evap;
        s->surfaceWater_evap += v->surfaceWater_evap;
        break;

    case eSW_Interception:
        ForEachVegType(j) {
            s->total_int += v->int_veg[j];
            s->int_veg[j] += v->int_veg[j];
        }
        s->total_int += v->litter_int;
        s->litter_int += v->litter_int;
        break;

    case eSW_LyrDrain:
        for (i = 0; i < n_layers; i++) {
            s->lyrdrain[i] += v->drain[i];
        }
        break;

    case eSW_HydRed:
        ForEachSoilLayer(i, n_layers) {
            ForEachVegType(j) {
                s->hydred_total[i] += v->hydred[j][i];
                s->hydred[j][i] += v->hydred[j][i];
            }
        }
        break;

    case eSW_AET:
        s->aet += v->aet;
        ForEachSoilLayer(i, n_layers) {
            ForEachVegType(j) { s->tran += v->transpiration[j][i]; }
        }
        ForEachEvapLayer(i, n_evap_layers) { s->esoil += v->evap_baresoil[i]; }
        ForEachVegType(j) { s->ecnw += v->evap_veg[j]; }
        s->esurf += v->litter_evap + v->surfaceWater_evap;
        // esnow: evaporation from snow (sublimation) should be handled here,
        // but values are stored in SW_WEATHER instead
        break;

    case eSW_PET:
        s->pet += v->pet;
        s->H_oh += v->H_oh;
        s->H_ot += v->H_ot;
        s->H_gh += v->H_gh;
        s->H_gt += v->H_gt;
        break;

    case eSW_EnergyAvg:
        s->surfaceAlbedo += v->surfaceAlbedo;
        break;

    case eSW_WetDays:
        ForEachSoilLayer(i, n_layers) if (v->is_wet[i]) s->wetdays[i]++;
        break;

    case eSW_SnowPack:
        s->snowpack += v->snowpack[Today];
        s->snowdepth += v->snowdepth;
        break;

    case eSW_DeepSWC:
        // deepest percolation == deep drainage
        s->deep += v->drain[SW_SiteSim->deep_lyr];
        break;

    case eSW_SoilTemp:
        ForEachSoilLayer(i, n_layers) {
            s->avgLyrTemp[i] += v->avgLyrTemp[i];
            s->minLyrTemperature[i] += v->minLyrTemperature[i];
            s->maxLyrTemperature[i] += v->maxLyrTemperature[i];
        }
        break;

    case eSW_Frozen:
        ForEachSoilLayer(i, n_layers) s->lyrFrozen[i] += v->lyrFrozen[i];
        break;

    case eSW_DerivedSum:
        s->cwd += metric_CWD(v->pet, v->aet);
        s->ddd5C0SWE30bar000to100cm += metric_DDD(
            SW_WeatherSim->temp_avg,
            5.,
            v->snowpack[Today],
            0.,
            v->swcBulk[Today],
            SW_SiteSim->baseSWC30bar,
            SW_SiteSim->slWeight100,
            n_layers
        );
        s->wdd5C0SWE15bar000to100cm += metric_WDD(
            SW_WeatherSim->temp_avg,
            5.,
            v->snowpack[Today],
            0.,
            v->swcBulk[Today],
            SW_SiteSim->swcBulk_wiltpt,
            SW_SiteSim->slWeight100,
            n_layers
        );

        s->ddd5C30bar000to100cm += metric_DDD(
            SW_WeatherSim->temp_avg,
            5.,
            0.,
            0.,
            v->swcBulk[Today],
            SW_SiteSim->baseSWC30bar,
            SW_SiteSim->slWeight100,
            n_layers
        );
        s->wdd5C15bar000to100cm += metric_WDD(
            SW_WeatherSim->temp_avg,
            5.,
            0.,
            0.,
            v->swcBulk[Today],
            SW_SiteSim->swcBulk_wiltpt,
            SW_SiteSim->slWeight100,
            n_layers
        );
        s->wet15bar000to100cm += metric_WetDay(
            v->swcBulk[Today],
            SW_SiteSim->swcBulk_wiltpt,
            SW_SiteSim->slWeight100,
            n_layers
        );
        break;

    case eSW_DerivedAvg:
        s->swa30bar000to020cm += metric_totalSWA(
            v->swcBulk[Today],
            SW_SiteSim->baseSWC30bar,
            SW_SiteSim->slWeight000to020,
            n_layers
        );
        s->swa30bar020to060cm += metric_totalSWA(
            v->swcBulk[Today],
            SW_SiteSim->baseSWC30bar,
            SW_SiteSim->slWeight020to060,
            n_layers
        );
        s->swa30bar060toMAXcm += metric_totalSWA(
            v->swcBulk[Today],
            SW_SiteSim->baseSWC30bar,
            SW_SiteSim->slWeight060toMAX,
            n_layers
        );

        s->swa30bar000to100cm += metric_totalSWA(
            v->swcBulk[Today],
            SW_SiteSim->baseSWC30bar,
            SW_SiteSim->slWeight100,
            n_layers
        );
        s->swa39bar000to100cm += metric_totalSWA(
            v->swcBulk[Today],
            SW_SiteSim->baseSWC39bar,
            SW_SiteSim->slWeight100,
            n_layers
        );
        break;

    default:
        LogError(
            LogInfo, LOGERROR, "PGMR: Invalid key in sumof_swc(%s)", key2str[k]
        );
        break;
    }
}

/** separates the task of obtaining a periodic average.
no need to average days, so this should never be
called with eSW_Day.

Enter this routine just after the summary period
is completed, so the current week and month will be
one greater than the period being summarized.

@param[in,out] sw Comprehensive struct of type SW_RUN containing
    all information in the simulation.
@param[in] OutDom Struct of type SW_OUT_DOM that holds output
    information that do not change throughout simulation runs
@param[in] otyp Identifies the current module/object
@param[in] pd Time period in simulation output (day/week/month/season/year)
@param[out] LogInfo Holds information on warnings and errors
*/
static void average_for(
    SW_RUN *sw,
    SW_OUT_DOM *OutDom,
    ObjType otyp,
    OutPeriod pd,
    LOG_INFO *LogInfo
) {

    double div = 0.; /* if sumtype=AVG, days in period; if sumtype=SUM, 1 */
    LyrIndex i;
    int k;
    int j;
    LyrIndex n_layers = sw->RunIn.SiteRunIn.n_layers;
    LyrIndex n_evap_layers = sw->SiteSim.n_evap_lyrs;
    TimeInt doy = sw->ModelSim->doy;
    TimeInt lastDoy = sw->ModelSim->lastdoy;

    if (otyp == eVES) {
        return;
    }

    // carefully aggregate for specific time period and aggregation type
    // (mean, sum, final value)
    ForEachOutKey(k) {
        if (!OutDom->use[k] || OutDom->myobj[k] != otyp) {
            continue;
        }

        if (OutDom->sumtype[k] == eSW_Sum) {
            div = 1.; /* `div` is 1 if aggregation is `sum` */
        } else {

            /* Determine value of `div` if aggregation is `mean` */
            switch (pd) {
            case eSW_Week:
                /* Output produced only for complete weeks or at end of year */
                div = (doy == lastDoy) ? (lastDoy - 1) % WKDAYS + 1 : WKDAYS;
                break;

            case eSW_Month:
                /* Output produced only for complete months */
                div = Time_days_in_month(
                    sw->ModelSim->month, sw->ModelSim->days_in_month
                );
                break;

            case eSW_Season:
                div = Time_get_days_in_season(
                    sw->ModelSim->season, sw->ModelSim->year
                );
                break;

            case eSW_Year:
                /* Output produced only for complete years */
                div = Time_get_lastdoy_y(sw->ModelSim->year);
                break;

            default:
                LogError(
                    LogInfo,
                    LOGERROR,
                    "Programmer: Invalid period in average_for()."
                );
                return; // Exit function prematurely due to error
                break;
            } /* end switch(pd) */
        }

        /* notice that all valid keys are in this switch */
        switch (k) {

        case eSW_Temp:
            sw->weath_p_oagg[pd].temp_max = sw->weath_p_accu[pd].temp_max / div;
            sw->weath_p_oagg[pd].temp_min = sw->weath_p_accu[pd].temp_min / div;
            sw->weath_p_oagg[pd].temp_avg = sw->weath_p_accu[pd].temp_avg / div;
            sw->weath_p_oagg[pd].surfaceAvg =
                sw->weath_p_accu[pd].surfaceAvg / div;
            sw->weath_p_oagg[pd].surfaceMax =
                sw->weath_p_accu[pd].surfaceMax / div;
            sw->weath_p_oagg[pd].surfaceMin =
                sw->weath_p_accu[pd].surfaceMin / div;
            break;

        case eSW_Precip:
            sw->weath_p_oagg[pd].ppt = sw->weath_p_accu[pd].ppt / div;
            sw->weath_p_oagg[pd].rain = sw->weath_p_accu[pd].rain / div;
            sw->weath_p_oagg[pd].snow = sw->weath_p_accu[pd].snow / div;
            sw->weath_p_oagg[pd].snowmelt = sw->weath_p_accu[pd].snowmelt / div;
            sw->weath_p_oagg[pd].snowloss = sw->weath_p_accu[pd].snowloss / div;
            break;

        case eSW_SoilInf:
            sw->weath_p_oagg[pd].soil_inf = sw->weath_p_accu[pd].soil_inf / div;
            break;

        case eSW_Runoff:
            sw->weath_p_oagg[pd].snowRunoff =
                sw->weath_p_accu[pd].snowRunoff / div;
            sw->weath_p_oagg[pd].surfaceRunoff =
                sw->weath_p_accu[pd].surfaceRunoff / div;
            sw->weath_p_oagg[pd].surfaceRunon =
                sw->weath_p_accu[pd].surfaceRunon / div;
            break;

        case eSW_SoilTemp:
            ForEachSoilLayer(i, n_layers) {
                sw->sw_p_oagg[pd].avgLyrTemp[i] =
                    (OutDom->sumtype[k] == eSW_Fnl) ?
                        sw->SoilWatSim.avgLyrTemp[i] :
                        sw->sw_p_accu[pd].avgLyrTemp[i] / div;
                sw->sw_p_oagg[pd].maxLyrTemperature[i] =
                    (OutDom->sumtype[k] == eSW_Fnl) ?
                        sw->SoilWatSim.maxLyrTemperature[i] :
                        sw->sw_p_accu[pd].maxLyrTemperature[i] / div;
                sw->sw_p_oagg[pd].minLyrTemperature[i] =
                    (OutDom->sumtype[k] == eSW_Fnl) ?
                        sw->SoilWatSim.minLyrTemperature[i] :
                        sw->sw_p_accu[pd].minLyrTemperature[i] / div;
            }
            break;

        case eSW_Frozen:
            ForEachSoilLayer(i, n_layers) {
                sw->sw_p_oagg[pd].lyrFrozen[i] =
                    (OutDom->sumtype[k] == eSW_Fnl) ?
                        sw->SoilWatSim.lyrFrozen[i] :
                        sw->sw_p_accu[pd].lyrFrozen[i] / div;
            }
            break;

        case eSW_VWCBulk:
            /* vwcBulk at this point is identical to swcBulk */
            ForEachSoilLayer(i, n_layers) {
                sw->sw_p_oagg[pd].vwcBulk[i] =
                    (OutDom->sumtype[k] == eSW_Fnl) ?
                        sw->SoilWatSim.swcBulk[Today][i] :
                        sw->sw_p_accu[pd].vwcBulk[i] / div;
            }
            break;

        case eSW_VWCMatric:
            /* vwcMatric at this point is identical to swcBulk */
            ForEachSoilLayer(i, n_layers) {
                sw->sw_p_oagg[pd].vwcMatric[i] =
                    (OutDom->sumtype[k] == eSW_Fnl) ?
                        sw->SoilWatSim.swcBulk[Today][i] :
                        sw->sw_p_accu[pd].vwcMatric[i] / div;
            }
            break;

        case eSW_SWCBulk:
            ForEachSoilLayer(i, n_layers) {
                sw->sw_p_oagg[pd].swcBulk[i] =
                    (OutDom->sumtype[k] == eSW_Fnl) ?
                        sw->SoilWatSim.swcBulk[Today][i] :
                        sw->sw_p_accu[pd].swcBulk[i] / div;
            }
            break;

        case eSW_SWPMatric:
            /* swpMatric at this point is identical to swcBulk */
            ForEachSoilLayer(i, n_layers) {
                sw->sw_p_oagg[pd].swpMatric[i] =
                    (OutDom->sumtype[k] == eSW_Fnl) ?
                        sw->SoilWatSim.swcBulk[Today][i] :
                        sw->sw_p_accu[pd].swpMatric[i] / div;
            }
            break;

        case eSW_SWABulk:
            ForEachSoilLayer(i, n_layers) {
                sw->sw_p_oagg[pd].swaBulk[i] =
                    (OutDom->sumtype[k] == eSW_Fnl) ?
                        fmax(
                            sw->SoilWatSim.swcBulk[Today][i] -
                                sw->SiteSim.swcBulk_wiltpt[i],
                            0.
                        ) :
                        sw->sw_p_accu[pd].swaBulk[i] / div;
            }
            break;

        case eSW_SWAMatric:
            /* swaMatric at this point is identical to swaBulk */
            ForEachSoilLayer(i, n_layers) {
                sw->sw_p_oagg[pd].swaMatric[i] =
                    (OutDom->sumtype[k] == eSW_Fnl) ?
                        fmax(
                            sw->SoilWatSim.swcBulk[Today][i] -
                                sw->SiteSim.swcBulk_wiltpt[i],
                            0.
                        ) :
                        sw->sw_p_accu[pd].swaMatric[i] / div;
            }
            break;

        case eSW_SWA:
            ForEachSoilLayer(i, n_layers) {
                ForEachVegType(j) {
                    sw->sw_p_oagg[pd].SWA_VegType[j][i] =
                        (OutDom->sumtype[k] == eSW_Fnl) ?
                            sw->SoilWatSim.dSWA_repartitioned_sum[j][i] :
                            sw->sw_p_accu[pd].SWA_VegType[j][i] / div;
                }
            }
            break;

        case eSW_DeepSWC:
            // deepest percolation == deep drainage
            sw->sw_p_oagg[pd].deep =
                (OutDom->sumtype[k] == eSW_Fnl) ?
                    sw->SoilWatSim.drain[sw->SiteSim.deep_lyr] :
                    sw->sw_p_accu[pd].deep / div;
            break;

        case eSW_SurfaceWater:
            sw->sw_p_oagg[pd].surfaceWater =
                sw->sw_p_accu[pd].surfaceWater / div;
            break;

        case eSW_Transp:
            ForEachSoilLayer(i, n_layers) {
                sw->sw_p_oagg[pd].transp_total[i] =
                    sw->sw_p_accu[pd].transp_total[i] / div;
                ForEachVegType(j) {
                    sw->sw_p_oagg[pd].transp[j][i] =
                        sw->sw_p_accu[pd].transp[j][i] / div;
                }
            }
            break;

        case eSW_EvapSoil:
            ForEachEvapLayer(i, n_evap_layers) {
                sw->sw_p_oagg[pd].evap_baresoil[i] =
                    sw->sw_p_accu[pd].evap_baresoil[i] / div;
            }
            break;

        case eSW_EvapSurface:
            sw->sw_p_oagg[pd].total_evap = sw->sw_p_accu[pd].total_evap / div;
            ForEachVegType(j) {
                sw->sw_p_oagg[pd].evap_veg[j] =
                    sw->sw_p_accu[pd].evap_veg[j] / div;
            }
            sw->sw_p_oagg[pd].litter_evap = sw->sw_p_accu[pd].litter_evap / div;
            sw->sw_p_oagg[pd].surfaceWater_evap =
                sw->sw_p_accu[pd].surfaceWater_evap / div;
            break;

        case eSW_Interception:
            sw->sw_p_oagg[pd].total_int = sw->sw_p_accu[pd].total_int / div;
            ForEachVegType(j) {
                sw->sw_p_oagg[pd].int_veg[j] =
                    sw->sw_p_accu[pd].int_veg[j] / div;
            }
            sw->sw_p_oagg[pd].litter_int = sw->sw_p_accu[pd].litter_int / div;
            break;

        case eSW_AET:
            sw->sw_p_oagg[pd].aet = sw->sw_p_accu[pd].aet / div;
            sw->sw_p_oagg[pd].tran = sw->sw_p_accu[pd].tran / div;
            sw->sw_p_oagg[pd].esoil = sw->sw_p_accu[pd].esoil / div;
            sw->sw_p_oagg[pd].ecnw = sw->sw_p_accu[pd].ecnw / div;
            sw->sw_p_oagg[pd].esurf = sw->sw_p_accu[pd].esurf / div;
            // sw->sw_p_oagg[pd].esnow = sw->sw_p_accu[pd].esnow
            // / div;
            break;

        case eSW_LyrDrain:
            for (i = 0; i < n_layers; i++) {
                sw->sw_p_oagg[pd].lyrdrain[i] =
                    sw->sw_p_accu[pd].lyrdrain[i] / div;
            }
            break;

        case eSW_HydRed:
            ForEachSoilLayer(i, n_layers) {
                sw->sw_p_oagg[pd].hydred_total[i] =
                    sw->sw_p_accu[pd].hydred_total[i] / div;
                ForEachVegType(j) {
                    sw->sw_p_oagg[pd].hydred[j][i] =
                        sw->sw_p_accu[pd].hydred[j][i] / div;
                }
            }
            break;

        case eSW_PET:
            sw->sw_p_oagg[pd].pet = sw->sw_p_accu[pd].pet / div;
            sw->sw_p_oagg[pd].H_oh = sw->sw_p_accu[pd].H_oh / div;
            sw->sw_p_oagg[pd].H_ot = sw->sw_p_accu[pd].H_ot / div;
            sw->sw_p_oagg[pd].H_gh = sw->sw_p_accu[pd].H_gh / div;
            sw->sw_p_oagg[pd].H_gt = sw->sw_p_accu[pd].H_gt / div;
            break;

        case eSW_EnergyAvg:
            sw->sw_p_oagg[pd].surfaceAlbedo =
                sw->sw_p_accu[pd].surfaceAlbedo / div;
            break;

        case eSW_WetDays:
            ForEachSoilLayer(i, n_layers) sw->sw_p_oagg[pd].wetdays[i] =
                sw->sw_p_accu[pd].wetdays[i] / div;
            break;

        case eSW_SnowPack:
            sw->sw_p_oagg[pd].snowpack = sw->sw_p_accu[pd].snowpack / div;
            sw->sw_p_oagg[pd].snowdepth = sw->sw_p_accu[pd].snowdepth / div;
            break;

        case eSW_Estab:
            /* do nothing, no averaging required */

        case eSW_CO2Effects:
            /* do nothing, no averaging required */
            break;

        case eSW_Biomass:
            ForEachVegType(i) {
                sw->vp_p_oagg[pd].veg.biomass_inveg[i] =
                    sw->vp_p_accu[pd].veg.biomass_inveg[i] / div;

                sw->vp_p_oagg[pd].veg.litter_inveg[i] =
                    sw->vp_p_accu[pd].veg.litter_inveg[i] / div;

                sw->vp_p_oagg[pd].veg.biolive_inveg[i] =
                    sw->vp_p_accu[pd].veg.biolive_inveg[i] / div;
            }

            sw->vp_p_oagg[pd].biomass_total =
                sw->vp_p_accu[pd].biomass_total / div;
            sw->vp_p_oagg[pd].litter_total =
                sw->vp_p_accu[pd].litter_total / div;
            sw->vp_p_oagg[pd].biolive_total =
                sw->vp_p_accu[pd].biolive_total / div;
            sw->vp_p_oagg[pd].LAI = sw->vp_p_accu[pd].LAI / div;
            break;

        case eSW_DerivedSum:
            sw->sw_p_oagg[pd].cwd = sw->sw_p_accu[pd].cwd / div;
            sw->sw_p_oagg[pd].ddd5C0SWE30bar000to100cm =
                sw->sw_p_accu[pd].ddd5C0SWE30bar000to100cm / div;
            sw->sw_p_oagg[pd].wdd5C0SWE15bar000to100cm =
                sw->sw_p_accu[pd].wdd5C0SWE15bar000to100cm / div;

            sw->sw_p_oagg[pd].ddd5C30bar000to100cm =
                sw->sw_p_accu[pd].ddd5C30bar000to100cm / div;
            sw->sw_p_oagg[pd].wdd5C15bar000to100cm =
                sw->sw_p_accu[pd].wdd5C15bar000to100cm / div;
            sw->sw_p_oagg[pd].wet15bar000to100cm =
                sw->sw_p_accu[pd].wet15bar000to100cm / div;
            break;

        case eSW_DerivedAvg:
            sw->sw_p_oagg[pd].swa30bar000to020cm =
                sw->sw_p_accu[pd].swa30bar000to020cm / div;
            sw->sw_p_oagg[pd].swa30bar020to060cm =
                sw->sw_p_accu[pd].swa30bar020to060cm / div;
            sw->sw_p_oagg[pd].swa30bar060toMAXcm =
                sw->sw_p_accu[pd].swa30bar060toMAXcm / div;

            sw->sw_p_oagg[pd].swa30bar000to100cm =
                sw->sw_p_accu[pd].swa30bar000to100cm / div;
            sw->sw_p_oagg[pd].swa39bar000to100cm =
                sw->sw_p_accu[pd].swa39bar000to100cm / div;
            break;

        default:
            LogError(
                LogInfo,
                LOGERROR,
                "PGMR: Invalid key in average_for(%s)",
                key2str[k]
            );
            return; // Exit function prematurely due to error
        }

    } /* end ForEachKey */
}

static void collect_sums(
    SW_RUN *sw,
    SW_OUT_DOM *OutDom,
    ObjType otyp,
    OutPeriod op,
    LOG_INFO *LogInfo
) {
    int i;
    int k;
    Bool use_help;
    Bool use_KeyPeriodCombo;

    // call `sumof_XXX` for each output key x output period combination
    // for those output keys that belong to the output type `otyp` (eSWC, eWTH,
    // eVES, eVPD)
    ForEachOutKey(k) {
        if (otyp != OutDom->myobj[k] || !OutDom->use[k]) {
            continue;
        }

        /* determine whether output period op is active for current output key k
         */
        use_KeyPeriodCombo = swFALSE;
        for (i = 0; i < OutDom->used_OUTNPERIODS; i++) {
            use_help = (Bool) (op == OutDom->timeSteps[k][i]);

#ifdef STEPWAT
            use_help = (Bool) (use_help || op == OutDom->timeSteps_SXW[k][i]);
#endif

            if (use_help) {
                use_KeyPeriodCombo = swTRUE;
                break;
            }
        }

        if (use_KeyPeriodCombo) {
            switch (otyp) {
            case eSWC:
                sumof_swc(
                    &sw->SoilWatSim,
                    &sw->sw_p_accu[op],
                    (OutKey) k,
                    &sw->SiteSim,
                    &sw->WeatherSim,
                    sw->RunIn.SiteRunIn.n_layers,
                    LogInfo
                );
                if (LogInfo->stopRun) {
                    return; // Exit function prematurely due to error
                }

                if (op == eSW_Day) {
                    sw->sw_p_oagg[op] = sw->sw_p_accu[op];
                }
                break;

            case eWTH:
                sumof_wth(
                    &sw->WeatherSim, &sw->weath_p_accu[op], (OutKey) k, LogInfo
                );
                if (LogInfo->stopRun) {
                    return; // Exit function prematurely due to error
                }

                if (op == eSW_Day) {
                    sw->weath_p_oagg[op] = sw->weath_p_accu[op];
                }
                break;
            case eVES:
                if (op == eSW_Year) {
                    sumof_ves(
                        &sw->VegEstabSim, &sw->ves_p_accu[eSW_Year], (OutKey) k
                    ); /* yearly, y'see */
                }
                break;

            case eVPD:
                sumof_vpd(
                    &sw->vp_p_accu[op],
                    &sw->RunIn.VegProdRunIn.veg,
                    &sw->VegProdSim.veg,
                    (OutKey) k,
                    sw->ModelSim->doy,
                    LogInfo
                );
                if (LogInfo->stopRun) {
                    return; // Exit function prematurely due to error
                }

                if (op == eSW_Day) {
                    sw->vp_p_oagg[op] = sw->vp_p_accu[op];
                }
                break;

            default:
                break;
            }
        }

    } /* end ForEachOutKey */
}


#ifdef STEPWAT
static void set_SXWrequests_helper(
    SW_OUT_DOM *OutDom,
    OutKey k,
    OutPeriod pd,
    OutSum aggfun,
    const char *str,
    LOG_INFO *LogInfo
) {
    Bool warn = OutDom->use[k];

    OutDom->timeSteps_SXW[k][0] = pd;
    OutDom->use[k] = swTRUE;

    if (OutDom->sumtype[k] != aggfun) {
        if (warn && OutDom->sumtype[k] != eSW_Off) {
            LogError(
                LogInfo,
                LOGWARN,
                "STEPWAT2 requires %s of %s, "
                "but this is currently set to '%s': changed to '%s'.",
                styp2str[aggfun],
                str,
                styp2str[OutDom->sumtype[k]],
                styp2str[aggfun]
            );
        }

        OutDom->sumtype[k] = aggfun;
    }
}
#endif


/* =================================================== */
/*             Global Function Definitions             */
/* --------------------------------------------------- */


/**
@brief Tally for which output time periods at least one output key/type
    is active

@param[in,out] OutDom Struct of type SW_OUT_DOM that holds output
    information that do not change throughout simulation runs

@sideeffect Uses global variables SW_Output.use and timeSteps to set
    elements of use_OutPeriod
*/
void find_OutPeriods_inUse(SW_OUT_DOM *OutDom) {
    OutPeriod p;
    unsigned int k;
    unsigned int i;
    unsigned int timeStepInd;

    ForEachOutPeriod(p) { OutDom->use_OutPeriod[p] = swFALSE; }

    ForEachOutKey(k) {
        for (i = 0; i < OutDom->used_OUTNPERIODS; i++) {
            if (OutDom->use[k]) {
                if (OutDom->timeSteps[k][i] != eSW_NoTime) {
                    timeStepInd = OutDom->timeSteps[k][i];

                    OutDom->use_OutPeriod[timeStepInd] = swTRUE;
                }
            }
        }
    }
}

/** Determine whether output period `pd` is active for output key `k`
 */
Bool has_OutPeriod_inUse(
    OutPeriod pd,
    OutKey k,
    IntUS used_OUTNPERIODS,
    OutPeriod timeSteps[][SW_OUTNPERIODS]
) {
    int i;
    Bool has_timeStep = swFALSE;

    for (i = 0; i < used_OUTNPERIODS; i++) {
        has_timeStep = (Bool) (has_timeStep || timeSteps[k][i] == pd);
    }

    return has_timeStep;
}

#ifdef STEPWAT
/** Determine whether output period `pd` is active for output key `k` while
    accounting for output needs of `SXW`
*/
Bool has_OutPeriod_inUse2(OutPeriod pd, OutKey k, SW_OUT_DOM *OutDom) {
    int i;
    Bool has_timeStep2 = has_OutPeriod_inUse(
        pd, k, OutDom->used_OUTNPERIODS, OutDom->timeSteps_SXW
    );

    if (!has_timeStep2) {
        for (i = 0; i < OutDom->used_OUTNPERIODS; i++) {
            has_timeStep2 =
                (Bool) (has_timeStep2 || OutDom->timeSteps_SXW[k][i] == pd);
        }
    }

    return has_timeStep2;
}

/**
@brief Specify the output requirements so that the correct values are
passed in-memory via `SXW` to STEPWAT2

These must match with STEPWAT2's `struct stepwat_st`.
Currently implemented:
    * monthly summed transpiration
    * monthly mean bulk soil water content
    * annual and monthly mean air temperature
    * annual and monthly precipitation sum
    * annual sum of AET

@sideeffect Sets elements of `timeSteps_SXW`, updates
`used_OUTNPERIODS`, and adjusts variables `use`, `sumtype` (with a warning),
 of `SW_Output`.
*/
void SW_OUT_set_SXWrequests(SW_OUT_DOM *OutDom, LOG_INFO *LogInfo) {
    // Update `used_OUTNPERIODS`:
    // SXW uses up to 2 time periods for the same output key: monthly and yearly
    OutDom->used_OUTNPERIODS = MAX(2, OutDom->used_OUTNPERIODS);

    // STEPWAT2 requires monthly summed transpiration
    set_SXWrequests_helper(
        OutDom, eSW_Transp, eSW_Month, eSW_Sum, "monthly transpiration", LogInfo
    );
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }

    // STEPWAT2 requires monthly mean bulk soil water content
    set_SXWrequests_helper(
        OutDom,
        eSW_SWCBulk,
        eSW_Month,
        eSW_Avg,
        "monthly bulk soil water content",
        LogInfo
    );
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }

    // STEPWAT2 requires annual and monthly mean air temperature
    set_SXWrequests_helper(
        OutDom,
        eSW_Temp,
        eSW_Month,
        eSW_Avg,
        "annual and monthly air temperature",
        LogInfo
    );
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }
    OutDom->timeSteps_SXW[eSW_Temp][1] = eSW_Year;

    // STEPWAT2 requires annual and monthly precipitation sum
    set_SXWrequests_helper(
        OutDom,
        eSW_Precip,
        eSW_Month,
        eSW_Sum,
        "annual and monthly precipitation",
        LogInfo
    );
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }
    OutDom->timeSteps_SXW[eSW_Precip][1] = eSW_Year;

    // STEPWAT2 requires annual sum of AET
    set_SXWrequests_helper(
        OutDom, eSW_AET, eSW_Year, eSW_Sum, "annual AET", LogInfo
    );
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }
}
#endif

/**
@brief Initialize all possible pointers in the struct SW_OUT_RUN to NULL

@param[out] OutRun Struct of type SW_OUT_RUN that holds output
    information that may change throughout simulation runs
@param[out] SW_PathOutputs Struct of type SW_PATH_OUTPUTS which
    holds basic information about output files and values
*/
void SW_OUT_init_ptrs(SW_OUT_RUN *OutRun, SW_PATH_OUTPUTS *SW_PathOutputs) {
    int pd;

    ForEachOutPeriod(pd) {
#if defined(SW_OUTTEXT)
        if (!isnull(SW_PathOutputs)) {
            SW_PathOutputs->fp_reg[pd] = NULL;
            SW_PathOutputs->fp_soil[pd] = NULL;
        }
#endif

#if defined(STEPWAT)
        if (!isnull(SW_PathOutputs)) {
            SW_PathOutputs->fp_reg_agg[pd] = NULL;
            SW_PathOutputs->fp_soil_agg[pd] = NULL;
        }
#endif
    }

#if defined(SW_OUTARRAY)
    int key;

    ForEachOutKey(key) {
        for (pd = eSW_Day; pd <= eSW_Year; pd++) {
            if (!isnull(OutRun)) {
                OutRun->p_OUT[key][pd] = NULL;
                OutRun->nP_OUT[key][pd] = 0;
            }
#if defined(STEPWAT)
            if (!isnull(OutRun)) {
                OutRun->p_OUTsd[key][pd] = NULL;
            }
#elif defined(SWNETCDF)
            if (!isnull(SW_PathOutputs)) {
                SW_PathOutputs->ncOutFiles[key][pd] = NULL;
                SW_PathOutputs->ncOutVarIDs[key] = NULL;
                SW_PathOutputs->outTimeSizes[pd] = NULL;
            }
#endif

#if !defined(SWNETCDF)
            (void) SW_PathOutputs;
#endif
        }
    }
#else
    (void) OutRun;
#endif
}

void SW_OUTDOM_init_ptrs(SW_OUT_DOM *OutDom) {
    int key;
    int column;

    ForEachOutKey(key) {
        for (column = 0; column < SW_NOUTCOLS; column++) {
            OutDom->colnames_OUT[key][column] = NULL;
        }
    }

#ifdef RSOILWAT
    ForEachOutKey(key) { OutDom->outfile[key] = NULL; }
#endif

#if defined(SWNETCDF)
    SW_NCOUT_init_ptrs(&OutDom->netCDFOutput);
#endif
}

/**
 * @brief Initialize output values that live in the domain-level
 * (contained in SW_OUT_DOM)
 *
 * @param[out] OutDom OutDom Struct of type SW_OUT_DOM that holds output
 * information that do not change throughout simulation runs
 */
void SW_OUTDOM_construct(SW_OUT_DOM *OutDom) {

    int k;
    OutPeriod p;

    memset(OutDom, 0, sizeof(SW_OUT_DOM));

    OutDom->print_SW_Output = swTRUE;

#if defined(SWNETCDF)
    // Set default values of optional inputs (they are not all zero)
    SW_NCOUT_init_ptrs(&OutDom->netCDFOutput);
#endif

#if defined(SW_OUTARRAY)
    ForEachOutKey(k) {
        ForEachOutPeriod(p) { OutDom->nrow_OUT[k][p] = 0; }
    }
#endif

    /* attach the printing functions for each output
     * quantity to the appropriate element in the
     * output structure.  Using a loop makes it convenient
     * to simply add a line as new quantities are
     * implemented and leave the default case for every
     * thing else.
     */
    ForEachOutKey(k) {
        ForEachOutPeriod(p) {
            OutDom->timeSteps[k][p] = eSW_NoTime;

#ifdef STEPWAT
            OutDom->timeSteps_SXW[k][p] = eSW_NoTime;
#endif
        }

        // default values for `SW_Output`:
        OutDom->use[k] = swFALSE;
        OutDom->mykey[k] = (OutKey) k;
        OutDom->myobj[k] = key2obj[k];
        OutDom->sumtype[k] = eSW_Off;
        OutDom->has_sl[k] = has_key_soillayers((OutKey) k);

        // assign `get_XXX` functions
        switch (k) {
        case eSW_Temp:
#if defined(SW_OUTTEXT)
            OutDom->pfunc_text[k] =
                (void (*)(OutPeriod, SW_RUN *, LOG_INFO *)) get_temp_text;
#endif
#if defined(RSOILWAT) || defined(SWNETCDF)
            OutDom->pfunc_mem[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *)) get_temp_mem;
#elif defined(STEPWAT)
            OutDom->pfunc_agg[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_temp_agg;
            OutDom->pfunc_SXW[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_temp_SXW;
#endif
            break;

        case eSW_Precip:
#if defined(SW_OUTTEXT)
            OutDom->pfunc_text[k] =
                (void (*)(OutPeriod, SW_RUN *, LOG_INFO *)) get_precip_text;
#endif
#if defined(RSOILWAT) || defined(SWNETCDF)
            OutDom->pfunc_mem[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *)) get_precip_mem;
#elif defined(STEPWAT)
            OutDom->pfunc_agg[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_precip_agg;
            OutDom->pfunc_SXW[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_precip_SXW;
#endif
            break;

        case eSW_VWCBulk:
#if defined(SW_OUTTEXT)
            OutDom->pfunc_text[k] =
                (void (*)(OutPeriod, SW_RUN *, LOG_INFO *)) get_vwcBulk_text;
#endif
#if defined(RSOILWAT) || defined(SWNETCDF)
            OutDom->pfunc_mem[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *)) get_vwcBulk_mem;
#elif defined(STEPWAT)
            OutDom->pfunc_agg[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_vwcBulk_agg;
            OutDom->pfunc_SXW[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_none_outarray;
#endif
            break;

        case eSW_VWCMatric:
#if defined(SW_OUTTEXT)
            OutDom->pfunc_text[k] =
                (void (*)(OutPeriod, SW_RUN *, LOG_INFO *)) get_vwcMatric_text;
#endif
#if defined(RSOILWAT) || defined(SWNETCDF)
            OutDom->pfunc_mem[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *)) get_vwcMatric_mem;
#elif defined(STEPWAT)
            OutDom->pfunc_agg[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_vwcMatric_agg;
            OutDom->pfunc_SXW[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_none_outarray;
#endif
            break;

        case eSW_SWCBulk:
#if defined(SW_OUTTEXT)
            OutDom->pfunc_text[k] =
                (void (*)(OutPeriod, SW_RUN *, LOG_INFO *)) get_swcBulk_text;
#endif
#if defined(RSOILWAT) || defined(SWNETCDF)
            OutDom->pfunc_mem[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *)) get_swcBulk_mem;
#elif defined(STEPWAT)
            OutDom->pfunc_agg[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_swcBulk_agg;
            OutDom->pfunc_SXW[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_swcBulk_SXW;
#endif
            break;

        case eSW_SWPMatric:
#if defined(SW_OUTTEXT)
            OutDom->pfunc_text[k] =
                (void (*)(OutPeriod, SW_RUN *, LOG_INFO *)) get_swpMatric_text;
#endif
#if defined(RSOILWAT) || defined(SWNETCDF)
            OutDom->pfunc_mem[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *)) get_swpMatric_mem;
#elif defined(STEPWAT)
            OutDom->pfunc_agg[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_swpMatric_agg;
            OutDom->pfunc_SXW[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_none_outarray;
#endif
            break;

        case eSW_SWABulk:
#if defined(SW_OUTTEXT)
            OutDom->pfunc_text[k] =
                (void (*)(OutPeriod, SW_RUN *, LOG_INFO *)) get_swaBulk_text;
#endif
#if defined(RSOILWAT) || defined(SWNETCDF)
            OutDom->pfunc_mem[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *)) get_swaBulk_mem;
#elif defined(STEPWAT)
            OutDom->pfunc_agg[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_swaBulk_agg;
            OutDom->pfunc_SXW[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_none_outarray;
#endif
            break;

        case eSW_SWAMatric:
#if defined(SW_OUTTEXT)
            OutDom->pfunc_text[k] =
                (void (*)(OutPeriod, SW_RUN *, LOG_INFO *)) get_swaMatric_text;
#endif
#if defined(RSOILWAT) || defined(SWNETCDF)
            OutDom->pfunc_mem[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *)) get_swaMatric_mem;
#elif defined(STEPWAT)
            OutDom->pfunc_agg[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_swaMatric_agg;
            OutDom->pfunc_SXW[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_none_outarray;
#endif
            break;

        case eSW_SWA:
#if defined(SW_OUTTEXT)
            OutDom->pfunc_text[k] =
                (void (*)(OutPeriod, SW_RUN *, LOG_INFO *)) get_swa_text;
#endif
#if defined(RSOILWAT) || defined(SWNETCDF)
            OutDom->pfunc_mem[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *)) get_swa_mem;
#elif defined(STEPWAT)
            OutDom->pfunc_agg[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_swa_agg;
            OutDom->pfunc_SXW[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_none_outarray;
#endif
            break;

        case eSW_SurfaceWater:
#if defined(SW_OUTTEXT)
            OutDom->pfunc_text[k] = (void (*)(OutPeriod, SW_RUN *, LOG_INFO *)
            ) get_surfaceWater_text;
#endif
#if defined(RSOILWAT) || defined(SWNETCDF)
            OutDom->pfunc_mem[k] = (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *)
            ) get_surfaceWater_mem;
#elif defined(STEPWAT)
            OutDom->pfunc_agg[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_surfaceWater_agg;
            OutDom->pfunc_SXW[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_none_outarray;
#endif
            break;

        case eSW_Runoff:
#if defined(SW_OUTTEXT)
            OutDom->pfunc_text[k] = (void (*)(OutPeriod, SW_RUN *, LOG_INFO *)
            ) get_runoffrunon_text;
#endif
#if defined(RSOILWAT) || defined(SWNETCDF)
            OutDom->pfunc_mem[k] = (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *)
            ) get_runoffrunon_mem;
#elif defined(STEPWAT)
            OutDom->pfunc_agg[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_runoffrunon_agg;
            OutDom->pfunc_SXW[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_none_outarray;
#endif
            break;

        case eSW_Transp:
#if defined(SW_OUTTEXT)
            OutDom->pfunc_text[k] =
                (void (*)(OutPeriod, SW_RUN *, LOG_INFO *)) get_transp_text;
#endif
#if defined(RSOILWAT) || defined(SWNETCDF)
            OutDom->pfunc_mem[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *)) get_transp_mem;
#elif defined(STEPWAT)
            OutDom->pfunc_agg[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_transp_agg;
            OutDom->pfunc_SXW[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_transp_SXW;
#endif
            break;

        case eSW_EvapSoil:
#if defined(SW_OUTTEXT)
            OutDom->pfunc_text[k] =
                (void (*)(OutPeriod, SW_RUN *, LOG_INFO *)) get_evapSoil_text;
#endif
#if defined(RSOILWAT) || defined(SWNETCDF)
            OutDom->pfunc_mem[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *)) get_evapSoil_mem;
#elif defined(STEPWAT)
            OutDom->pfunc_agg[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_evapSoil_agg;
            OutDom->pfunc_SXW[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_none_outarray;
#endif
            break;

        case eSW_EvapSurface:
#if defined(SW_OUTTEXT)
            OutDom->pfunc_text[k] = (void (*)(OutPeriod, SW_RUN *, LOG_INFO *)
            ) get_evapSurface_text;
#endif
#if defined(RSOILWAT) || defined(SWNETCDF)
            OutDom->pfunc_mem[k] = (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *)
            ) get_evapSurface_mem;
#elif defined(STEPWAT)
            OutDom->pfunc_agg[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_evapSurface_agg;
            OutDom->pfunc_SXW[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_none_outarray;
#endif
            break;

        case eSW_Interception:
#if defined(SW_OUTTEXT)
            OutDom->pfunc_text[k] = (void (*)(OutPeriod, SW_RUN *, LOG_INFO *)
            ) get_interception_text;
#endif
#if defined(RSOILWAT) || defined(SWNETCDF)
            OutDom->pfunc_mem[k] = (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *)
            ) get_interception_mem;
#elif defined(STEPWAT)
            OutDom->pfunc_agg[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_interception_agg;
            OutDom->pfunc_SXW[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_none_outarray;
#endif
            break;

        case eSW_SoilInf:
#if defined(SW_OUTTEXT)
            OutDom->pfunc_text[k] =
                (void (*)(OutPeriod, SW_RUN *, LOG_INFO *)) get_soilinf_text;
#endif
#if defined(RSOILWAT) || defined(SWNETCDF)
            OutDom->pfunc_mem[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *)) get_soilinf_mem;
#elif defined(STEPWAT)
            OutDom->pfunc_agg[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_soilinf_agg;
            OutDom->pfunc_SXW[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_none_outarray;
#endif
            break;

        case eSW_LyrDrain:
#if defined(SW_OUTTEXT)
            OutDom->pfunc_text[k] =
                (void (*)(OutPeriod, SW_RUN *, LOG_INFO *)) get_lyrdrain_text;
#endif
#if defined(RSOILWAT) || defined(SWNETCDF)
            OutDom->pfunc_mem[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *)) get_lyrdrain_mem;
#elif defined(STEPWAT)
            OutDom->pfunc_agg[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_lyrdrain_agg;
            OutDom->pfunc_SXW[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_none_outarray;
#endif
            break;

        case eSW_HydRed:
#if defined(SW_OUTTEXT)
            OutDom->pfunc_text[k] =
                (void (*)(OutPeriod, SW_RUN *, LOG_INFO *)) get_hydred_text;
#endif
#if defined(RSOILWAT) || defined(SWNETCDF)
            OutDom->pfunc_mem[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *)) get_hydred_mem;
#elif defined(STEPWAT)
            OutDom->pfunc_agg[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_hydred_agg;
            OutDom->pfunc_SXW[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_none_outarray;
#endif
            break;

        case eSW_AET:
#if defined(SW_OUTTEXT)
            OutDom->pfunc_text[k] =
                (void (*)(OutPeriod, SW_RUN *, LOG_INFO *)) get_aet_text;
#endif
#if defined(RSOILWAT) || defined(SWNETCDF)
            OutDom->pfunc_mem[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *)) get_aet_mem;
#elif defined(STEPWAT)
            OutDom->pfunc_agg[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_aet_agg;
            OutDom->pfunc_SXW[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_aet_SXW;
#endif
            break;

        case eSW_PET:
#if defined(SW_OUTTEXT)
            OutDom->pfunc_text[k] =
                (void (*)(OutPeriod, SW_RUN *, LOG_INFO *)) get_pet_text;
#endif
#if defined(RSOILWAT) || defined(SWNETCDF)
            OutDom->pfunc_mem[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *)) get_pet_mem;
#elif defined(STEPWAT)
            OutDom->pfunc_agg[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_pet_agg;
            OutDom->pfunc_SXW[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_none_outarray;
#endif
            break;

        case eSW_WetDays:
#if defined(SW_OUTTEXT)
            OutDom->pfunc_text[k] =
                (void (*)(OutPeriod, SW_RUN *, LOG_INFO *)) get_wetdays_text;
#endif
#if defined(RSOILWAT) || defined(SWNETCDF)
            OutDom->pfunc_mem[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *)) get_wetdays_mem;
#elif defined(STEPWAT)
            OutDom->pfunc_agg[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_wetdays_agg;
            OutDom->pfunc_SXW[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_none_outarray;
#endif
            break;

        case eSW_SnowPack:
#if defined(SW_OUTTEXT)
            OutDom->pfunc_text[k] =
                (void (*)(OutPeriod, SW_RUN *, LOG_INFO *)) get_snowpack_text;
#endif
#if defined(RSOILWAT) || defined(SWNETCDF)
            OutDom->pfunc_mem[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *)) get_snowpack_mem;
#elif defined(STEPWAT)
            OutDom->pfunc_agg[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_snowpack_agg;
            OutDom->pfunc_SXW[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_none_outarray;
#endif
            break;

        case eSW_DeepSWC:
#if defined(SW_OUTTEXT)
            OutDom->pfunc_text[k] =
                (void (*)(OutPeriod, SW_RUN *, LOG_INFO *)) get_deepswc_text;
#endif
#if defined(RSOILWAT) || defined(SWNETCDF)
            OutDom->pfunc_mem[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *)) get_deepswc_mem;
#elif defined(STEPWAT)
            OutDom->pfunc_agg[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_deepswc_agg;
            OutDom->pfunc_SXW[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_none_outarray;
#endif
            break;

        case eSW_SoilTemp:
#if defined(SW_OUTTEXT)
            OutDom->pfunc_text[k] =
                (void (*)(OutPeriod, SW_RUN *, LOG_INFO *)) get_soiltemp_text;
#endif
#if defined(RSOILWAT) || defined(SWNETCDF)
            OutDom->pfunc_mem[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *)) get_soiltemp_mem;
#elif defined(STEPWAT)
            OutDom->pfunc_agg[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_soiltemp_agg;
            OutDom->pfunc_SXW[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_none_outarray;
#endif
            break;

        case eSW_Frozen:
#if defined(SW_OUTTEXT)
            OutDom->pfunc_text[k] =
                (void (*)(OutPeriod, SW_RUN *, LOG_INFO *)) get_frozen_text;
#endif
#if defined(RSOILWAT) || defined(SWNETCDF)
            OutDom->pfunc_mem[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *)) get_frozen_mem;
#elif defined(STEPWAT)
            OutDom->pfunc_agg[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_frozen_agg;
            OutDom->pfunc_SXW[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_none_outarray;
#endif
            break;

        case eSW_Estab:
#if defined(SW_OUTTEXT)
            OutDom->pfunc_text[k] =
                (void (*)(OutPeriod, SW_RUN *, LOG_INFO *)) get_estab_text;
#endif
#if defined(RSOILWAT) || defined(SWNETCDF)
            OutDom->pfunc_mem[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *)) get_estab_mem;
#elif defined(STEPWAT)
            OutDom->pfunc_agg[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_estab_agg;
            OutDom->pfunc_SXW[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_none_outarray;
#endif
            break;

        case eSW_CO2Effects:
#if defined(SW_OUTTEXT)
            OutDom->pfunc_text[k] =
                (void (*)(OutPeriod, SW_RUN *, LOG_INFO *)) get_co2effects_text;
#endif
#if defined(RSOILWAT) || defined(SWNETCDF)
            OutDom->pfunc_mem[k] = (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *)
            ) get_co2effects_mem;
#elif defined(STEPWAT)
            OutDom->pfunc_agg[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_co2effects_agg;
            OutDom->pfunc_SXW[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_none_outarray;
#endif
            break;

        case eSW_Biomass:
#if defined(SW_OUTTEXT)
            OutDom->pfunc_text[k] =
                (void (*)(OutPeriod, SW_RUN *, LOG_INFO *)) get_biomass_text;
#endif
#if defined(RSOILWAT) || defined(SWNETCDF)
            OutDom->pfunc_mem[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *)) get_biomass_mem;
#elif defined(STEPWAT)
            OutDom->pfunc_agg[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_biomass_agg;
            OutDom->pfunc_SXW[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_none_outarray;
#endif
            break;

        case eSW_DerivedSum:
#if defined(SW_OUTTEXT)
            OutDom->pfunc_text[k] =
                (void (*)(OutPeriod, SW_RUN *, LOG_INFO *)) get_derivedsum_text;
#endif
#if defined(RSOILWAT) || defined(SWNETCDF)
            OutDom->pfunc_mem[k] = (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *)
            ) get_derivedsum_mem;
#elif defined(STEPWAT)
            OutDom->pfunc_agg[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_derivedsum_agg;
            OutDom->pfunc_SXW[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_none_outarray;
#endif
            break;

        case eSW_DerivedAvg:
#if defined(SW_OUTTEXT)
            OutDom->pfunc_text[k] =
                (void (*)(OutPeriod, SW_RUN *, LOG_INFO *)) get_derivedavg_text;
#endif
#if defined(RSOILWAT) || defined(SWNETCDF)
            OutDom->pfunc_mem[k] = (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *)
            ) get_derivedavg_mem;
#elif defined(STEPWAT)
            OutDom->pfunc_agg[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_derivedavg_agg;
            OutDom->pfunc_SXW[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_none_outarray;
#endif
            break;

        case eSW_EnergyAvg:
#if defined(SW_OUTTEXT)
            OutDom->pfunc_text[k] =
                (void (*)(OutPeriod, SW_RUN *, LOG_INFO *)) get_energyavg_text;
#endif
#if defined(RSOILWAT) || defined(SWNETCDF)
            OutDom->pfunc_mem[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *)) get_energyavg_mem;
#elif defined(STEPWAT)
            OutDom->pfunc_agg[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_energyavg_agg;
            OutDom->pfunc_SXW[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_none_outarray;
#endif
            break;

        default:
#if defined(SW_OUTTEXT)
            OutDom->pfunc_text[k] =
                (void (*)(OutPeriod, SW_RUN *, LOG_INFO *)) get_none_text;
#endif
#if defined(RSOILWAT) || defined(SWNETCDF)
            OutDom->pfunc_mem[k] = (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *)
            ) get_none_outarray_mem;
#elif defined(STEPWAT)
            OutDom->pfunc_agg[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_none_outarray;
            OutDom->pfunc_SXW[k] =
                (void (*)(OutPeriod, SW_RUN *, SW_OUT_DOM *, LOG_INFO *)
                ) get_none_outarray;
#endif
            break;
        }
    } // end of loop across output keys
}

void SW_OUT_construct(
    Bool zeroOutStruct, SW_PATH_OUTPUTS *SW_PathOutputs, SW_OUT_RUN *OutRun
) {
    /* =================================================== */
#if defined(SW_OUTARRAY)
    int outKey;
#endif

    OutPeriod p;

    if (zeroOutStruct) {
        memset(OutRun, 0, sizeof(SW_OUT_RUN));
    }

#if defined(SW_OUTTEXT)
    ForEachOutPeriod(p) {
        SW_PathOutputs->make_soil[p] = swFALSE;
        SW_PathOutputs->make_regular[p] = swFALSE;
    }
#else
    /* Silence compiler */
    (void) SW_PathOutputs;
#endif

#if defined(SW_OUTARRAY)
    ForEachOutKey(outKey){ForEachOutPeriod(p){OutRun->irow_OUT[outKey][p] = 0;
#if defined(SWNETCDF)
    SW_PathOutputs->openOutFileIDs[outKey][p] = -1;
#endif
}
}

#else
    (void) OutRun;
#endif
}

void SW_OUT_deconstruct(Bool full_reset, const IntUS nOutVars[], SW_RUN *sw) {

#if defined(SW_OUTARRAY)
    if (full_reset && !isnull(sw->OutRun)) {
        SW_OUT_deconstruct_outarray(sw->OutRun);
    }
#else
    (void) sw;
    (void) full_reset;
#endif

#if defined(SWNETCDF)
    OutPeriod pd;
    unsigned int k;
    unsigned int file;
    IntUS var;

    if (!isnull(sw->SW_PathOutputs)) {
        ForEachOutKey(k) {
            ForEachOutPeriod(pd) {
                if (!isnull(sw->SW_PathOutputs->ncOutFiles[k][pd])) {
                    for (file = 0; file < sw->SW_PathOutputs->numOutFiles;
                         file++) {
                        if (!isnull(sw->SW_PathOutputs->ncOutFiles[k][pd][file]
                            )) {

                            free(sw->SW_PathOutputs->ncOutFiles[k][pd][file]);
                            sw->SW_PathOutputs->ncOutFiles[k][pd][file] = NULL;
                        }
                    }

                    free((void *) sw->SW_PathOutputs->ncOutFiles[k][pd]);
                    sw->SW_PathOutputs->ncOutFiles[k][pd] = NULL;
                }

                if (!isnull(sw->SW_PathOutputs->outTimeSizes[pd])) {
                    free((void *) sw->SW_PathOutputs->outTimeSizes[pd]);
                    sw->SW_PathOutputs->outTimeSizes[pd] = NULL;
                }
            }

            if (!isnull(sw->SW_PathOutputs->ncOutVarIDs[k])) {
                for (var = 0; var < nOutVars[k]; var++) {
                    if (!isnull(sw->SW_PathOutputs->ncOutVarIDs[k][var])) {
                        free((void *) sw->SW_PathOutputs->ncOutVarIDs[k][var]);
                        sw->SW_PathOutputs->ncOutVarIDs[k][var] = NULL;
                    }
                }

                free((void *) sw->SW_PathOutputs->ncOutVarIDs[k]);
                sw->SW_PathOutputs->ncOutVarIDs[k] = NULL;
            }
        }
    }

#else
    (void) nOutVars;
#endif
}

/** Specify output dimensions

Note to programmer: this function must match what `get_*()` implement.

@param[in] tLayers Number of soil layers
@param[in] nTaxaEstabl Number of taxa used for establishment output.
@param[out] OutDom A struct of type SW_OUT_DOM holding constant output
    information needed throughout the program; update this with values
    put into ncol_OUT, nvar_OUT, nsl_OUT and npft_OUT
*/
void SW_OUT_set_out_counts(
    unsigned int tLayers, unsigned int nTaxaEstabl, SW_OUT_DOM *OutDom
) {

    unsigned int key;
    unsigned int ivar;

    //--- Set number of output variables ------
    OutDom->nvar_OUT[eSW_AllWthr] = 0;
    OutDom->nvar_OUT[eSW_Temp] = 6;
    OutDom->nvar_OUT[eSW_Precip] = 5;
    OutDom->nvar_OUT[eSW_SoilInf] = 1;
    OutDom->nvar_OUT[eSW_Runoff] = 4;
    OutDom->nvar_OUT[eSW_AllH2O] = 0;
    OutDom->nvar_OUT[eSW_VWCBulk] = 1;
    OutDom->nvar_OUT[eSW_VWCMatric] = 1;
    OutDom->nvar_OUT[eSW_SWCBulk] = 1;
    OutDom->nvar_OUT[eSW_SWABulk] = 1;
    OutDom->nvar_OUT[eSW_SWAMatric] = 1;
    OutDom->nvar_OUT[eSW_SWA] = 1;
    OutDom->nvar_OUT[eSW_SWPMatric] = 1;
    OutDom->nvar_OUT[eSW_SurfaceWater] = 1;
    // eSW_Transp: NVEGTYPES plus totals
    OutDom->nvar_OUT[eSW_Transp] = 2;
    OutDom->nvar_OUT[eSW_EvapSoil] = 1;
    // eSW_EvapSurface: NVEGTYPES plus totals, litter, surface water
    OutDom->nvar_OUT[eSW_EvapSurface] = 4;
    // eSW_Interception: NVEGTYPES plus totals, litter
    OutDom->nvar_OUT[eSW_Interception] = 3;
    OutDom->nvar_OUT[eSW_LyrDrain] = 1;
    // eSW_HydRed: NVEGTYPES plus totals
    OutDom->nvar_OUT[eSW_HydRed] = 2;
    OutDom->nvar_OUT[eSW_ET] = 0;
    OutDom->nvar_OUT[eSW_AET] = 6;
    OutDom->nvar_OUT[eSW_PET] = 5;
    OutDom->nvar_OUT[eSW_WetDays] = 1;
    OutDom->nvar_OUT[eSW_SnowPack] = 2;
    OutDom->nvar_OUT[eSW_DeepSWC] = 1;
    OutDom->nvar_OUT[eSW_SoilTemp] = 3;
    OutDom->nvar_OUT[eSW_Frozen] = 1;
    OutDom->nvar_OUT[eSW_AllVeg] = 0;
    OutDom->nvar_OUT[eSW_Estab] = nTaxaEstabl;
    OutDom->nvar_OUT[eSW_CO2Effects] = 2;
    // eSW_Biomass: fCover for NVEGTYPES plus bare-ground
    //    biomass for NVEGTYPES plus totals and litter
    //    biolive for NVEGTYPES plus totals
    //    LAI
    OutDom->nvar_OUT[eSW_Biomass] = 8;
    OutDom->nvar_OUT[eSW_DerivedSum] = 6;
    OutDom->nvar_OUT[eSW_DerivedAvg] = 5;
    OutDom->nvar_OUT[eSW_EnergyAvg] = 1;


    //--- Set number of soil layer and/or pft (vegtype) for each variable ------

    // init
    ForEachOutKey(key) {
        for (ivar = 0; ivar < SW_OUTNMAXVARS; ivar++) {
            OutDom->nsl_OUT[key][ivar] = 0;
            OutDom->npft_OUT[key][ivar] = 0;
        }
    }

    OutDom->nsl_OUT[eSW_VWCBulk][0] = tLayers;

    OutDom->nsl_OUT[eSW_VWCMatric][0] = tLayers;

    OutDom->nsl_OUT[eSW_SWCBulk][0] = tLayers;

    OutDom->nsl_OUT[eSW_SWABulk][0] = tLayers;

    OutDom->nsl_OUT[eSW_SWAMatric][0] = tLayers;

    OutDom->nsl_OUT[eSW_SWAMatric][0] = tLayers;

    OutDom->nsl_OUT[eSW_SWA][0] = tLayers;
    OutDom->npft_OUT[eSW_SWA][0] = NVEGTYPES;

    OutDom->nsl_OUT[eSW_SWPMatric][0] = tLayers;

    OutDom->nsl_OUT[eSW_EvapSoil][0] = tLayers;

    OutDom->nsl_OUT[eSW_LyrDrain][0] = tLayers;

    OutDom->nsl_OUT[eSW_WetDays][0] = tLayers;

    OutDom->nsl_OUT[eSW_SoilTemp][0] = tLayers;
    OutDom->nsl_OUT[eSW_SoilTemp][1] = tLayers;
    OutDom->nsl_OUT[eSW_SoilTemp][2] = tLayers;

    OutDom->nsl_OUT[eSW_Frozen][0] = tLayers;

    OutDom->npft_OUT[eSW_CO2Effects][0] = NVEGTYPES;
    OutDom->npft_OUT[eSW_CO2Effects][1] = NVEGTYPES;


    // OutKeys that combine variables of mixed-dimensions
    OutDom->nsl_OUT[eSW_Transp][0] = tLayers; // 0: TRANSP__transp_total
    OutDom->nsl_OUT[eSW_Transp][1] = tLayers; // 1: TRANSP__transp
    OutDom->npft_OUT[eSW_Transp][1] = NVEGTYPES;

    OutDom->npft_OUT[eSW_EvapSurface][1] =
        NVEGTYPES; // 1: EVAPSURFACE__evap_veg

    OutDom->npft_OUT[eSW_Interception][1] =
        NVEGTYPES; // 1: INTERCEPTION__int_veg

    OutDom->nsl_OUT[eSW_HydRed][0] = tLayers; // 0: HYDRED__hydred_total
    OutDom->nsl_OUT[eSW_HydRed][1] = tLayers; // 1: HYDRED__hydred
    OutDom->npft_OUT[eSW_HydRed][1] = NVEGTYPES;

    OutDom->npft_OUT[eSW_Biomass][1] = NVEGTYPES; // 1: BIOMASS__veg.cov.fCover
    OutDom->npft_OUT[eSW_Biomass][3] =
        NVEGTYPES; // 3: BIOMASS__veg.biomass_inveg
    OutDom->npft_OUT[eSW_Biomass][6] =
        NVEGTYPES; // 6: BIOMASS__veg.biolive_inveg
}

/**
@brief Set column/variable names

Order of outputs must match up with all `get_XXX` functions and with
indexing macros iOUT and iOUT2; particularly, output variables with
values for each of `N` soil layers for `k` different (e.g., vegetation)
components (e.g., transpiration, SWA, and hydraulic redistribution) report
based on a loop over components within
which a loop over soil layers is nested, e.g.,
`C1_Lyr1, C1_Lyr2, ..., C1_LyrN, C2_Lyr1, ..., C2_LyrN, ...,
Ck_Lyr1, ..., Ck_LyrN`

@param[in] tLayers Total number of soil layers
@param[in] *parmsIn List of structs of type SW_VEGESTAB_INFO_INPUTS holding
    input information about every vegetation species
@param[in] ncol_OUT Number of output columns for each output key
@param[out] colnames_OUT Names of output columns for each output key
@param[out] LogInfo Holds information on warnings and errors

@sideeffect Set values of colnames_OUT
*/
void SW_OUT_set_colnames(
    unsigned int tLayers,
    SW_VEGESTAB_INFO_INPUTS *parmsIn,
    const IntUS ncol_OUT[],
    char *colnames_OUT[][SW_NOUTCOLS],
    LOG_INFO *LogInfo
) {
#ifdef SWDEBUG
    int debug = 0;
#endif

    unsigned int i;
    unsigned int j;
    char ctemp[50];
    const char *Layers_names[MAX_LAYERS] = {
        "Lyr_1",  "Lyr_2",  "Lyr_3",  "Lyr_4",  "Lyr_5",  "Lyr_6",  "Lyr_7",
        "Lyr_8",  "Lyr_9",  "Lyr_10", "Lyr_11", "Lyr_12", "Lyr_13", "Lyr_14",
        "Lyr_15", "Lyr_16", "Lyr_17", "Lyr_18", "Lyr_19", "Lyr_20", "Lyr_21",
        "Lyr_22", "Lyr_23", "Lyr_24", "Lyr_25"
    };

    const char *cnames_eSW_Temp[] = {"max_C", "min_C", "avg_C", "surfaceTemp"};
    const char *cnames_eSW_Precip[] = {
        "ppt", "rain", "snow_fall", "snowmelt", "snowloss"
    };
    const char *cnames_eSW_SoilInf[] = {"soil_inf"};
    const char *cnames_eSW_Runoff[] = {
        "net", "ponded_runoff", "snowmelt_runoff", "ponded_runon"
    };
    const char *cnames_eSW_SurfaceWater[] = {"surfaceWater_cm"};
    const char *cnames_add_eSW_EvapSurface[] = {"evap_surfaceWater"};
    const char *cnames_eSW_AET[] = {
        "evapotr_cm", "tran_cm", "esoil_cm", "ecnw_cm", "esurf_cm", "esnow_cm"
    };
    const char *cnames_eSW_PET[] = {
        "pet_cm", "H_oh_MJm-2", "H_ot_MJm-2", "H_gh_MJm-2", "H_gt_MJm-2"
    };
    const char *cnames_eSW_SnowPack[] = {
        "snowpackWaterEquivalent_cm", "snowdepth_cm"
    };
    const char *cnames_eSW_DeepSWC[] = {"lowLayerDrain_cm"};
    const char *cnames_eSW_CO2Effects[] = {"BioMult", "WUEMult"};
    const char *cnames_eSW_DroughtSum[] = {
        "cwd",
        "ddd5C0SWE30bar000to100cm",
        "wdd5C0SWE15bar000to100cm",
        "ddd5C30bar000to100cm",
        "wdd5C15bar000to100cm",
        "wet15bar000to100cm"
    };
    const char *cnames_eSW_DroughtAvg[] = {
        "swa30bar000to020cm",
        "swa30bar020to060cm",
        "swa30bar060toMAXcm",
        "swa30bar000to100cm",
        "swa39bar000to100cm"
    };
    const char *cnames_eSW_EnergyAvg[] = {"surfaceAlbedo"};

    /* use key2veg[] as values for cnames_VegTypes[] */
    const char *cnames_VegTypes[NVEGTYPES + 2];
    cnames_VegTypes[0] = "total";
    for (i = 0; i < NVEGTYPES; i++) {
        cnames_VegTypes[1 + i] = key2veg[i];
    }
    cnames_VegTypes[1 + NVEGTYPES] = "litter";

#ifdef SWDEBUG
    if (debug) {
        sw_printf("SW_OUT_set_colnames: set columns for 'eSW_Temp' ...");
    }
#endif
    for (i = 0; i < ncol_OUT[eSW_Temp]; i++) {
        if (i < 3) {
            // Normal air temperature columns
            (void) sw_memccpy(
                ctemp, (char *) cnames_eSW_Temp[i], '\0', sizeof ctemp
            );
        } else {
            // Surface temperature columns
            (void) snprintf(
                ctemp,
                sizeof ctemp,
                "%s_%s",
                cnames_eSW_Temp[3],
                cnames_eSW_Temp[i % 3]
            );
        }

        colnames_OUT[eSW_Temp][i] = Str_Dup(ctemp, LogInfo);
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }
    }
#ifdef SWDEBUG
    if (debug) {
        sw_printf(" 'eSW_Precip' ...");
    }
#endif
    for (i = 0; i < ncol_OUT[eSW_Precip]; i++) {
        colnames_OUT[eSW_Precip][i] = Str_Dup(cnames_eSW_Precip[i], LogInfo);
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }
    }
#ifdef SWDEBUG
    if (debug) {
        sw_printf(" 'eSW_SoilInf' ...");
    }
#endif
    for (i = 0; i < ncol_OUT[eSW_SoilInf]; i++) {
        // NOLINTNEXTLINE(clang-analyzer-core.CallAndMessage)
        colnames_OUT[eSW_SoilInf][i] = Str_Dup(cnames_eSW_SoilInf[i], LogInfo);
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }
    }
#ifdef SWDEBUG
    if (debug) {
        sw_printf(" 'eSW_Runoff' ...");
    }
#endif
    for (i = 0; i < ncol_OUT[eSW_Runoff]; i++) {
        colnames_OUT[eSW_Runoff][i] = Str_Dup(cnames_eSW_Runoff[i], LogInfo);
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }
    }
#ifdef SWDEBUG
    if (debug) {
        sw_printf(" 'eSW_VWCBulk' ...");
    }
#endif
    for (i = 0; i < ncol_OUT[eSW_VWCBulk]; i++) {
        colnames_OUT[eSW_VWCBulk][i] = Str_Dup(Layers_names[i], LogInfo);
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }
    }
#ifdef SWDEBUG
    if (debug) {
        sw_printf(" 'eSW_VWCMatric' ...");
    }
#endif
    for (i = 0; i < ncol_OUT[eSW_VWCMatric]; i++) {
        colnames_OUT[eSW_VWCMatric][i] = Str_Dup(Layers_names[i], LogInfo);
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }
    }
#ifdef SWDEBUG
    if (debug) {
        sw_printf(" 'eSW_SWCBulk' ...");
    }
#endif
    for (i = 0; i < ncol_OUT[eSW_SWCBulk]; i++) {
        colnames_OUT[eSW_SWCBulk][i] = Str_Dup(Layers_names[i], LogInfo);
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }
    }
#ifdef SWDEBUG
    if (debug) {
        sw_printf(" 'eSW_SWABulk' ...");
    }
#endif
    for (i = 0; i < ncol_OUT[eSW_SWABulk]; i++) {
        colnames_OUT[eSW_SWABulk][i] = Str_Dup(Layers_names[i], LogInfo);
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }
    }
#ifdef SWDEBUG
    if (debug) {
        sw_printf(" 'eSW_SWA' ...");
    }
#endif
    for (i = 0; i < tLayers; i++) {
        for (j = 0; j < NVEGTYPES; j++) {
            (void) snprintf(
                ctemp,
                sizeof ctemp,
                "swa_%s_%s",
                cnames_VegTypes[j + 1], // j+1 since no total column for swa.
                Layers_names[i]
            );
            colnames_OUT[eSW_SWA][i + j * tLayers] = Str_Dup(ctemp, LogInfo);
            if (LogInfo->stopRun) {
                return; // Exit function prematurely due to error
            }
        }
    }
#ifdef SWDEBUG
    if (debug) {
        sw_printf(" 'eSW_SWAMatric' ...");
    }
#endif
    for (i = 0; i < ncol_OUT[eSW_SWAMatric]; i++) {
        colnames_OUT[eSW_SWAMatric][i] = Str_Dup(Layers_names[i], LogInfo);
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }
    }
#ifdef SWDEBUG
    if (debug) {
        sw_printf(" 'eSW_SWPMatric' ...");
    }
#endif
    for (i = 0; i < ncol_OUT[eSW_SWPMatric]; i++) {
        colnames_OUT[eSW_SWPMatric][i] = Str_Dup(Layers_names[i], LogInfo);
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }
    }
#ifdef SWDEBUG
    if (debug) {
        sw_printf(" 'eSW_SurfaceWater' ...");
    }
#endif
    for (i = 0; i < ncol_OUT[eSW_SurfaceWater]; i++) {
        // NOLINTBEGIN(clang-analyzer-core.CallAndMessage)
        colnames_OUT[eSW_SurfaceWater][i] =
            Str_Dup(cnames_eSW_SurfaceWater[i], LogInfo);
        // NOLINTEND(clang-analyzer-core.CallAndMessage)
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }
    }
#ifdef SWDEBUG
    if (debug) {
        sw_printf(" 'eSW_Transp' ...");
    }
#endif
    for (i = 0; i < tLayers; i++) {
        for (j = 0; j < NVEGTYPES + 1; j++) {
            (void) snprintf(
                ctemp,
                sizeof ctemp,
                "transp_%s_%s",
                cnames_VegTypes[j],
                Layers_names[i]
            );
            colnames_OUT[eSW_Transp][i + j * tLayers] = Str_Dup(ctemp, LogInfo);
            if (LogInfo->stopRun) {
                return; // Exit function prematurely due to error
            }
        }
    }
#ifdef SWDEBUG
    if (debug) {
        sw_printf(" 'eSW_EvapSoil' ...");
    }
#endif
    for (i = 0; i < ncol_OUT[eSW_EvapSoil]; i++) {
        colnames_OUT[eSW_EvapSoil][i] = Str_Dup(Layers_names[i], LogInfo);
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }
    }
#ifdef SWDEBUG
    if (debug) {
        sw_printf(" 'eSW_EvapSurface' ...");
    }
#endif
    for (i = 0; i < NVEGTYPES + 2; i++) {
        (void) snprintf(ctemp, sizeof ctemp, "evap_%s", cnames_VegTypes[i]);
        colnames_OUT[eSW_EvapSurface][i] = Str_Dup(ctemp, LogInfo);
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }
    }
    for (i = NVEGTYPES + 2; i < ncol_OUT[eSW_EvapSurface]; i++) {
        colnames_OUT[eSW_EvapSurface][i] =
            Str_Dup(cnames_add_eSW_EvapSurface[i - (NVEGTYPES + 2)], LogInfo);
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }
    }
#ifdef SWDEBUG
    if (debug) {
        sw_printf(" 'eSW_Interception' ...");
    }
#endif
    for (i = 0; i < NVEGTYPES + 2; i++) {
        (void) snprintf(ctemp, sizeof ctemp, "int_%s", cnames_VegTypes[i]);
        colnames_OUT[eSW_Interception][i] = Str_Dup(ctemp, LogInfo);
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }
    }
#ifdef SWDEBUG
    if (debug) {
        sw_printf(" 'eSW_LyrDrain' ...");
    }
#endif
    for (i = 0; i < ncol_OUT[eSW_LyrDrain]; i++) {
        colnames_OUT[eSW_LyrDrain][i] = Str_Dup(Layers_names[i], LogInfo);
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }
    }
#ifdef SWDEBUG
    if (debug) {
        sw_printf(" 'eSW_HydRed' ...");
    }
#endif
    for (i = 0; i < tLayers; i++) {
        for (j = 0; j < NVEGTYPES + 1; j++) {
            (void) snprintf(
                ctemp,
                sizeof ctemp,
                "%s_%s",
                cnames_VegTypes[j],
                Layers_names[i]
            );
            colnames_OUT[eSW_HydRed][i + j * tLayers] = Str_Dup(ctemp, LogInfo);
            if (LogInfo->stopRun) {
                return; // Exit function prematurely due to error
            }
        }
    }
#ifdef SWDEBUG
    if (debug) {
        sw_printf(" 'eSW_AET' ...");
    }
#endif
    for (i = 0; i < ncol_OUT[eSW_AET]; i++) {
        colnames_OUT[eSW_AET][i] = Str_Dup(cnames_eSW_AET[i], LogInfo);
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }
    }
#ifdef SWDEBUG
    if (debug) {
        sw_printf(" 'eSW_PET' ...");
    }
#endif
    for (i = 0; i < ncol_OUT[eSW_PET]; i++) {
        colnames_OUT[eSW_PET][i] = Str_Dup(cnames_eSW_PET[i], LogInfo);
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }
    }
#ifdef SWDEBUG
    if (debug) {
        sw_printf(" 'eSW_WetDays' ...");
    }
#endif
    for (i = 0; i < ncol_OUT[eSW_WetDays]; i++) {
        colnames_OUT[eSW_WetDays][i] = Str_Dup(Layers_names[i], LogInfo);
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }
    }
#ifdef SWDEBUG
    if (debug) {
        sw_printf(" 'eSW_SnowPack' ...");
    }
#endif
    for (i = 0; i < ncol_OUT[eSW_SnowPack]; i++) {
        colnames_OUT[eSW_SnowPack][i] =
            Str_Dup(cnames_eSW_SnowPack[i], LogInfo);
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }
    }
#ifdef SWDEBUG
    if (debug) {
        sw_printf(" 'eSW_DeepSWC' ...");
    }
#endif
    for (i = 0; i < ncol_OUT[eSW_DeepSWC]; i++) {
        colnames_OUT[eSW_DeepSWC][i] = Str_Dup(cnames_eSW_DeepSWC[i], LogInfo);
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }
    }
#ifdef SWDEBUG
    if (debug) {
        sw_printf(" 'eSW_SoilTemp' ...");
    }
#endif
    j = 0; // Layer variable for the next for-loop, 0 is first layer not surface
    for (i = 0; i < ncol_OUT[eSW_SoilTemp]; i++) {

        // Check if ready to go onto next layer (added all min/max/avg headers
        // for layer)
        if (i % 3 == 0 && i > 1) {
            j++;
        }

        // For layers 1 through ncol_OUT[eSW_SoilTemp]
        (void) snprintf(
            ctemp,
            sizeof ctemp,
            "%s_%s",
            Layers_names[j],
            cnames_eSW_Temp[i % 3]
        );

        colnames_OUT[eSW_SoilTemp][i] = Str_Dup(ctemp, LogInfo);
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }
    }

#ifdef SWDEBUG
    if (debug) {
        sw_printf(" 'eSW_Frozen' ...");
    }
#endif
    for (i = 0; i < ncol_OUT[eSW_Frozen]; i++) {
        colnames_OUT[eSW_Frozen][i] = Str_Dup(Layers_names[i], LogInfo);
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }
    }

#ifdef SWDEBUG
    if (debug) {
        sw_printf(" 'eSW_Estab' ...");
    }
#endif
    for (i = 0; i < ncol_OUT[eSW_Estab]; i++) {
        colnames_OUT[eSW_Estab][i] = Str_Dup(parmsIn->sppname[i], LogInfo);
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }
    }
#ifdef SWDEBUG
    if (debug) {
        sw_printf(" 'eSW_CO2Effects' ...");
    }
#endif
    for (i = 0; i < 2; i++) {
        for (j = 0; j < NVEGTYPES; j++) {
            (void) snprintf(
                ctemp,
                sizeof ctemp,
                "%s_%s",
                cnames_eSW_CO2Effects[i],
                cnames_VegTypes[j + 1] // j+1 since no total column
            );
            colnames_OUT[eSW_CO2Effects][j + i * NVEGTYPES] =
                Str_Dup(ctemp, LogInfo);
            if (LogInfo->stopRun) {
                return; // Exit function prematurely due to error
            }
        }
    }

#ifdef SWDEBUG
    if (debug) {
        sw_printf(" 'eSW_Biomass' ...");
    }
#endif
    i = 0;
    (void) sw_memccpy(ctemp, "fCover_BareGround", '\0', sizeof ctemp);
    colnames_OUT[eSW_Biomass][i] = Str_Dup(ctemp, LogInfo);
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }
    i = 1;
    for (j = 0; j < NVEGTYPES; j++) {
        (void) snprintf(
            ctemp,
            sizeof ctemp,
            "fCover_%s",
            cnames_VegTypes[j + 1] // j+1 since no total column
        );
        colnames_OUT[eSW_Biomass][j + i] = Str_Dup(ctemp, LogInfo);
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }
    }
    i += j;
    for (j = 0; j < NVEGTYPES + 2; j++) {
        (void) snprintf(ctemp, sizeof ctemp, "Biomass_%s", cnames_VegTypes[j]);
        colnames_OUT[eSW_Biomass][j + i] = Str_Dup(ctemp, LogInfo);
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }
    }
    i += j;
    for (j = 0; j < NVEGTYPES + 1; j++) {
        (void) snprintf(ctemp, sizeof ctemp, "Biolive_%s", cnames_VegTypes[j]);
        colnames_OUT[eSW_Biomass][j + i] = Str_Dup(ctemp, LogInfo);
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }
    }
    i += j;
    (void) snprintf(ctemp, sizeof ctemp, "%s", "LAI_total");
    colnames_OUT[eSW_Biomass][i] = Str_Dup(ctemp, LogInfo);
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }

#ifdef SWDEBUG
    if (debug) {
        sw_printf(" 'eSW_DerivedSum' ...");
    }
#endif
    for (i = 0; i < ncol_OUT[eSW_DerivedSum]; i++) {
        colnames_OUT[eSW_DerivedSum][i] =
            Str_Dup(cnames_eSW_DroughtSum[i], LogInfo);
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }
    }

#ifdef SWDEBUG
    if (debug) {
        sw_printf(" 'eSW_DerivedAvg' ...");
    }
#endif
    for (i = 0; i < ncol_OUT[eSW_DerivedAvg]; i++) {
        colnames_OUT[eSW_DerivedAvg][i] =
            Str_Dup(cnames_eSW_DroughtAvg[i], LogInfo);
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }
    }

#ifdef SWDEBUG
    if (debug) {
        sw_printf(" 'eSW_EnergyAvg' ...");
    }
#endif
    for (i = 0; i < ncol_OUT[eSW_EnergyAvg]; i++) {
        colnames_OUT[eSW_EnergyAvg][i] =
            Str_Dup(cnames_eSW_EnergyAvg[i], LogInfo);
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }
    }

#ifdef SWDEBUG
    if (debug) {
        sw_printf(" completed.\n");
    }
#endif
}

void SW_OUT_read_onekey(
    SW_OUT_DOM *OutDom,
    OutKey k,
    OutSum sumtype,
    Bool *VegProd_use_SWA,
    Bool deepdrain,
    char *txtInFiles[],
    LOG_INFO *LogInfo
) {
    // message to print
    char msg[MAX_LOG_SIZE];
    size_t sizeof_msg = sizeof msg;

    int res = 0; // return value indicating type of message if any

    char *MyFileName = txtInFiles[eOutput];
    msg[0] = '\0';

    // Convert strings to index numbers
    OutDom->sumtype[k] = sumtype;

    OutDom->use[k] = (Bool) (sumtype != eSW_Off);

    // Proceed to next line if output key/type is turned off
    if (!OutDom->use[k]) {
        return; // return and read next line of `outsetup.in`
    }

    /* check validity of summary type */
    if (OutDom->sumtype[k] == eSW_Fnl && !OutDom->has_sl[k]) {
        OutDom->sumtype[k] = eSW_Avg;

        (void) snprintf(
            msg,
            sizeof_msg,
            "%s : Summary Type FIN with key %s is meaningless.\n"
            "  Using type AVG instead.",
            MyFileName,
            key2str[k]
        );
        res = LOGWARN;
        goto reportMsg;
    }

    // set use_SWA to TRUE if defined.
    // Used in SW_Control to run the functions to get the recalculated values
    // only if SWA is used This function is run prior to the control functions
    // so thats why it is here.
    if (k == eSW_SWA) {
        *VegProd_use_SWA = swTRUE;
    }

    /* Check validity of output key */
    if (k == eSW_Estab) {
        OutDom->sumtype[k] = eSW_Sum;

    } else if ((k == eSW_AllVeg || k == eSW_ET || k == eSW_AllWthr ||
                k == eSW_AllH2O)) {
        OutDom->use[k] = swFALSE;

        (void) snprintf(
            msg,
            sizeof_msg,
            "%s : Output key %s is currently unimplemented.",
            MyFileName,
            key2str[k]
        );
        res = LOGWARN;
        goto reportMsg;
    }

    /* verify deep drainage parameters */
    if (k == eSW_DeepSWC && OutDom->sumtype[k] != eSW_Off && !deepdrain) {
        OutDom->use[k] = swFALSE;

        (void) snprintf(
            msg,
            sizeof_msg,
            "%s : DEEPSWC cannot produce output if deep drainage is "
            "not simulated (flag not set in %s).",
            MyFileName,
            txtInFiles[eSite]
        );
        res = LOGWARN;
    }

reportMsg:
    if (res == LOGWARN) {
        LogError(LogInfo, res, "%s", msg);
    }
}

/**
Read output setup from file `outsetup.in`.

Output can be generated for four different time steps: daily (DY), weekly
(WK), monthly (MO), and yearly (YR).

We have two options to specify time steps:
    - The same time step(s) for every output: Add a line with the tag
      `TIMESTEP`, e.g., `TIMESTEP dy mo yr` will generate daily, monthly, and
      yearly output for every output variable. If there is a line with this
      tag, then this will override information provided in the column `PERIOD`.
      The `TIMESTEP` line may appear at most once, on any line; it applies
      to all output keys, including those listed before it.
    - A different time step for each output: Specify the time step in the
      column `PERIOD` for each output variable. Note: only one time step per
      output variable can be specified.

@param[in,out] sw Comprehensive structure holding all information
    dealt with in SOILWAT2
@param[in,out] OutDom Struct of type SW_OUT_DOM that holds output
    information that do not change throughout simulation runs
@param[in] txtInFiles Array of program in/output files
@param[out] outDir Directory output files will be written to, i.e.,
    the value of `outputDir` (with a trailing slash); `outputDir` is required
    exactly once and may be specified on any line. The directory is
    prepended to all output file names after all lines are read.
@param[out] LogInfo Holds information on warnings and errors
 */
void SW_OUT_read(
    SW_RUN *sw,
    SW_OUT_DOM *OutDom,
    char *txtInFiles[],
    char outDir[],
    LOG_INFO *LogInfo
) {
    /* =================================================== */
    /* read input file for output parameter setup info.
     * 5-Nov-01 -- now disregard the specified file name's
     *             extension and instead use the specified
     *             period as the extension.
     * 10-May-02 - Added conditional for interfacing to STEPPE.
     *             We want no output when running from STEPPE
     *             so the code to open the file is blocked out.
     *             In fact, the only keys to process are
     *             TRANSP, PRECIP, and TEMP.
     */

    const IntU nOutFileKeys = 10;
    const char *outDirKey = "outputDir";
    const char *outputFileKeys[] = {
        "dailyOut",
        "weeklyOut",
        "monthlyOut",
        "seasonalOut",
        "yearlyOut",
        "dailySlyrOut",
        "weeklySlyrOut",
        "monthlySlyrOut",
        "seasonalSlyrOut",
        "yearlySlyrOut"
    };

    FILE *f;
    OutKey k = eSW_NoKey;
    unsigned int iKey;
    int x;
    int itemno;
    IntUS i;
    Bool useTimeStep = swFALSE;
    Bool seenTimeStep = swFALSE;
    Bool seenOutDir = swFALSE;
    IntUS *used_OUTNPERIODS = &OutDom->used_OUTNPERIODS;

    /* these dims come from the orig format str */
    /* except for the uppercase space. */
    // timeStep: matrix to capture all the periods entered in outsetup.in
    char timeStep[SW_OUTNPERIODS][10];
    char tempOverflowBuff[10] = "\0"; // Detect if more time steps are provided
    char keyname[50];
    char ext[10];
    char tempBuff[FILENAME_MAX] = "\0"; // Just to read key
    /* sumtype: should be 2 chars, but we don't  want overflow from user typos
     */
    char sumtype[4];
    char period[10
                /* last: last doy for output, if "end", ==366 */];
    // keyPeriod: value of column `PERIOD` of each output key; converted
    // after reading all lines because `TIMESTEP` may follow output keys
    char keyPeriod[SW_OUTNKEYS][10] = {{0}};
    char lastStr[4];
    char firstStr[4];
    char outfile[MAX_FILENAMESIZE];
    /* space for uppercase conversion */
    char upkey[50];
    char upsum[4];
    char inbuf[MAX_FILENAMESIZE];
    Bool seenOutFile[SW_NOUTFILES] = {swFALSE};
    TimeInt first = 1;
    TimeInt last = 365;
    char relOutFileName[MAX_FILENAMESIZE] = {'\0'};
    int resSNP;
    int outTxtIndex;
    size_t strLen;
    IntU nFoundOutFiles = 0;
    char *upperStr;
    OutSum sumType;
    char *pdStr;
    IntU outFileIndex;
    Bool isOutFileKey;

    char *MyFileName = txtInFiles[eOutput];
    f = OpenFile(MyFileName, "r", LogInfo);
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }
    itemno = 0;

    // if 'TIMESTEP' is not specified in input file, then only one time step =
    // period can be specified
    *used_OUTNPERIODS = 1;

    while (GetALine(f, inbuf, MAX_FILENAMESIZE, LogInfo)) {
        itemno++; /* note: extra lines will cause an error */

        x = sscanf(inbuf, "%49s %1023s", keyname, tempBuff);
        if (x < 2) {
            LogError(
                LogInfo,
                LOGERROR,
                "%s : Insufficient input for key %s on line %d "
                "(needs at least two fields).",
                MyFileName,
                keyname,
                itemno
            );
            goto closeFile;
        }

        isOutFileKey = get_output_file_index(
            keyname, outputFileKeys, nOutFileKeys, &outFileIndex
        );
        if (isOutFileKey) {
            // The output directory is prepended after all lines are read
            // so that `outputDir` may be specified on any line
            if (seenOutFile[outFileIndex]) {
                LogError(
                    LogInfo,
                    LOGWARN,
                    "Output filename '%s' has already been specified in "
                    "the output input file. This will be skipped.",
                    tempBuff
                );
            } else if (nFoundOutFiles >= SW_NOUTFILES) {
                LogError(
                    LogInfo,
                    LOGERROR,
                    "Too many output files specified in the output "
                    "input file (max %d).",
                    SW_NOUTFILES
                );
                goto closeFile;
            } else {
                outTxtIndex = SW_NINFILES + outFileIndex;
                txtInFiles[outTxtIndex] = Str_Dup(tempBuff, LogInfo);
                if (LogInfo->stopRun) {
                    goto closeFile;
                }

                nFoundOutFiles++;
                seenOutFile[outFileIndex] = swTRUE;
            }

        } else if (Str_CompareI(keyname, (char *) "TIMESTEP") == 0) {
            // condition to read in the TIMESTEP line in outsetup.in
            // need to rescan the line because you are looking for all
            // strings, unlike the original scan

            if (seenTimeStep) {
                LogError(
                    LogInfo,
                    LOGERROR,
                    "%s: TIMESTEP is specified more than once (line %d).",
                    MyFileName,
                    itemno
                );
                goto closeFile;
            }
            seenTimeStep = swTRUE;

            checkTimeStepStr(inbuf, LogInfo);
            if (LogInfo->stopRun) {
                goto closeFile;
            }

            // maximum number of possible timeStep is SW_OUTNPERIODS
            *used_OUTNPERIODS = (IntUS) sscanf(
                inbuf,
                "%9s %9s %9s %9s %9s %9s %9s",
                keyname,
                timeStep[0],
                timeStep[1],
                timeStep[2],
                timeStep[3],
                timeStep[4],
                tempOverflowBuff
            );

            // decrement the count to make sure to not count keyname in the
            // number of periods
            (*used_OUTNPERIODS)--;

            // make sure that `TIMESTEP` line did contain time periods;
            // otherwise, use values from the `period` column
            if (*used_OUTNPERIODS > 0) {
                useTimeStep = swTRUE;

                if (*used_OUTNPERIODS > SW_OUTNPERIODS) {
                    LogError(
                        LogInfo,
                        LOGERROR,
                        "SW_OUT_read: used_OUTNPERIODS = %d (at least) > "
                        "SW_OUTNPERIODS = %d which is illegal.\n",
                        *used_OUTNPERIODS,
                        SW_OUTNPERIODS
                    );
                    goto closeFile;
                }
            }

        } else if (Str_CompareI(keyname, (char *) "OUTSEP") == 0) {
            LogError(
                LogInfo,
                LOGWARN,
                "`outsetup.in`: The functionality to specify a separation "
                "character in output files has been removed. Only CSV "
                "files will be created. It is recommended to "
                "remove the \'OUTSEP\' line from your file."
            );

        } else if (Str_CompareI(keyname, (char *) outDirKey) == 0) {
            if (seenOutDir) {
                LogError(
                    LogInfo,
                    LOGERROR,
                    "%s: '%s' is specified more than once (line %d).",
                    MyFileName,
                    outDirKey,
                    itemno
                );
                goto closeFile;
            }
            seenOutDir = swTRUE;

            strLen = strlen(tempBuff);
            resSNP = snprintf(
                outDir,
                FILENAME_MAX,
                "%s%s",
                tempBuff,
                (tempBuff[strLen - 1] == '/') ? "" : "/"
            );
            if (resSNP < 0 || (unsigned) resSNP >= FILENAME_MAX) {
                LogError(
                    LogInfo,
                    LOGERROR,
                    "output path name is too long: '%s'.",
                    tempBuff
                );
                goto closeFile;
            }

        } else { /* Reading an output key */
            x = sscanf(
                inbuf,
                "%49s %3s %9s %3s %3s %511s",
                keyname,
                sumtype,
                period,
                firstStr,
                lastStr,
                outfile
            );

            // we have read a line that specifies an output key/type
            // make sure that we got enough input
            if (x < 6) {
                LogError(
                    LogInfo,
                    LOGERROR,
                    "%s : Insufficient input for key %s item %d.",
                    MyFileName,
                    keyname,
                    itemno
                );
                goto closeFile;
            }

            first = (TimeInt) sw_strtoi(firstStr, MyFileName, LogInfo);
            if (LogInfo->stopRun) {
                goto closeFile;
            }
            if (first != 1) {
                // Notify the user that this functionality has been removed
                LogError(
                    LogInfo,
                    LOGWARN,
                    "outsetup.in: values other than first = 1 are ignored."
                );
            }

            if (Str_CompareI(lastStr, (char *) "END") != 0) {
                last = (TimeInt) sw_strtoi(lastStr, MyFileName, LogInfo);
                if (LogInfo->stopRun) {
                    goto closeFile;
                }
            } else {
                last = MAX_DAYS - 1;
            }
            if (last < MAX_DAYS - 1 || last > MAX_DAYS) {
                // Notify the user that this functionality has been removed
                LogError(
                    LogInfo,
                    LOGWARN,
                    "outsetup.in: values other than last = end are ignored."
                );
            }

            // Convert strings to index numbers
            upperStr = Str_ToUpper(keyname, upkey);
            k = str2key(upperStr, LogInfo);
            if (LogInfo->stopRun) {
                goto closeFile;
            }

// For now: rSOILWAT2's function `onGet_SW_OUT` requires that
// `OutDom->outfile[k]` is allocated here
#if defined(RSOILWAT)
            OutDom->outfile[k] = Str_Dup(outfile, LogInfo);
            if (LogInfo->stopRun) {
                goto closeFile;
            }
#else
            outfile[0] = '\0';
#endif

            // Fill information into `sw->Output[k]`
            upperStr = Str_ToUpper(sumtype, upsum);
            sumType = str2stype(upperStr, LogInfo);
            if (LogInfo->stopRun) {
                goto closeFile;
            }

            SW_OUT_read_onekey(
                OutDom,
                k,
                sumType,
                &sw->VegProdIn->use_SWA,
                sw->SiteIn->deepdrain,
                txtInFiles,
                LogInfo
            );

            // Remember `period`; output time periods are set after the loop
            (void) snprintf(keyPeriod[k], sizeof keyPeriod[k], "%s", period);
        }
    } // end of while-loop
    if (LogInfo->stopRun) {
        goto closeFile;
    }

    // Specify which output time periods are requested for each output
    // key/type: periods of a `TIMESTEP` line (on any line of the file)
    // override `period`
    ForEachOutKey(iKey) {
        if (OutDom->use[iKey]) {
            for (i = 0; i < *used_OUTNPERIODS; i++) {
                pdStr = useTimeStep ? timeStep[i] : keyPeriod[iKey];
                upperStr = Str_ToUpper(pdStr, ext);
                OutDom->timeSteps[iKey][i] = str2period(upperStr, LogInfo);
                if (LogInfo->stopRun) {
                    goto closeFile;
                }
            }
        }
    }

    if (nFoundOutFiles < SW_NOUTFILES) {
        LogError(
            LogInfo,
            LOGERROR,
            "Please provide all possible output file names in the output "
            "input file (%d / %d found).",
            nFoundOutFiles,
            SW_NOUTFILES
        );
        goto closeFile;
    }

    if (!seenOutDir) {
        LogError(
            LogInfo, LOGERROR, "%s: '%s' is missing.", MyFileName, outDirKey
        );
        goto closeFile;
    }

    // Prepend output directory to output file names
    // (independent of the line order in the output setup file)
    for (outFileIndex = 0; outFileIndex < SW_NOUTFILES; outFileIndex++) {
        outTxtIndex = SW_NINFILES + (int) outFileIndex;

        resSNP = snprintf(
            relOutFileName,
            sizeof relOutFileName,
            "%s%s",
            outDir,
            txtInFiles[outTxtIndex]
        );
        if (resSNP < 0 || (unsigned) resSNP >= sizeof relOutFileName) {
            LogError(
                LogInfo,
                LOGERROR,
                "Output filename is too long: '%s' + '%s'. "
                "The output directory is automatically prepended "
                "to the filename so the file is relative to it.",
                outDir,
                txtInFiles[outTxtIndex]
            );
            goto closeFile;
        }

        free(txtInFiles[outTxtIndex]);
        txtInFiles[outTxtIndex] = Str_Dup(relOutFileName, LogInfo);
        if (LogInfo->stopRun) {
            goto closeFile;
        }
    }

    // Determine which output periods are turned on for at least one output key
    find_OutPeriods_inUse(OutDom);

#if defined(SW_OUTTEXT)
    // Determine for which output periods text output per soil layer or
    // 'regular' is requested:
    find_TXToutputSoilReg_inUse(
        sw->SW_PathOutputs->make_soil,
        sw->SW_PathOutputs->make_regular,
        OutDom->has_sl,
        OutDom->timeSteps,
        OutDom->used_OUTNPERIODS
    );
#endif

#if defined(STEPWAT) || defined(SWNETCDF)
    // Determine number of used years/months/weeks/days in simulation period
    SW_OUT_set_nrow(sw->ModelIn, OutDom->use_OutPeriod, OutDom->nrow_OUT);
#endif

closeFile: { CloseFile(&f, LogInfo); }
}

void collect_values(SW_RUN *sw, SW_OUT_DOM *OutDom, LOG_INFO *LogInfo) {
    SW_OUT_sum_today(sw, OutDom, eSWC, LogInfo);
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }

    SW_OUT_sum_today(sw, OutDom, eWTH, LogInfo);
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }

    SW_OUT_sum_today(sw, OutDom, eVES, LogInfo);
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }

    SW_OUT_sum_today(sw, OutDom, eVPD, LogInfo);
    if (LogInfo->stopRun) {
        return; // Exit function prematurely due to error
    }

    SW_OUT_write_today(sw, OutDom, LogInfo);
}

/** adds today's output values to week, month and year
accumulators and puts today's values in yesterday's
registers.

This is different from the Weather.c approach
which updates Yesterday's registers during the _new_day()
function. It's more logical to update yesterday just
prior to today's calculations, but there's no logical
need to perform _new_day() on the soilwater.

@param[in,out] sw Comprehensive struct of type SW_RUN containing
    all information in the simulation
@param[in,out] OutDom Struct of type SW_OUT_DOM that holds output
    information that do not change throughout simulation runs
@param[in] otyp Identifies the current module/object
@param[out] LogInfo Holds information on warnings and errors
*/
void SW_OUT_sum_today(
    SW_RUN *sw, SW_OUT_DOM *OutDom, ObjType otyp, LOG_INFO *LogInfo
) {
    OutPeriod pd;

    ForEachOutPeriod(pd) {
        collect_sums(sw, OutDom, otyp, pd, LogInfo);
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }

        // Average and reset at every period end, including the end of
        // a period that is not output (it started before the first output day)
        // `endperiod[eSW_Day]` is always TRUE
        if (sw->ModelSim->endperiod[pd]) {
            if (pd > eSW_Day) {
                average_for(sw, OutDom, otyp, pd, LogInfo);
                if (LogInfo->stopRun) {
                    return; // Exit function prematurely due to error
                }
            }

            switch (otyp) {
            case eSWC:
                memset(&sw->sw_p_accu[pd], 0, sizeof(SW_SOILWAT_OUTPUTS));
                break;
            case eWTH:
                memset(&sw->weath_p_accu[pd], 0, sizeof(SW_WEATHER_OUTPUTS));
                break;
            case eVES:
                break;
            case eVPD:
                memset(&sw->vp_p_accu[pd], 0, sizeof(SW_VEGPROD_OUTPUTS));
                break;
            default:
                LogError(
                    LogInfo,
                    LOGERROR,
                    "Invalid object type in SW_OUT_sum_today()."
                );
                return; // Exit function prematurely due to error
            }
        }
    }
}

/** `SW_OUT_write_today` is called once at the end of the day

@param[in] sw Comprehensive struct of type SW_RUN containing all
    information in the simulation
@param[in] OutDom Struct of type SW_OUT_DOM that holds output
    information that do not change throughout simulation runs
@param[out] LogInfo Holds information on warnings and errors
*/
void SW_OUT_write_today(SW_RUN *sw, SW_OUT_DOM *OutDom, LOG_INFO *LogInfo) {
    /* --------------------------------------------------- */
    /* all output values must have been summed, averaged or
     * otherwise completed before this is called [now done
     * by SW_*_sum_*<daily|yearly>()] prior.
     * This subroutine organizes only the calling loop and
     * sending the string to output.
     * Each output quantity must have a print function
     * defined and linked to SW_Output.pfunc (currently all
     * starting with 'get_').  Those funcs return a properly
     * formatted string to be output via the module variable
     * 'sw_outstr'. Furthermore, those funcs must know their
     * own time period.  This version of the program only
     * prints one period for each quantity.
     */
    /* 10-May-02 (cwb) Added conditional to interface with STEPPE.
     *           We want no output if running from STEPPE.
     * July 12, 2017: Added functionality for writing outputs for STEPPE and
     * SOILWAT since we now want output for STEPPE
     */
#ifdef SWDEBUG
    int debug = 0;
#endif

    Bool use_help;
    Bool *writeit = sw->OutRun->writeit;

    // Temporary string to hold sw_outstr before concatenating
    // to buf_soil/buf_reg
    // Silences -Wrestrict when compiling on Linux (found within -Wall)
    char tempstr[MAX_LAYERS * OUTSTRLEN];
    int k;
    int i;
    OutPeriod outPeriod;

#ifdef SW_OUTTEXT
    OutPeriod p;
    Bool fullBuffer = swFALSE;
    Bool writePd;

    char *soilWritePtr[SW_OUTNPERIODS] = {
        sw->SW_PathOutputs->buf_soil[eSW_Day],
        sw->SW_PathOutputs->buf_soil[eSW_Week],
        sw->SW_PathOutputs->buf_soil[eSW_Month],
        sw->SW_PathOutputs->buf_soil[eSW_Season],
        sw->SW_PathOutputs->buf_soil[eSW_Year]
    };
    char *regWritePtr[SW_OUTNPERIODS] = {
        sw->SW_PathOutputs->buf_reg[eSW_Day],
        sw->SW_PathOutputs->buf_reg[eSW_Week],
        sw->SW_PathOutputs->buf_reg[eSW_Month],
        sw->SW_PathOutputs->buf_reg[eSW_Season],
        sw->SW_PathOutputs->buf_reg[eSW_Year]
    };
#endif

#ifdef STEPWAT
    Bool use_help_txt;
    Bool use_help_SXW;

    char *soilAggWritePtr[SW_OUTNPERIODS] = {
        sw->SW_PathOutputs->buf_soil_agg[eSW_Day],
        sw->SW_PathOutputs->buf_soil_agg[eSW_Week],
        sw->SW_PathOutputs->buf_soil_agg[eSW_Month],
        sw->SW_PathOutputs->buf_soil_agg[eSW_Season],
        sw->SW_PathOutputs->buf_soil_agg[eSW_Year]
    };
    char *regAggWritePtr[SW_OUTNPERIODS] = {
        sw->SW_PathOutputs->buf_reg_agg[eSW_Day],
        sw->SW_PathOutputs->buf_reg_agg[eSW_Week],
        sw->SW_PathOutputs->buf_reg_agg[eSW_Month],
        sw->SW_PathOutputs->buf_reg_agg[eSW_Season],
        sw->SW_PathOutputs->buf_reg_agg[eSW_Year]
    };
#endif

#ifdef SW_OUTTEXT
    size_t writeSizeReg[SW_OUTNPERIODS] = {
        sizeof sw->SW_PathOutputs->buf_reg[eSW_Day],
        sizeof sw->SW_PathOutputs->buf_reg[eSW_Week],
        sizeof sw->SW_PathOutputs->buf_reg[eSW_Month],
        sizeof sw->SW_PathOutputs->buf_reg[eSW_Season],
        sizeof sw->SW_PathOutputs->buf_reg[eSW_Year]
    };

    size_t writeSizeSoil[SW_OUTNPERIODS] = {
        sizeof sw->SW_PathOutputs->buf_soil[eSW_Day],
        sizeof sw->SW_PathOutputs->buf_soil[eSW_Week],
        sizeof sw->SW_PathOutputs->buf_soil[eSW_Month],
        sizeof sw->SW_PathOutputs->buf_soil[eSW_Season],
        sizeof sw->SW_PathOutputs->buf_soil[eSW_Year]
    };
#endif

#ifdef STEPWAT
    size_t writeSizeSoilAgg[SW_OUTNPERIODS] = {
        sizeof sw->SW_PathOutputs->buf_soil_agg[eSW_Day],
        sizeof sw->SW_PathOutputs->buf_soil_agg[eSW_Week],
        sizeof sw->SW_PathOutputs->buf_soil_agg[eSW_Month],
        sizeof sw->SW_PathOutputs->buf_soil_agg[eSW_Season],
        sizeof sw->SW_PathOutputs->buf_soil_agg[eSW_Year]
    };
    size_t writeSizeRegAgg[SW_OUTNPERIODS] = {
        sizeof sw->SW_PathOutputs->buf_reg_agg[eSW_Day],
        sizeof sw->SW_PathOutputs->buf_reg_agg[eSW_Week],
        sizeof sw->SW_PathOutputs->buf_reg_agg[eSW_Month],
        sizeof sw->SW_PathOutputs->buf_reg_agg[eSW_Season],
        sizeof sw->SW_PathOutputs->buf_reg_agg[eSW_Year]
    };
#endif

#if defined(SW_OUTTEXT)
    char str_time[10]; // year and day/week/month header for
                       // each output row

    // We don't really need all of these buffers to init every day
    ForEachOutPeriod(p) {
        sw->SW_PathOutputs->buf_reg[p][0] = '\0';
        sw->SW_PathOutputs->buf_soil[p][0] = '\0';

#ifdef STEPWAT
        sw->SW_PathOutputs->buf_reg_agg[p][0] = '\0';
        sw->SW_PathOutputs->buf_soil_agg[p][0] = '\0';
#endif
    }
#else
    (void) LogInfo;
#endif

#ifdef SWDEBUG
    if (debug) {
        sw_printf(
            "'SW_OUT_write_today': %dyr-%dmon-%dwk-%ddoy: ",
            sw->ModelSim->year,
            sw->ModelSim->month,
            sw->ModelSim->week,
            sw->ModelSim->doy
        );
    }
#endif
    // Loop over output types/keys, over used output time
    // periods, call formatting functions `get_XXX`, and
    // concatenate for one row of `csv`-output
    ForEachOutKey(k) {
#ifdef SWDEBUG
        if (debug) {
            sw_printf("key=%d=%s: ", k, key2str[k]);
        }
#endif

        if (!OutDom->use[k]) {
            continue;
        }

        for (i = 0; i < OutDom->used_OUTNPERIODS; i++) {

            outPeriod = OutDom->timeSteps[k][i];
            use_help = (Bool) (outPeriod != eSW_NoTime && writeit[outPeriod]);

#ifdef STEPWAT
            use_help_txt = use_help;
            use_help_SXW = (Bool) (OutDom->timeSteps_SXW[k][i] != eSW_NoTime &&
                                   writeit[OutDom->timeSteps_SXW[k][i]]);
            use_help = (Bool) (use_help_txt || use_help_SXW);
#endif

            if (!use_help) {
                continue; // don't call any `get_XXX` function
            }

#if defined(SOILWAT) && !defined(SWNETCDF)
#ifdef SWDEBUG
            if (debug) {
                sw_printf(
                    " call pfunc_text(%d=%s))", outPeriod, pd2str[outPeriod]
                );
            }
#endif
            OutDom->pfunc_text[k](outPeriod, sw, LogInfo);

#elif defined(RSOILWAT) || defined(SWNETCDF)
#ifdef SWDEBUG
            if (debug) {
                sw_printf(
                    " call pfunc_mem(%d=%s))", outPeriod, pd2str[outPeriod]
                );
            }
#endif
            OutDom->pfunc_mem[k](outPeriod, sw, OutDom);

#elif defined(STEPWAT)
            if (use_help_SXW) {
#ifdef SWDEBUG
                if (debug) {
                    sw_printf(
                        " call pfunc_SXW(%d=%s))",
                        OutDom->timeSteps_SXW[k][i],
                        pd2str[OutDom->timeSteps_SXW[k][i]]
                    );
                }
#endif
                OutDom->pfunc_SXW[k](
                    OutDom->timeSteps_SXW[k][i], sw, OutDom, LogInfo
                );
                if (LogInfo->stopRun) {
                    return;
                }
            }

            if (!use_help_txt) {
                continue; // SXW output complete; skip to next output period
            }

            if (OutDom->prepare_IterationSummary) {
#ifdef SWDEBUG
                if (debug) {
                    sw_printf(
                        " call pfunc_agg(%d=%s))", outPeriod, pd2str[outPeriod]
                    );
                }
#endif
                OutDom->pfunc_agg[k](outPeriod, sw, OutDom, LogInfo);
                if (LogInfo->stopRun) {
                    return;
                }
            }

            if (OutDom->print_SW_Output) {
                outPeriod = OutDom->timeSteps[k][i];
#ifdef SWDEBUG
                if (debug) {
                    sw_printf(
                        " call pfunc_text(%d=%s))", outPeriod, pd2str[outPeriod]
                    );
                }
#endif
                OutDom->pfunc_text[k](outPeriod, sw, LogInfo);
            }
#endif
            if (LogInfo->stopRun) {
                return;
            }

#ifdef SWDEBUG
            if (debug) {
                sw_printf(" ... ok");
            }
#endif

#if defined(SW_OUTTEXT)
            /* concatenate formatted output for one row of `csv`- files */
            if (OutDom->print_SW_Output) {
                (void) sw_memccpy(
                    tempstr,
                    sw->OutRun->sw_outstr,
                    '\0',
                    (size_t) (MAX_LAYERS * OUTSTRLEN)
                );

                if (OutDom->has_sl[k]) {
                    fullBuffer = sw_memccpy_inc(
                        (void **) &soilWritePtr[outPeriod],
                        (soilWritePtr[outPeriod] +
                         sizeof soilWritePtr[outPeriod] - 1),
                        (void *) tempstr,
                        '\0',
                        &writeSizeSoil[outPeriod]
                    );
                } else {
                    fullBuffer = sw_memccpy_inc(
                        (void **) &regWritePtr[outPeriod],
                        (regWritePtr[outPeriod] +
                         sizeof regWritePtr[outPeriod] - 1),
                        (void *) tempstr,
                        '\0',
                        &writeSizeReg[outPeriod]
                    );
                }
                if (fullBuffer) {
                    reportFullBuffer(LOGERROR, LogInfo);
                    return;
                }
            }


#ifdef STEPWAT
            if (OutDom->print_IterationSummary) {
                (void) sw_memccpy(
                    tempstr,
                    sw->OutRun->sw_outstr_agg,
                    '\0',
                    (size_t) (MAX_LAYERS * OUTSTRLEN)
                );

                if (OutDom->has_sl[k]) {
                    fullBuffer = sw_memccpy_inc(
                        (void **) &soilAggWritePtr[outPeriod],
                        (soilAggWritePtr[outPeriod] +
                         sizeof soilAggWritePtr[outPeriod] - 1),
                        (void *) tempstr,
                        '\0',
                        &writeSizeSoilAgg[outPeriod]
                    );
                } else {
                    fullBuffer = sw_memccpy_inc(
                        (void **) &regAggWritePtr[outPeriod],
                        (regAggWritePtr[outPeriod] +
                         sizeof regAggWritePtr[outPeriod] - 1),
                        (void *) tempstr,
                        '\0',
                        &writeSizeRegAgg[outPeriod]
                    );
                }
                if (fullBuffer) {
                    reportFullBuffer(LOGERROR, LogInfo);
                    return;
                }
            }
#endif
#else
            (void) tempstr;
#endif
        } // end of loop across `used_OUTNPERIODS`
    } // end of loop across output keys

#if defined(SW_OUTTEXT)
    int fprintRes = 0;

    // write formatted output to csv-files
    ForEachOutPeriod(p) {
        writePd = swFALSE;
        ForEachOutKey(k) { writePd = (Bool) (writePd || writeit[p]); }

        if (OutDom->use_OutPeriod[p] && writePd) {
            get_outstrleader(p, sizeof str_time, sw->ModelSim, str_time);

            if (sw->SW_PathOutputs->make_regular[p]) {
                if (OutDom->print_SW_Output) {
                    fprintRes = fprintf(
                        sw->SW_PathOutputs->fp_reg[p],
                        "%s%s\n",
                        str_time,
                        sw->SW_PathOutputs->buf_reg[p]
                    );

                    if (fprintRes < 0) {
                        LogError(
                            LogInfo,
                            LOGERROR,
                            "Could not write values to \"regular\" CSVs."
                        );
                        return; /* Exit prematurely due to error */
                    }

                    // STEPWAT2 needs a fflush for yearly output;
                    // other time steps, the soil-layer files, and SOILWAT2
                    // work fine without it...
                    if (fflush(sw->SW_PathOutputs->fp_reg[p]) == EOF) {
                        LogError(
                            LogInfo,
                            LOGERROR,
                            "Could not write flush values to \"regular\" "
                            "CSVs."
                        );
                        return; /* Exit prematurely due to error */
                    }
                }

#ifdef STEPWAT
                if (OutDom->print_IterationSummary) {
                    fprintRes = fprintf(
                        sw->SW_PathOutputs->fp_reg_agg[p],
                        "%s%s\n",
                        str_time,
                        sw->SW_PathOutputs->buf_reg_agg[p]
                    );

                    if (fprintRes < 0) {
                        LogError(
                            LogInfo,
                            LOGERROR,
                            "Could not write values to \"regular\" "
                            "aggregation "
                            "iteration files."
                        );
                        return; /* Exit prematurely due to error */
                    }
                }
#endif
            }

            if (sw->SW_PathOutputs->make_soil[p]) {
                if (OutDom->print_SW_Output) {
                    fprintRes = fprintf(
                        sw->SW_PathOutputs->fp_soil[p],
                        "%s%s\n",
                        str_time,
                        sw->SW_PathOutputs->buf_soil[p]
                    );

                    if (fprintRes < 0) {
                        LogError(
                            LogInfo,
                            LOGERROR,
                            "Could not write values to \"soil\" output "
                            "files."
                        );
                        return; /* Exit prematurely due to error */
                    }
                }

#ifdef STEPWAT
                if (OutDom->print_IterationSummary) {
                    fprintRes = fprintf(
                        sw->SW_PathOutputs->fp_soil_agg[p],
                        "%s%s\n",
                        str_time,
                        sw->SW_PathOutputs->buf_soil_agg[p]
                    );

                    if (fprintRes < 0) {
                        LogError(
                            LogInfo,
                            LOGERROR,
                            "Could not write values to \"soil\" "
                            "aggregation "
                            "iteration files."
                        );
                        return; /* Exit prematurely due to error */
                    }
                }
#endif
            }
        }
    }
#endif

#ifdef SWDEBUG
    if (debug) {
        sw_printf("'SW_OUT_write_today': completed\n");
    }
#endif
}

/**
@brief create all of the user-specified output files.

@param[in,out] SW_PathOutputs Struct of type SW_PATH_OUTPUTS which
holds basic information about output files and values
@param[in] SW_Domain Struct of type SW_DOMAIN holding constant
    temporal/spatial information for a set of simulation runs
@param[out] LogInfo Holds information on warnings and errors

@note Call this routine at the beginning of the main program run, but
after SW_OUT_read() which sets the global variable use_OutPeriod.
*/
void SW_OUT_create_files(
    SW_PATH_OUTPUTS *SW_PathOutputs, SW_DOMAIN *SW_Domain, LOG_INFO *LogInfo
) {

#if defined(SOILWAT)
    if (LogInfo->printProgressMsg) {
        SW_MSG_ROOT("is creating output files ...", SW_Domain->rank);
    }
#endif

#if defined(SW_OUTTEXT) || defined(SWNETCDF)
    if (SW_Domain->rank == ROOT_PROC) {
        if (DirExists(SW_Domain->SW_PathInputs.outputPrefix)) {
            /* Remove files in output directory (txt-mode: *; nc-mode:
             * *.csv) */
            SW_F_CleanOutDir(SW_Domain->SW_PathInputs.outputPrefix, LogInfo);
        } else {
            MkDir(SW_Domain->SW_PathInputs.outputPrefix, LogInfo);
        }
        if (LogInfo->stopRun) {
            return; /* Exit prematurely due to error */
        }
    }
#endif

#if defined(SOILWAT) && defined(SW_OUTTEXT)
    SW_OUT_create_textfiles(
        &SW_Domain->OutDom,
        SW_PathOutputs,
        SW_Domain->nMaxSoilLayers,
        SW_Domain->SW_PathInputs.txtInFiles,
        LogInfo
    );

#elif defined(SWNETCDF)
    SW_NCOUT_create_output_files(
        SW_Domain->SW_PathInputs.ncInFiles[eSW_InDomain][vNCdom],
        SW_Domain->isSimDomDiscrete,
        SW_Domain->SW_PathInputs.outputPrefix,
        SW_Domain,
        SW_Domain->OutDom.nvar_OUT,
        SW_Domain->OutDom.nsl_OUT,
        SW_Domain->OutDom.npft_OUT,
        SW_Domain->hasConsistentSoilLayerDepths,
        SW_Domain->depthsAllSoilLayers,
        SW_Domain->OutDom.netCDFOutput.strideOutYears,
        SW_Domain->startyr,
        SW_Domain->endyr,
        SW_Domain->OutDom.netCDFOutput.baseCalendarYear,
        SW_PathOutputs,
        LogInfo
    );

#else
    (void) SW_PathOutputs;
    (void) SW_Domain;
    (void) LogInfo;
#endif
}

/**
@brief Calculate the number of columns for an output key

@param[in,out] SW_Domain Struct of type SW_DOMAIN holding constant
    temporal/spatial information for a set of simulation runs;
    update with new `ncol_OUT`
@param[out] LogInfo Holds information on warnings and errors
*/
void SW_OUT_sum_ncols(SW_DOMAIN *SW_Domain, LOG_INFO *LogInfo) {
    SW_OUT_DOM *OutDom = &SW_Domain->OutDom;

    int key;
    int ivar;
    int tmp;

    Bool useVar = swTRUE;

#if defined(SW_OUTARRAY) && !defined(SWNETCDF)
    size_t size;
    OutPeriod outPd;
    Bool usePd;
#endif

    ForEachOutKey(key) {
        OutDom->ncol_OUT[key] = 0;

        if (!OutDom->use[key]) {
            continue;
        }

        for (ivar = 0; ivar < OutDom->nvar_OUT[key]; ivar++) {
#if defined(SWNETCDF)
            useVar = OutDom->netCDFOutput.reqOutputVars[key][ivar];
#endif

            tmp = 1; // variable has dimension T

            if (OutDom->nsl_OUT[key][ivar] > 0) {
                // variable has dimension TZ
                tmp *= OutDom->nsl_OUT[key][ivar];
            }

            if (OutDom->npft_OUT[key][ivar] > 0) {
                // variable has dimension TV or TZV
                tmp *= OutDom->npft_OUT[key][ivar];
            }

            OutDom->ncol_OUT[key] += (useVar ? tmp : 0);

#if defined(SW_OUTARRAY) && !defined(SWNETCDF)
            ForEachOutPeriod(outPd) {
                size = OutDom->nrow_OUT[key][outPd] *
                       (OutDom->ncol_OUT[key] + ncol_TimeOUT[outPd]);

                usePd = OutDom->use_OutPeriod[outPd];

                SW_Domain->SW_ConstInfo.OutRun.nP_OUT[key][outPd] =
                    usePd ? size : 0;
            }
#endif
        }

        if (OutDom->ncol_OUT[key] > SW_NOUTCOLS) {
            LogError(
                LogInfo,
                LOGERROR,
                "Programmer: Output group %s (key = %d) has "
                "more columns (n = %d) than the maximum (%d).",
                key2str[key],
                key,
                OutDom->ncol_OUT[key],
                SW_NOUTCOLS
            );
            return; /* Exit prematurely due to error */
        }
    }
}

/**
@brief close all of the user-specified output files.

call this routine at the end of the program run.

@param[in,out] SW_PathOutputs Struct of type SW_PATH_OUTPUTS which holds
basic information about output files and values
@param[in] OutDom Struct of type SW_OUT_DOM that holds output
    information that do not change throughout simulation runs
@param[out] LogInfo Holds information on warnings and errors
*/
void SW_OUT_close_files(
    SW_PATH_OUTPUTS *SW_PathOutputs, SW_OUT_DOM *OutDom, LOG_INFO *LogInfo
) {

#if defined(SW_OUTTEXT)
    SW_OUT_close_textfiles(SW_PathOutputs, OutDom, LogInfo);
#elif defined(SWNETCDF)
    SW_NCOUT_close_out_files(SW_PathOutputs->openOutFileIDs);
    (void) LogInfo;
    (void) OutDom;
#else
    (void) SW_PathOutputs;
    (void) OutDom;
    (void) LogInfo;
#endif
}

void echo_outputs(SW_OUT_DOM *OutDom, LOG_INFO *LogInfo) {
    int k;
    int index;
    char errstr[MAX_ERROR];
    size_t writeSize = MAX_ERROR;
    char *writePtr = errstr;
    char *endErrstr = errstr + sizeof errstr - 1;
    char *cpyPtr = NULL;
    const int numWriteStrs = 4;
    Bool fullBuffer = swFALSE;

    const char *errStrHeader = "---------------------------\nKey ";

    const char *errStrFooter =
        "\n----------  End of Output Configuration ---------- \n";

    const char *errStrConf =
        "\n===============================================\n"
        "  Output Configuration:\n";

    char *writeStrs[] = {
        (char *) errStrHeader,
        (char *) key2str[0], /* Overwrite in loop below */
        (char *) "\n\tSummary Type: ",
        (char *) styp2str[0] /* Overwrite in loop below */
    };

    fullBuffer = sw_memccpy_inc(
        (void **) &writePtr, endErrstr, (void *) errStrConf, '\0', &writeSize
    );
    if (fullBuffer) {
        goto printOutput;
    }

    ForEachOutKey(k) {
        if (!OutDom->use[k]) {
            continue;
        }

        writeStrs[1] = (char *) key2str[k];
        writeStrs[3] = (char *) styp2str[OutDom->sumtype[k]];

        for (index = 0; index < numWriteStrs; index++) {
            cpyPtr = writeStrs[index];

            fullBuffer = sw_memccpy_inc(
                (void **) &writePtr,
                endErrstr,
                (void *) cpyPtr,
                '\0',
                &writeSize
            );
            if (fullBuffer) {
                goto printOutput;
            }
        }
    }

    fullBuffer = sw_memccpy_inc(
        (void **) &writePtr, endErrstr, (void *) errStrFooter, '\0', &writeSize
    );

printOutput:
    if (fullBuffer) {
        reportFullBuffer(LOGWARN, LogInfo);
    }

    sw_printf("%s\n", errstr);
}

void echo_all_inputs(SW_RUN *sw, SW_OUT_DOM *OutDom, LOG_INFO *LogInfo) {

    if (!sw->VegEstabIn.use) {
        sw_printf("Establishment not used.\n");
    }

    echo_inputs(
        sw->SiteIn,
        &sw->SiteSim,
        &sw->RunIn.ModelRunIn,
        &sw->RunIn.SoilRunIn,
        sw->RunIn.SiteRunIn.n_layers,
        sw->RunIn.SiteRunIn.Tsoil_constant
    );
    echo_VegEstab(
        sw->RunIn.SoilRunIn.width,
        &sw->VegEstabIn.parms,
        sw->VegEstabIn.count,
        LogInfo
    );
    echo_VegProd(&sw->RunIn.VegProdRunIn, sw->VegProdIn);
    echo_outputs(OutDom, LogInfo);
}

/**
 * @brief Deep copy the struct SW_OUT_DOM
 *
 * @param[in] source Source instance of SW_OUT_DOM
 * @param[out] dest Destination instance of SW_OUT_DOM
 * @param[out] LogInfo Holds information on warnings and errors
 */
void SW_OUTDOM_deepCopy(
    SW_OUT_DOM *source, SW_OUT_DOM *dest, LOG_INFO *LogInfo
) {

    int k;
    int i;

    /* Copies output pointers as well */
    memcpy(dest, source, sizeof(*dest));

    ForEachOutKey(k) {
        for (i = 0; i < SW_NOUTCOLS; i++) {
            if (!isnull(source->colnames_OUT[k][i])) {

                dest->colnames_OUT[k][i] =
                    Str_Dup(source->colnames_OUT[k][i], LogInfo);
                if (LogInfo->stopRun) {
                    return; // Exit function prematurely due to error
                }
            }
        }

#if defined(RSOILWAT)
        if (!isnull(source->outfile[k])) {
            dest->outfile[k] = Str_Dup(source->outfile[k], LogInfo);
            if (LogInfo->stopRun) {
                return;
            }
        }
#endif

#if defined(SWNETCDF)
        int varNum;
        int attNum;

        SW_NETCDF_OUT *netCDFOut_src = &source->netCDFOutput;
        SW_NETCDF_OUT *netCDFOut_dest = &dest->netCDFOutput;

        if (source->nvar_OUT[k] > 0 && source->use[k]) {
            if (!isnull(netCDFOut_src->reqOutputVars[k])) {
                SW_NC_alloc_req(
                    &netCDFOut_dest->reqOutputVars[k],
                    source->nvar_OUT[k],
                    LogInfo
                );
                if (LogInfo->stopRun) {
                    return; // Exit function prematurely due to error
                }

                for (varNum = 0; varNum < source->nvar_OUT[k]; varNum++) {
                    netCDFOut_dest->reqOutputVars[k][varNum] =
                        netCDFOut_src->reqOutputVars[k][varNum];

                    if (netCDFOut_dest->reqOutputVars[k][varNum]) {
                        for (attNum = 0; attNum < NUM_OUTPUT_INFO; attNum++) {
                            if (!isnull(netCDFOut_src->outputVarInfo[k][varNum]
                                                                    [attNum])) {
                                netCDFOut_dest
                                    ->outputVarInfo[k][varNum][attNum] =
                                    Str_Dup(
                                        netCDFOut_src
                                            ->outputVarInfo[k][varNum][attNum],
                                        LogInfo
                                    );
                                if (LogInfo->stopRun) {
                                    return; // Exit function prematurely due
                                            // to error
                                }
                            }
                        }

                        netCDFOut_dest->units_sw[k][varNum] = Str_Dup(
                            netCDFOut_src->units_sw[k][varNum], LogInfo
                        );
                        if (LogInfo->stopRun) {
                            return; // Exit function prematurely due
                                    // to error
                        }
                    }
                }
            }

        } else {
            netCDFOut_dest->reqOutputVars[k] = NULL;
            netCDFOut_dest->outputVarInfo[k] = NULL;
            netCDFOut_dest->units_sw[k] = NULL;
            netCDFOut_dest->uconv[k] = NULL;
        }
#endif
    }
}

/**
@brief Update daily output information for the new day

Output is written for today (daily output) if today is on or after the first
output day, and for a week, month, season, or year if today ends the period
and the period started on or after the first output day
(only complete periods are output, see SW_MDL_is_output_period()).

@param[in] SW_ModelSim Struct of type SW_MODEL_SIM holding basic
intermediate time information about the simulation run
@param[out] OutRun Struct of type SW_OUT_RUN that holds output
information that may change throughout simulation runs
@param[in] firstOutYr Calendar year of the first output day
    (first year of the simulation)
@param[in] firstOutDoy Day of year of the first output day (StartDoy)
*/
void SW_OUT_new_day(
    const SW_MODEL_SIM *SW_ModelSim,
    SW_OUT_RUN *OutRun,
    TimeInt firstOutYr,
    TimeInt firstOutDoy
) {
    /* `csv`-files assume anyhow that first/last are identical for
        every output type/key */

    Bool *writeit = OutRun->writeit;
    Bool isOutPeriod;
    OutPeriod pd;

#if defined(SW_OUTARRAY) && !defined(SWNETCDF)
    size_t row;
    int key;
#endif

    ForEachOutPeriod(pd) {
        isOutPeriod =
            SW_MDL_is_output_period(SW_ModelSim, pd, firstOutYr, firstOutDoy);
        writeit[pd] = (Bool) ((pd == eSW_Day || SW_ModelSim->endperiod[pd]) &&
                              isOutPeriod);

#if defined(SW_OUTARRAY) && !defined(SWNETCDF)
        // Array-based output: rows are aligned to the calendar
        if (writeit[pd]) {
            row = SW_OUT_calendar_row(
                pd, firstOutYr, SW_ModelSim->year, SW_ModelSim->doy
            );
            ForEachOutKey(key) { OutRun->irow_OUT[key][pd] = row; }
        }
#endif
    }
}

/*==================================================================*/
/**
  @defgroup out_algo Description of the output algorithm


  __In summary:__

  The function SW_CTL_run_current_year() in file SW_Control.c calls:
    - the function end_day() in file SW_Control.c, for each day, which in
  turn calls collect_values()

  The function collect_values()
    -# calls SW_OUT_sum_today() for each of the \ref ObjType `otype`
      that produce output, i.e., `eSWC`, `eWTH`, `eVES`, and `eVPD`.
      SW_OUT_sum_today() loops over each \ref OutPeriod `pd`
      - calls collect_sums() with arguments `otype` and `pd` which calls
        the output summing function corresponding to its \ref ObjType
  argument `otype`, i.e., one of the functions sumof_swc(), sumof_wth(),
        sumof_ves(), or sumof_vpd, in order to sum up the daily values in
  the corresponding output accumulator `p_accu[pd]` variables.
      - if today is the end of a day/week/month/year period
        -# calls average_for() with arguments `otype` and `pd` which
          -# loops over all output keys `k`
          -# divides the summed values by the duration of the specific
  output period
          -# fills the output aggregator `p_oagg[pd]` variables
        -# resets the memory of the output accumulator `p_accu[d]` variables

    -# calls SW_OUT_write_today() which loops over each \ref OutKey `k` and
      loops over each \ref OutPeriod `pd` and, depending on application (see
      details below):
      - calls the appropriate output formatter function `get_XXX` via its
        pointer stored in `OutDom.pfunc_XXX`
      - writes output to file(s) and/or passes output in-memory

  There are four types of outputs and thus four types of output formatter
  functions `get_XXX` in file \ref SW_Output_get_functions.c
    - output to text files of current simulation:
      - output formatter function such as `get_XXX_text` which prepares a
        formatted text string in the variable sw_outstr found in SW_OUT_RUN
  which is concatenated and written to the text files by
  SW_OUT_write_today()
      - these output formatter functions are assigned to pointers
        `OutDom.pfunc_text[k]` and called by SW_OUT_write_today()
      - currently used by `SOILWAT2-standalone` and by `STEPWAT2` if
  executed with its `-i flag`

    - output to text files of values that are aggregated across several
      simulations (mean and SD of values)
      - output formatter function such as `get_XXX_agg` which
        - calculate a cumulative running mean and SD for the output values
  in the pointer array variables `SW_OUT_RUN.p_OUT` and `SW_OUT_RUN.p_OUTsd`
        - if `print_IterationSummary` is `TRUE` (i.e., for the last
  simulation run = last iteration in `STEPWAT2` terminology), prepare a
  formatted text string in the global variable \ref sw_outstr_agg which is
  concatenated and written to the text files by SW_OUT_write_today()
      - these output formatter functions are assigned to pointers
        `OutDom.pfunc_agg[k]` and called by SW_OUT_write_today()
      - currently used by `STEPWAT2` if executed with its `-o flag`

    - in-memory output via `STEPWAT2` variable `SXW`
      - the variable `SXW` is defined by `STEPWAT2` in its struct
  `stepwat_st`
      - the function SW_OUT_set_SXWrequests() instructs the output code to
        pass these outputs independently of any text output requested by an
  user
      - output formatter function such as `get_XXX_SWX` which pass the
  correct values directly in the appropriate slots of `SXW` for the correct
  time step
      - these output formatter functions are assigned to pointers
        `OutDom.pfunc_SXW[k]` and called by SW_OUT_write_today()
      - currently used by `STEPWAT2` if executed with its `-s flag`, i.e.,
        whenever `STEPWAT2` is run with `SOILWAT2`

    - in-memory output via pointer array variable `p_OUT`
      - output formatter function such as `get_XXX_mem` which store the
  correct values directly in the appropriate elements of `SW_OUT_RUN.p_OUT`
      - these output formatter functions are assigned to pointers
        `OutDom.pfunc_mem[k]` and called by SW_OUT_write_today()
      - currently used by `rSOILWAT2` and netCDF-enabled SOILWAT2-specific
        modes SWNETCDF/SWNC/SWMPI
*/
