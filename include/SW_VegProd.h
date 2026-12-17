/********************************************************/
/********************************************************/
/*  Source file: SW_VegProd.h
 Type: header
 Application: SOILWAT - soilwater dynamics simulator
 Purpose: Support routines and definitions for
 vegetation production parameter information.
 History:

 (8/28/01) -- INITIAL CODING - cwb

 11/16/2010	(drs) added LAIforest, biofoliage_for, lai_conv_for,
 TypeGrassOrShrub, TypeForest to SW_VEGPROD

 02/22/2011	(drs) added variable litter_for to SW_VEGPROD

 08/22/2011	(drs) added variable veg_height [MAX_MONTHS] to SW_VEGPROD

 09/08/2011	(drs) struct SW_VEGPROD now contains an element each for the
 types grasses, shrubs, and trees, as well as a variable describing the relative
 composition of vegetation by grasses, shrubs, and trees (changed from Bool to
 RealD types) the earlier SW_VEGPROD variables describing the vegetation is now
 contained in an additional struct VegType

 09/08/2011	(drs) added variables tanfunc_t tr_shade_effects, and RealD
 shade_scale and shade_deadmax to struct VegType (they were previously hidden in
 code in SW_Flow_lib.h)

 09/08/2011	(drs) moved all hydraulic redistribution variables from
 SW_Site.h to struct VegType

 09/08/2011	(drs) added variables RealD veg_intPPT_a, veg_intPPT_b,
 veg_intPPT_c, veg_intPPT_d to struct VegType for parameters in intercepted rain
 = (a + b*veg) + (c+d*veg) * ppt; Grasses+Shrubs: veg=vegcov, Trees: veg=LAI,
 which were previously hidden in code in SW_Flow_lib.c

 09/09/2011	(drs) added variable RealD EsTpartitioning_param to struct
 VegType as parameter for partitioning of bare-soil evaporation and
 transpiration as in Es = exp(-param*LAI)

 09/09/2011	(drs) added variable RealD Es_param_limit to struct VegType as
 parameter for for scaling and limiting bare soil evaporation rate: if totagb >
 Es_param_limit then no bare-soil evaporation

 09/13/2011	(drs) added variables RealD litt_intPPT_a, litt_intPPT_b,
 litt_intPPT_c, litt_intPPT_d to struct VegType for parameters in litter
 intercepted rain = (a + b*litter) + (c+d*litter) * ppt, which were previously
 hidden in code in SW_Flow_lib.c

 09/13/2011	(drs)	added variable RealD canopy_height_constant to struct
 VegType; if > 0 then constant canopy height [cm] and overriding
 cnpy-tangens=f(biomass)

 09/15/2011	(drs)	added variable RealD albedo to struct VegType
 (previously in SW_Site.h struct SW_SITE)

 09/26/2011	(drs)	added a daily variable for each monthly input in struct
 VegType: RealD litter_daily, biomass_daily, pct_live_daily, veg_height_daily,
 lai_conv_daily, lai_conv_daily, lai_live_daily, pct_cover_daily, vegcov_daily,
 biolive_daily, biodead_daily, total_agb_daily each of [MAX_DAYS]

 09/26/2011	(dsr)	removed monthly variables RealD veg_height, lai_live,
 pct_cover, vegcov, biolive, biodead, total_agb each [MAX_MONTHS] from struct
 VegType because replaced with daily records

 02/04/2012	(drs)	added variable RealD SWPcrit to struct VegType: critical
 soil water potential below which vegetation cannot sustain transpiration

 01/29/2013	(clk) added variable RealD bare_cov.fCover to now allow for bare
 ground as a part of the total vegetation.

 01/31/2013	(clk)	added varilabe RealD bare_cov.albedo instead of creating
 a bare_cov VegType, because only need albedo and not the other data members

 04/09/2013	(clk) changed the variable name swp50 to swpMatric50. Therefore
 also updated the use of swp50 to swpMatric50 in SW_VegProd.c and SW_Flow.c.

 07/09/2013	(clk)	add the variables forb and forb.cov.fCover to SW_VEGPROD
 */
/********************************************************/
/********************************************************/

#ifndef SW_VEGPROD_H
#define SW_VEGPROD_H

#include "include/generic.h"        // for Bool
#include "include/SW_datastructs.h" // for SW_VEGPROD_INPUTS, SW_MODEL, SW_WEATHER_HIST
#include "include/SW_Defines.h" // for LyrIndex, NVEGTYPES, MAX_LAYERS,

#ifdef __cplusplus
extern "C" {
#endif

/** An integer representing the index of the biomass multipliers in the \
  VegType#co2_multipliers 2D array. */
#define BIO_INDEX 0

/** An integer representing the index of the WUE multipliers in the \
  VegType#co2_multipliers 2D array. */
#define WUE_INDEX 1

/* =================================================== */
/*            Externed Global Variables                */
/* --------------------------------------------------- */
extern const char *const key2veg[NVEGTYPES];

/* Values of SW_VEGPROD_INPUTS.veg_method */

/** Vegetation from user inputs (fixed values, see
    SW_VEGPROD_INPUTS.veg_method) */
#define VEG_METHOD_FILE 0

/** Fixed fractional cover of vegetation types estimated from climate
    summarized across all simulation years (biomass and phenology from user
    inputs; see SW_VEGPROD_INPUTS.veg_method) */
#define VEG_METHOD_LONG_EST 1

/** Dynamic vegetation estimated every year from climate summarized across
    short- and long-term moving windows and from soil conditions (see
    SW_VEGPROD_INPUTS.veg_method) */
#define VEG_METHOD_DYN_EST 2

/* =================================================== */
/*             Global Function Declarations            */
/* --------------------------------------------------- */

void SW_VPD_alloc_co2(
    SW_VEGPROD_SIM *VegProdSim, size_t n_years, LOG_INFO *LogInfo
);

void SW_VPD_alloc_nyear_arrays(
    TimeInt n_years,
    Bool annTempOnly,
    SW_VEGPROD_SIM *SW_VegProdSim,
    LOG_INFO *LogInfo
);

double calc_perc_var_in_soil_profile(
    const double vals[],
    double depths[],
    const double widths[],
    LyrIndex n_layers,
    Bool first3cm
);

double calc_awhc(
    double swcBulk_fieldcap[], double swcBulk_wiltpt[], LyrIndex n_layers
);

void calc_const_dynamic_veg_info(
    SW_SOIL_SIM *SW_SoilSim,
    SW_SOIL_RUN_INPUTS *SW_SoilRunIn,
    SW_SITE_SIM *SW_SiteSim,
    LyrIndex n_layers
);

void calc_yearly_hist_vals(
    SW_WEATHER_HIST *SW_WeathHist,
    SW_MODEL_SIM *SW_ModelSim,
    TimeInt yearIndex,
    Bool annTempOnly,
    SW_VEGPROD_SIM *SW_VegProdSim
);

void calc_veg_predictor_vals(
    TimeInt yearIndex,
    TimeInt nYearsDynamicShort,
    TimeInt nYearsDynamicLong,
    SW_VEGPROD_SIM *SW_VegProdSim
);

void calc_CONUS_vegcov_2025(
    SW_SOIL_SIM *ss, SW_VEGPROD_SIM *vps, double *RelAbundanceL0
);

void update_veg_yearly(
    SW_SOIL_SIM *SW_SoilSim,
    TimeInt yearIndex,
    TimeInt nYearsDynamicShort,
    TimeInt nYearsDynamicLong,
    Bool annTempOnly,
    SW_VEGPROD_SIM *SW_VegProdSim,
    SW_VEGPROD_RUN_INPUTS *SW_VegProdRunIn
);


void SW_VPD_read(
    SW_VEGPROD_INPUTS *SW_VegProdIn,
    SW_VEGPROD_SIM *SW_VegProdSim,
    SW_VEGPROD_RUN_INPUTS *SW_VegProdRunIn,
    char *txtInFiles[],
    LOG_INFO *LogInfo
);

void SW_VPD_new_year(
    SW_WEATHER_HIST *SW_YearWeathHist,
    SW_MODEL_SIM *SW_ModelSim,
    SW_VEGPROD_SIM *SW_VegProdSim,
    SW_SOIL_SIM *SW_SoilSim,
    Bool isBiomAsIf100Cover,
    int veg_method,
    TimeInt weatherYearIndex,
    TimeInt nYearsDynamicShort,
    TimeInt nYearsDynamicLong,
    unsigned int methodMaxDepthSoilTemperature,
    SW_VEGPROD_RUN_INPUTS *SW_VegProdRunIn,
    VegTypeSim *vegSim,
    VegTypeIn *vegIn,
    LOG_INFO *siteLog
);

void SW_VPD_calc_daily_veg(
    SW_MODEL_SIM *SW_ModelSim,
    SW_VEGPROD_RUN_INPUTS *SW_VegProdRunIn,
    Bool isBiomAsIf100Cover,
    VegTypeSim *vegSim,
    VegTypeIn *vegIn
);

void SW_VPD_restart_within_year(
    SW_WEATHER_HIST *SW_YearWeathHist,
    SW_MODEL_SIM *SW_ModelSim,
    int veg_method,
    TimeInt weatherYearIndex,
    unsigned int methodMaxDepthSoilTemperature,
    SW_VEGPROD_SIM *SW_VegProdSim
);

void fixVegCoverInputs(
    SW_VEGPROD_RUN_INPUTS *SW_VegProdRunIn, LOG_INFO *LogInfo
);

void SW_VPD_construct(
    SW_VEGPROD_INPUTS *SW_VegProdIn,
    SW_VEGPROD_RUN_INPUTS *SW_VegProdRunIn,
    SW_VEGPROD_OUTPUTS vp_p_oagg[],
    SW_VEGPROD_OUTPUTS vp_p_accu[]
);

void SW_VPD_deconstruct(SW_VEGPROD_SIM *SW_VegProdSim);

void estimateVegetationFromClimate(
    SW_VEGPROD_RUN_INPUTS *SW_VegProdRunIn,
    SW_WEATHER_HIST *Weather_hist,
    SW_MODEL_INPUTS *SW_ModelIn,
    Bool inNorthHem,
    int veg_method,
    LOG_INFO *LogInfo
);

void estimatePotNatVegComposition(
    double meanTemp_C,
    double PPT_cm,
    double meanTempMon_C[],
    const double PPTMon_cm[],
    double inputValues[],
    double shrubLimit,
    double SumGrassesFraction,
    double C4Variables[],
    Bool fillEmptyWithBareGround,
    Bool inNorthHem,
    Bool warnExtrapolation,
    Bool fixBareGround,
    double *grassOutput,
    double *RelAbundanceL0,
    double *RelAbundanceL1,
    double *RelAbundanceL2,
    LOG_INFO *LogInfo
);

double cutZeroInf(double testValue);

void uniqueIndices(
    const int arrayOne[],
    const int arrayTwo[],
    int arrayOneSize,
    int arrayTwoSize,
    int *finalIndexArray,
    int *finalIndexArraySize,
    LOG_INFO *LogInfo
);

void SW_VPD_init_ptrs(SW_VEGPROD_SIM *SW_VegProdSim);

void SW_VPD_init_run_mem(
    int veg_method,
    unsigned int methodMaxDepthSoilTemperature,
    TimeInt n_years,
    TimeInt spinupDuration,
    SW_VEGPROD_SIM *SW_VegProdSim,
    LOG_INFO *main_LogInfo
);

void SW_VPD_init_run_calc(SW_RUN *sw, LOG_INFO *siteLog);

void checkVegetationInputs(
    SW_VEGPROD_INPUTS *SW_VegProdIn,
    SW_VEGPROD_RUN_INPUTS *SW_VegProdRunIn,
    LOG_INFO *LogInfo
);

void checkVegetationRun(
    SW_VEGPROD_RUN_INPUTS *SW_VegProdRunIn, LOG_INFO *LogInfo
);

void apply_biomassCO2effect(
    double *new_biomass, const double *biomass, double multiplier
);

double sum_across_vegtypes(double x[][MAX_LAYERS], LyrIndex layerno);

void echo_VegProd(
    SW_VEGPROD_RUN_INPUTS *SW_VegProdRunIn, SW_VEGPROD_INPUTS *SW_VegProdIn
);

void get_critical_rank(SW_VEGPROD_SIM *SW_VegProdSim);

#ifdef __cplusplus
}
#endif

#endif
