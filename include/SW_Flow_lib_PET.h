/********************************************************/
/********************************************************/
/*
 Source file: SW_Flow_lib_PET.h
 Type: header
 Application: SOILWAT2 - soilwater dynamics simulator
*/
/********************************************************/
/********************************************************/

#ifndef SW_PET_H
#define SW_PET_H

#include "include/generic.h"        // for Bool
#include "include/SW_datastructs.h" // for SW_ATMD_SIM, LOG_INFO
#include "include/SW_Defines.h"     // for TWO_DAYS

#ifdef __cplusplus
extern "C" {
#endif


/* =================================================== */
/*             Global Function Declarations            */
/* --------------------------------------------------- */
void SW_PET_init_run(SW_ATMD_SIM *SW_AtmDem);


double sun_earth_distance_squaredinverse(unsigned int doy);

double solar_declination(unsigned int doy);

double sunset_hourangle(double lat, double declin);


void sun_hourangles(
    SW_ATMD_SIM *SW_AtmDem,
    unsigned int doy,
    double lat,
    double slope,
    double aspect,
    double sun_angles[],
    double int_cos_theta[],
    double int_sin_beta[]
);


void solar_radiation_extraterrestrial(
    double memoized_G_o[][TWO_DAYS],
    unsigned int doy,
    double int_cos_theta[],
    double G_o[]
);


double overcast_attenuation_KastenCzeplak1980(double cloud_cover);

double overcast_attenuation_Angstrom1924(double sunshine_fraction);

double clearsky_directbeam(double P, double e_a, double int_sin_beta);

double clearnessindex_diffuse(double K_b);

double actual_horizontal_transmissivityindex(double tau);

double rsds_to_H_gh_factor(
    unsigned int desc_rsds, double dl, double H_oh, LOG_INFO *LogInfo
);

void clearnessindex_monthly(
    SW_ATMD_SIM *SW_AtmDem,
    double lat,
    double elev,
    double slope,
    double aspect,
    const double shortWaveRad[],
    unsigned int desc_rsds,
    Bool fixMAXRSDS,
    Bool reportWarnings,
    const TimeInt cum_monthdays[],
    double clearnessIndex[],
    LOG_INFO *LogInfo
);


double solar_radiation(
    SW_ATMD_SIM *SW_AtmDem,
    unsigned int doy,
    double lat,
    double elev,
    double slope,
    double aspect,
    double albedo,
    double *cloud_cover,
    double e_a,
    double rsds,
    unsigned int desc_rsds,
    Bool fixMAXRSDS,
    double *H_oh,
    double *H_ot,
    double *H_gh,
    LOG_INFO *LogInfo
);


double blackbody_radiation(double T);

double petfunc(
    double H_g,
    double avgtemp,
    double elev,
    double reflec,
    double actualVaporPressure,
    double windsp,
    double cloudcov,
    LOG_INFO *LogInfo
);

double atmospheric_pressure(double elev);

double psychrometric_constant(double pressure);

double svp(double T, Bool overIce, double *slope_svp_to_t);

double relativeHumidity1(double vp, double meanTemp);

double actualVaporPressure1(double hurs, double meanTemp, Bool overIce);

double actualVaporPressure2(
    double maxHurs, double minHurs, double maxTemp, double minTemp, Bool overIce
);

double actualVaporPressure3(double dewpointTemp);

double actualVaporPressure4(double huss, double elevation);

double roughness_length_pft(double height, double LAI, double z_0g);
double roughness_length_vegetation(SW_RUN *sw, TimeInt doy);

double snow_albedo(double snow_age, double tempC, double alpha_max);

double soil_albedo(
    double alpha_soil_dry,
    double alpha_soil_sat,
    double c,
    double swcBulk,
    double swcBulk_sat
);

double vegetated_albedo(
    double alpha_leaf, double alpha_soil, double k_ext, double LAI
);

double surface_albedo_fixed(SW_RUN *sw);
double surface_albedo_dynamic(SW_RUN *sw, TimeInt doy);
double surface_albedo(SW_RUN *sw, TimeInt doy, unsigned int method);

#ifdef __cplusplus
}
#endif

#endif
