/********************************************************/
/********************************************************/
/*
  Source file: SW_Flow_lib_PET.c
  Type: module
  Application: SOILWAT2 - soilwater dynamics simulator
  Purpose: Radiation and evaporative demand
*/
/********************************************************/
/********************************************************/

/* =================================================== */
/*                INCLUDES / DEFINES                   */
/* --------------------------------------------------- */

#include "include/SW_Flow_lib_PET.h" // for SW_PET_init_run, actualVaporPre...
#include "include/filefuncs.h"       // for LogError
#include "include/generic.h"         // for squared, fmax, fmin, GT, Bool
#include "include/SW_datastructs.h"  // for SW_ATMD_SIM, LOG_INFO
#include "include/SW_Defines.h"      // for missing, swPI, SW_MISSING, swPI2
#include "include/SW_SoilWater.h"    // for snow_cover_fraction
#include "include/SW_Times.h"        // for Today, Yesterday
#include "include/Times.h"           // for doy2month, Dec
#include <math.h>                    // for tan, pow, sin, cos, exp, fabs


/* =================================================== */
/*                  Local Variables                    */
/* --------------------------------------------------- */

/**
@brief Solar constant

Solar constant = 1367 [W / m2], World Radiation Center (WRC)

Convert to daily irradiance G_sc [MJ / (m2 * day)]:
    - 24 * 60 * 60 [s/day] convert W/m2 -> J/day/m2
    - 1e-6 convert J -> MJ
*/
static const double G_sc = 118.1088;


#define has_tilted_surface(slope, aspect) \
    (GT((slope), 0.) && !missing((aspect)))

/* =================================================== */
/*             Global Function Definitions             */
/* --------------------------------------------------- */

/**
@brief Initialize memoized variables pertaining to atmospheric demand

@param[in,out] SW_AtmDem Memoized variables pertaining to atmospheric demand
*/
void SW_PET_init_run(SW_ATMD_SIM *SW_AtmDem) {
    int k1;
    int k2;

    for (k1 = 0; k1 < 366; k1++) {
        SW_AtmDem->memoized_G_o[k1][0] = SW_MISSING;
        SW_AtmDem->memoized_G_o[k1][1] = SW_MISSING;
        SW_AtmDem->memoized_int_cos_theta[k1][0] = 0.;
        SW_AtmDem->memoized_int_cos_theta[k1][1] = 0.;
        SW_AtmDem->memoized_int_sin_beta[k1][0] = 0.;
        SW_AtmDem->memoized_int_sin_beta[k1][1] = 0.;

        for (k2 = 0; k2 < 7; k2++) {
            SW_AtmDem->msun_angles[k1][k2] = SW_MISSING;
        }
    }
}

/**
@brief Relative sun-earth distance

Formula is based on Spencer 1971 @cite Spencer1971
as cited by Duffie & Beckman 2013 @cite duffie2013.
Reported error is within ±0.01%.

@param doy Day of year [1-365]

@return d^-2 where d = relative sun-earth distance [au].
*/
double sun_earth_distance_squaredinverse(unsigned int doy) {
    double dayAngle = swPI2 / 365.25 * (doy - 0.5);

    // Spencer 1971; Duffie & Beckman 2013: eq. 1.4.1b
    return 1.000110 + 0.034221 * cos(dayAngle) + 0.001280 * sin(dayAngle) +
           0.000719 * cos(2. * dayAngle) + 0.000077 * sin(2. * dayAngle);
}

/**
@brief Solar declination

Formula is from Spencer 1971 @cite Spencer1971.
Errors are reported to be ±0.0007 radians (0.04 degrees);
except near equinoxes in leap years when errors can be twice as large.

Solar declination is 0 at spring and fall equinoxes,
positive during the Northern/Southern Hemisphere summer/winter,
and negative during the Northern/Southern Hemisphere winter/summer.

@param doy Day of year [1-365]

@return Solar declination angle [radians].
*/
double solar_declination(unsigned int doy) {
    /* Notes: equation used previous to Oct/11/2012 (from unknown source):
        declin = .401426 *sin(6.283185 *(doy -77.) /365.);
    */

    double dayAngle = swPI2 / 365.25 * (doy - 0.5);

    // Spencer (1971): declin = solar declination [radians]
    return 0.006918 - 0.399912 * cos(dayAngle) + 0.070257 * sin(dayAngle) -
           0.006758 * cos(2. * dayAngle) + 0.000907 * sin(2. * dayAngle) -
           0.002697 * cos(3. * dayAngle) + 0.001480 * sin(3. * dayAngle);
}

/**
@brief Sunset/sunrise hour angle on a horizontal surface

Hour angle values are in the range [-pi, +pi];
they are negative from sunrise omega = -omega_s to omega = 0 at solar noon
and are positive from solar noon to sunset omega = omega_s.

Equation based on Duffie & Beckman 2013 @cite duffie2013.

@param lat Latitude of the site [radians].
@param declin Solar declination [radians].

@return Sunset (or -sunrise) hour angle \f$ \omega_s \f$ [radians] on a
horizontal surface.
*/
double sunset_hourangle(double lat, double declin) {
    // based on Duffie & Beckman 2013: eq. 1.6.10
    return acos(fmax(-1.0, fmin(1.0, -tan(lat) * tan(declin))));
}

/**
@brief Integrals of solar incidence angle and solar altitude angle

This function calculates all possible sunrise and sunset hour angles
for a horizontal and a tilted surface for all latitudes, slopes, and aspects
and integrates over the resulting periods of sunshine
based on equations developed by Allen et al. 2006 @cite allen2006AaFM.

Sunrise and sunset hour angles on the tilted surface are based on
\f$\cos \theta = -a + b \cos \omega + c \sin \omega
= -a + R \cos(\omega - \psi)\f$
(Allen et al. 2006: eq. 5 with eqs. 11a-c) where
\f$R = \sqrt{b^2 + c^2}\f$ and \f$\psi = \mathrm{atan2}(c, b)\f$
but exact roots are calculated replacing Steps B-D of
Allen et al. 2006 (Appendix A). The resulting integrals are unchanged
(Allen et al. 2006: eqs. 5, 22, 26, 35, and 51).

The tilted surface (\f$\cos \theta > 0\f$)
    - never receives sunlight (polar night) if \f$a \ge R\f$,
    - always receives light (polar day) if \f$a \le -R\f$,
    - and otherwise on the arc \f$\psi \mp \arccos(a / R)\f$.

The periods of sunshine on the tilted surface are the intersection of the
lit arc with the horizontal day \f$[-\omega_s, \omega_s]\f$.
Calculating exact roots replaces Steps B-D of Allen et al. 2006 (Appendix A),
which reconstructed the roots from their sines (eqs. 12-13) and selected among
possible candidates. However, steps B-D missed periods of sunshine, e.g.,
if the slope is lit at horizontal sunrise and at horizontal sunset but
shaded in between (frequent during polar day),
if \f$b = 0\f$ (e.g., vertical slopes facing east or west),
and the equations divided by zero if \f$b = c = 0\f$
(pole-facing slope with slope = pi / 2 - |latitude|).
Additionally, the printed eq. 7 by Allen et al. contained a typo
(`sin(slope) > sin(lat + declin)` that should be correctly
`sin(slope) > cos(lat - declin)`).

Note that Duffie & Beckman 2013 @cite duffie2013 present an alternative
set of equations to calculate sunrise and sunset hour angles. While these
provide comparable outcomes to the Allen et al. equations
for sun-facing conditions, they produce, as implemented here, much more
self-shading and no two-period daylight outcomes. They are activated
if `sun_hourangles_Duffie2013_2205` is defined, e.g.,
`CPPFLAGS=-Dsun_hourangles_Duffie2013_2205 make bin`;
this variant uses Step D (Appendix A) and eq. 7 of Allen et al. 2006
(as implemented before the exact roots) to identify two periods of
sunshine.

The earlier implementation of Steps B-D of Allen et al. 2006 (Appendix A),
including its shortcomings described above, is activated
if `sun_hourangles_Allen2006` is defined, e.g.,
`CPPFLAGS=-Dsun_hourangles_Allen2006 make bin`.
At most one of `sun_hourangles_Allen2006` and
`sun_hourangles_Duffie2013_2205` may be defined.

@note The function is memoized on `doy`.
The other arguments latitude, slope, and aspect are fixed
for any given location (site or grid cell).
Call \ref SW_PET_init_run to initialize the memoization.

@note The 2nd elements of the return arrays
`int_cos_theta` and `int_sin_beta` provide horizontal values
if the input surface, defined by `slope` and `aspect`, is horizontal.


@param[in,out] SW_AtmDem Memoized variables pertaining to atmospheric demand.
@param[in] doy Day of year [1-366].
@param[in] lat Latitude of the site [radians].
@param[in] slope Slope of the site
    between 0 (horizontal) and pi / 2 (vertical) [radians].
@param[in] aspect Surface aspect of the site [radians].
    A value of \ref SW_MISSING indicates no data,
    i.e., treat it as if slope = 0;
    South facing slope: aspect = 0, East = -pi / 2, West = pi / 2, North = ±pi.

@param[out] sun_angles Array of size 7 where the elements are as follows:
      1. indicator:
         - sun never rises above horizontal surface = -2
         - sun never rises above tilted surface = -1
         - sun never sets (on tilted surface) = 0
         - sun rises and sets once for tilted surface = 1
         - sun rises and sets twice for tilted surface = 2
      2. sunrise hour angle on horizontal surface -omega_s
         (equal to the negative of the sunset hour angle on horizontal surface)
      3. first sunrise hour angle on tilted surface; this is below -pi,
         i.e., on the previous day, if the period of sunshine spans
         midnight during polar day and is centered before noon
      4. first sunset hour angle on tilted surface (if two periods of sunshine)
      5. second sunrise hour angle on tilted surface
         (if two periods of sunshine)
      6. final sunset hour angle on tilted surface; this is above pi,
         i.e., on the next day, if the period of sunshine spans
         midnight during polar day and is centered after noon
      7. sunset hour angle on horizontal surface omega_s

@param[out] int_cos_theta Array of length 2 with
    daily integral during sunshine (one or two periods)
    of the cosine of the solar incidence angle
    on a horizontal (1st element) and tilted (2nd element) surface [-].

@param[out] int_sin_beta Array of length 2 with
    daily integral during sunshine (one or two periods)
    of the sine of the sun angle (= solar altitude angle)
    above a horizontal (1st element) and tilted (2nd element) surface [-]
*/
void sun_hourangles(
    SW_ATMD_SIM *SW_AtmDem,
    unsigned int doy,
    double lat,
    double slope,
    double aspect,
    double sun_angles[],
    double int_cos_theta[],
    double int_sin_beta[]
) {
    unsigned int i;
    unsigned int doy0 = doy - 1; // doy is base1

    if (missing(SW_AtmDem->msun_angles[doy0][0])) {

        double declin;
        double a;
        double b;
        double c;
        double g;
        double h;
        double f1;
        double f2;
        double f3;
        double f4;
        double f5;
        double tmp1;
        double tmp2;

#if defined(sun_hourangles_Duffie2013_2205) && defined(sun_hourangles_Allen2006)
#error "Define at most one of the sun_hourangles variants."
#endif

#if !defined(sun_hourangles_Duffie2013_2205) && \
    !defined(sun_hourangles_Allen2006)
        int k;
        unsigned int n;
        double R;
        double psi = 0.;
        double half_arc = 0.;
        double omega_lo;
        double omega_hi;
        double lims[2][2]; // [period][sunrise, sunset]
#else
        // (drs) set tolerance to 1e-9 instead of 1e-3 to minimize "edge"
        // effects
        static const double tol = 1e-9;

        Bool isTrue = swFALSE;
        double tmp;
        double tmp3;
        double X;
        double omega1;
        double trig_omega1;
        double omega1b;
        double cos_theta1b;
        double omega2;
        double trig_omega2;
        double omega2b;
        double cos_theta2b;
#endif


        // Calculate solar declination
        declin = solar_declination(doy);


        //------ Horizontal surfaces: sunset and sunrise angles
        if ((declin + lat > swPI_half) || (declin + lat < -swPI_half)) {
            // sun never sets
            SW_AtmDem->msun_angles[doy0][0] = 0;
            SW_AtmDem->msun_angles[doy0][5] = swPI;
            SW_AtmDem->msun_angles[doy0][6] = swPI;

        } else if ((declin - lat > swPI_half) || (declin - lat < -swPI_half)) {
            // sun never rises
            SW_AtmDem->msun_angles[doy0][0] = -2;
            SW_AtmDem->msun_angles[doy0][5] = 0.;
            SW_AtmDem->msun_angles[doy0][6] = 0.;

        } else {
            SW_AtmDem->msun_angles[doy0][0] = 1;
            SW_AtmDem->msun_angles[doy0][5] = sunset_hourangle(lat, declin);
            SW_AtmDem->msun_angles[doy0][6] = SW_AtmDem->msun_angles[doy0][5];
        }


        // Sunrise hour angle on horizontal surface is
        // equal to the negative of the sunset hour angle
        SW_AtmDem->msun_angles[doy0][1] = -SW_AtmDem->msun_angles[doy0][6];
        SW_AtmDem->msun_angles[doy0][2] = -SW_AtmDem->msun_angles[doy0][5];


        // Check that we have daylight
        if (GE(SW_AtmDem->msun_angles[doy0][0], 0.)) {

            //------ Integrate on a horizontal surface from sunrise to sunset
            g = sin(declin) * sin(lat);
            h = cos(declin) * cos(lat);


            // Integrate the sine of the sun angle (= solar altitude angle)
            // above a horizontal surface from sunrise to sunset
            tmp1 =
                2. * squared(g) * SW_AtmDem->msun_angles[doy0][6] +
                4. * g * h * sin(SW_AtmDem->msun_angles[doy0][6]) +
                squared(h) * (SW_AtmDem->msun_angles[doy0][6] +
                              0.5 * sin(2. * SW_AtmDem->msun_angles[doy0][6]));

            tmp2 = g * SW_AtmDem->msun_angles[doy0][6] +
                   h * sin(SW_AtmDem->msun_angles[doy0][6]);

            // Allen et al. 2006: eq. 26
            SW_AtmDem->memoized_int_sin_beta[doy0][0] =
                fmax(0., tmp1 / (2. * tmp2));


            // Integrate the cosine of the solar incidence angle on a
            // horizontal surface from sunrise to sunset: Allen et al. 2006: eq.
            // 35 (drs): re-expressed eq. 35 with `g` and `h` via eq. 26 (drs):
            // standardize by pi because integral is for half day (0 to sunset)
            SW_AtmDem->memoized_int_cos_theta[doy0][0] = tmp2 / swPI;


            //------ Tilted surfaces: sunset and sunrise angles
            if (has_tilted_surface(slope, aspect)) {

                // Calculate auxiliary variables
                a = sin(declin) * (cos(lat) * sin(slope) * cos(aspect) -
                                   sin(lat) * cos(slope));
                b = cos(declin) * (sin(lat) * sin(slope) * cos(aspect) +
                                   cos(lat) * cos(slope));
                c = cos(declin) * sin(slope) * sin(aspect);


#if !defined(sun_hourangles_Duffie2013_2205) && \
    !defined(sun_hourangles_Allen2006)
                // Sunlit periods on tilted surface from the exact roots of
                // cos(theta) instead of Steps B-D of Allen et al. 2006
                // (Appendix A; see function documentation):
                //   cos(theta) = -a + b cos(omega) + c sin(omega)
                //              = -a + R cos(omega - psi)
                // with R = sqrt(b^2 + c^2) and psi = atan2(c, b);
                // tilted surface is lit (cos(theta) > 0)
                //   - never if a >= R (includes R = 0 and a >= 0),
                //   - always if a <= -R (includes R = 0 and a < 0, i.e.,
                //     slope normal parallel to Earth's axis), and
                //   - otherwise on the arc psi -/+ acos(a / R).
                // Sunlit periods are the intersection of the lit arc with the
                // horizontal day [-omega_s, omega_s]: zero, one, or two periods
                R = sqrt(squared(b) + squared(c));
                n = 0;

                // never lit if a >= R (n = 0)
                if (LT(a, R)) {
                    if (LE(a, -R)) {
                        // always lit
                        lims[0][0] = SW_AtmDem->msun_angles[doy0][1];
                        lims[0][1] = SW_AtmDem->msun_angles[doy0][6];
                        n = 1;

                    } else {
                        psi = atan2(c, b);      // [-pi, pi]
                        half_arc = acos(a / R); // (0, pi) because |a| < R

                        // The lit arc repeats every 2 pi; with psi in
                        // [-pi, pi] and half_arc in (0, pi), shifts k of -1,
                        // 0, and 1 cover the horizontal day (within
                        // [-pi, pi]); the arc is shorter than 2 pi, thus at
                        // most two periods
                        for (k = -1; k <= 1 && n < 2; k++) {
                            omega_lo = fmax(
                                psi - half_arc + k * swPI2,
                                SW_AtmDem->msun_angles[doy0][1]
                            );
                            omega_hi = fmin(
                                psi + half_arc + k * swPI2,
                                SW_AtmDem->msun_angles[doy0][6]
                            );

                            if (GT(omega_hi, omega_lo)) {
                                lims[n][0] = omega_lo;
                                lims[n][1] = omega_hi;
                                n++;
                            }
                        }
                    }
                }

                if (n == 0) {
                    // slope is always shaded
                    SW_AtmDem->msun_angles[doy0][0] = -1;
                    SW_AtmDem->msun_angles[doy0][2] = 0.;
                    SW_AtmDem->msun_angles[doy0][5] = 0.;

                } else if (n == 1) {
                    // one period of sunshine (indicator remains 0 if
                    // tilted surface is lit all day during polar day)
                    if (!EQ(lims[0][0], -swPI) || !EQ(lims[0][1], swPI)) {
                        SW_AtmDem->msun_angles[doy0][0] = 1;
                    }
                    SW_AtmDem->msun_angles[doy0][2] = lims[0][0];
                    SW_AtmDem->msun_angles[doy0][5] = lims[0][1];

                } else if (EQ(lims[0][0], -swPI) && EQ(lims[1][1], swPI)) {
                    // polar day: one period of sunshine across midnight,
                    // i.e., the lit arc centered on psi (within [-pi, pi])
                    // with sunrise on the previous day (below -pi) or
                    // sunset on the next day (above pi); integrals are
                    // unchanged because integrands are periodic in 2 pi
                    SW_AtmDem->msun_angles[doy0][0] = 1;
                    SW_AtmDem->msun_angles[doy0][2] = psi - half_arc;
                    SW_AtmDem->msun_angles[doy0][5] = psi + half_arc;

                } else {
                    // two periods of sunshine
                    SW_AtmDem->msun_angles[doy0][0] = 2;
                    SW_AtmDem->msun_angles[doy0][2] = lims[0][0];
                    SW_AtmDem->msun_angles[doy0][3] = lims[0][1];
                    SW_AtmDem->msun_angles[doy0][4] = lims[1][0];
                    SW_AtmDem->msun_angles[doy0][5] = lims[1][1];
                }

#else
                // Variants sun_hourangles_Allen2006 and
                // sun_hourangles_Duffie2013_2205

                // Calculate candidate sunrise and sunset hour angles
                // on tilted surface (Eq. 11-13)
                tmp3 = squared(b) + squared(c);
                tmp = tmp3 - squared(a);
                tmp = (tmp > 0.) ? sqrt(tmp) : tol;

                // Calculation of omega via asin(sin(omega)) as per Eq. 12-13
                tmp1 = a * c;
                tmp2 = b * tmp;

                trig_omega1 = (tmp1 - tmp2) / tmp3;
                // see Step Diii (Appendix A)
                trig_omega1 = fmax(-1. + tol, fmin(1. - tol, trig_omega1));
                omega1 = asin(trig_omega1);

                trig_omega2 = (tmp1 + tmp2) / tmp3;
                // see Step Diii (Appendix A)
                trig_omega2 = fmax(-1. + tol, fmin(1. - tol, trig_omega2));
                omega2 = asin(trig_omega2);

#if defined(sun_hourangles_Allen2006)
                // Use Allen et al. 2006 (Appendix A: Steps B-C)
                // to calculate tilted sunrise/sunset

                double cos_theta_sunrise;
                double cos_theta_sunset;
                double omega1x;
                double cos_theta1;
                double cos_theta1x;
                double omega2x;
                double cos_theta2;
                double cos_theta2x;

                // Calculate angle of indicence on tilted surface at
                // horizontal sunrise and sunrise hour angles
                cos_theta_sunrise = -a +
                                    b * cos(SW_AtmDem->msun_angles[doy0][1]) +
                                    c * sin(SW_AtmDem->msun_angles[doy0][1]);
                cos_theta_sunset = -a +
                                   b * cos(SW_AtmDem->msun_angles[doy0][6]) +
                                   c * sin(SW_AtmDem->msun_angles[doy0][6]);

                // Candidate sunrise and sunset hour angles on tilted surface
                cos_theta1 = -a + b * cos(omega1) + c * sin(omega1);
                cos_theta2 = -a + b * cos(omega2) + c * sin(omega2);


                // Step B. Determine the beginning integration limit
                // representing the initial incidence of the center of the solar
                // beam on the slope
                isTrue =
                    (Bool) (((cos_theta_sunrise < cos_theta1) ||
                             EQ_w_tol(cos_theta_sunrise, cos_theta1, tol)) &&
                            (cos_theta1 < tol));

                if (isTrue) {

                    // Sunrise on tilted surface is after sunrise on horizontal
                    // surface
                    SW_AtmDem->msun_angles[doy0][2] = omega1;

                } else {
                    // Sunsrise occurs with the sun above the tilted surface
                    omega1x = -swPI - omega1;
                    cos_theta1x = -a + b * cos(omega1x) + c * sin(omega1x);

                    isTrue =
                        (Bool) ((cos_theta1x > tol) ||
                                ((cos_theta1x <= tol) &&
                                 ((omega1x < SW_AtmDem->msun_angles[doy0][1]) ||
                                  EQ_w_tol(
                                      omega1x,
                                      SW_AtmDem->msun_angles[doy0][1],
                                      tol
                                  ))));

                    if (isTrue) {
                        SW_AtmDem->msun_angles[doy0][2] =
                            SW_AtmDem->msun_angles[doy0][1];

                    } else {
                        SW_AtmDem->msun_angles[doy0][2] = omega1x;
                    }
                }

                if (SW_AtmDem->msun_angles[doy0][2] <
                    SW_AtmDem->msun_angles[doy0][1]) {
                    // prevent "transparent" earth
                    SW_AtmDem->msun_angles[doy0][2] =
                        SW_AtmDem->msun_angles[doy0][1];
                }


                // Step C. Determine the ending integration limit representing
                // the final incidence of the center of the solar beam on the
                // slope
                isTrue =
                    (Bool) (((cos_theta_sunset < cos_theta2) ||
                             EQ_w_tol(cos_theta_sunset, cos_theta2, tol)) &&
                            (cos_theta2 < tol));

                if (isTrue) {

                    // Sunrise on tilted surface is before sunset on horizontal
                    // surface
                    SW_AtmDem->msun_angles[doy0][5] = omega2;

                } else {
                    // Sunset occurs with the sun above the tilted surface
                    omega2x = swPI - omega2;
                    cos_theta2x = -a + b * cos(omega2x) + c * sin(omega2x);

                    isTrue =
                        (Bool) ((cos_theta2x > tol) ||
                                ((cos_theta2x <= tol) &&
                                 ((omega2x > SW_AtmDem->msun_angles[doy0][6]) ||
                                  EQ_w_tol(
                                      omega2x,
                                      SW_AtmDem->msun_angles[doy0][6],
                                      tol
                                  ))));

                    if (isTrue) {
                        SW_AtmDem->msun_angles[doy0][5] =
                            SW_AtmDem->msun_angles[doy0][6];

                    } else {
                        SW_AtmDem->msun_angles[doy0][5] = omega2x;
                    }
                }

                if (SW_AtmDem->msun_angles[doy0][5] >
                    SW_AtmDem->msun_angles[doy0][6]) {
                    // prevent "transparent" earth
                    SW_AtmDem->msun_angles[doy0][5] =
                        SW_AtmDem->msun_angles[doy0][6];
                }

#else
                // instead of Allen et al. 2006 use
                // Duffie et al. 2013: eq. 2.20.5e-2.20.5i

                double A;
                double B;
                double C;
                double abs_omega_sr;
                double abs_omega_ss;

                A = cos(slope) + tan(lat) * cos(aspect) * sin(slope);
                B = cos(SW_AtmDem->msun_angles[doy0][6]) * cos(slope) +
                    tan(declin) * sin(slope) * cos(aspect);

                if (ZRO(cos(lat))) {
                    C = sin(slope) * sin(aspect) / tol;
                } else {
                    C = sin(slope) * sin(aspect) / cos(lat);
                }

                tmp3 = squared(A) + squared(C);
                tmp = tmp3 - squared(B);
                tmp = (tmp > 0.) ? sqrt(tmp) : tol;

                tmp1 = A * B;
                tmp2 = C * tmp;

                trig_omega1 = (tmp1 + tmp2) / tmp3;
                trig_omega1 = fmax(-1. + tol, fmin(1. - tol, trig_omega1));
                abs_omega_sr =
                    fmin(SW_AtmDem->msun_angles[doy0][6], acos(trig_omega1));

                trig_omega2 = (tmp1 - tmp2) / tmp3;
                trig_omega2 = fmax(-1. + tol, fmin(1. - tol, trig_omega2));
                abs_omega_ss =
                    fmin(SW_AtmDem->msun_angles[doy0][6], acos(trig_omega2));

                if ((A > 0. && B > 0.) || (A > B) || EQ_w_tol(A, B, tol)) {
                    SW_AtmDem->msun_angles[doy0][2] = -abs_omega_sr;
                    SW_AtmDem->msun_angles[doy0][5] = abs_omega_ss;

                } else {
                    SW_AtmDem->msun_angles[doy0][2] = abs_omega_sr;
                    SW_AtmDem->msun_angles[doy0][5] = -abs_omega_ss;
                }
#endif // sun_hourangles_Allen2006 vs. sun_hourangles_Duffie2013_2205


                // Step D. Additional limits for numerical stability and
                // twice per day periods of sun

                if (SW_AtmDem->msun_angles[doy0][2] >=
                    SW_AtmDem->msun_angles[doy0][5]) {
                    // slope is always shaded
                    SW_AtmDem->msun_angles[doy0][0] = -1;
                    SW_AtmDem->msun_angles[doy0][2] = 0.;
                    SW_AtmDem->msun_angles[doy0][5] = 0.;
                }


                // Check that we have daylight
                if (GE(SW_AtmDem->msun_angles[doy0][0], 0.)) {

                    // Allen et al. 2006: eq. 7
                    // (drs): take absolute of rhs so that this checks correctly
                    // not only for Northern but also Southern latitudes
                    tmp = sin(lat) * cos(declin) + cos(lat) * sin(declin);

                    if (sin(slope) > fabs(tmp)) {

                        // possibility for two periods of sunshine
                        omega2b = fmin(omega1, omega2);
                        omega1b = fmax(omega1, omega2);

                        cos_theta1b = -a + b * cos(omega1b) + c * sin(omega1b);
                        cos_theta2b = -a + b * cos(omega2b) + c * sin(omega2b);

                        if (fabs(cos_theta1b) > tol) {
                            omega1b = swPI - omega1b;
                        }

                        if (fabs(cos_theta2b) > tol) {
                            omega2b = -swPI - omega2b;
                        }

                        isTrue = (Bool) (((omega2b >
                                           SW_AtmDem->msun_angles[doy0][2]) ||
                                          EQ_w_tol(
                                              omega2b,
                                              SW_AtmDem->msun_angles[doy0][2],
                                              tol
                                          )) &&
                                         ((omega1b <
                                           SW_AtmDem->msun_angles[doy0][5]) ||
                                          EQ_w_tol(
                                              omega1b,
                                              SW_AtmDem->msun_angles[doy0][5],
                                              tol
                                          )));

                        if (isTrue) {
                            // two periods of sunshine are still possible
                            // Allen et al. 2006: eq. 50
                            // (drs) re-expressed eq. 50 with `a`, `b`, and `c`
                            X = -a * (omega1b - omega2b) +
                                b * (sin(omega1b) - sin(omega2b)) -
                                c * (cos(omega1b) - cos(omega2b));

                            if (LT(X, 0.)) {
                                // indeed two periods of sunshine
                                SW_AtmDem->msun_angles[doy0][0] = 2;
                                SW_AtmDem->msun_angles[doy0][3] = omega2b;
                                SW_AtmDem->msun_angles[doy0][4] = omega1b;
                            }
                        }
                    }
                }
#endif // exact roots vs. Allen et al. 2006 or Duffie et al. 2013


                // Check that we have daylight
                if (GE(SW_AtmDem->msun_angles[doy0][0], 0.)) {

                    // Integrate from (first) sunrise to (last) sunset
                    if (EQ(SW_AtmDem->msun_angles[doy0][0], 2.)) {
                        // Two periods of sunshine
                        f1 = sin(SW_AtmDem->msun_angles[doy0][3]) -
                             sin(SW_AtmDem->msun_angles[doy0][2]) +
                             sin(SW_AtmDem->msun_angles[doy0][5]) -
                             sin(SW_AtmDem->msun_angles[doy0][4]);
                        f2 = cos(SW_AtmDem->msun_angles[doy0][3]) -
                             cos(SW_AtmDem->msun_angles[doy0][2]) +
                             cos(SW_AtmDem->msun_angles[doy0][5]) -
                             cos(SW_AtmDem->msun_angles[doy0][4]);
                        f3 = SW_AtmDem->msun_angles[doy0][3] -
                             SW_AtmDem->msun_angles[doy0][2] +
                             SW_AtmDem->msun_angles[doy0][5] -
                             SW_AtmDem->msun_angles[doy0][4];
                        f4 = sin(2. * SW_AtmDem->msun_angles[doy0][3]) -
                             sin(2. * SW_AtmDem->msun_angles[doy0][2]) +
                             sin(2. * SW_AtmDem->msun_angles[doy0][5]) -
                             sin(2. * SW_AtmDem->msun_angles[doy0][4]);
                        f5 = squared(sin(SW_AtmDem->msun_angles[doy0][3])) -
                             squared(sin(SW_AtmDem->msun_angles[doy0][2])) +
                             squared(sin(SW_AtmDem->msun_angles[doy0][5])) -
                             squared(sin(SW_AtmDem->msun_angles[doy0][4]));

                    } else {
                        // One period of sunshine
                        f1 = sin(SW_AtmDem->msun_angles[doy0][5]) -
                             sin(SW_AtmDem->msun_angles[doy0][2]);
                        f2 = cos(SW_AtmDem->msun_angles[doy0][5]) -
                             cos(SW_AtmDem->msun_angles[doy0][2]);
                        f3 = SW_AtmDem->msun_angles[doy0][5] -
                             SW_AtmDem->msun_angles[doy0][2];
                        f4 = sin(2. * SW_AtmDem->msun_angles[doy0][5]) -
                             sin(2. * SW_AtmDem->msun_angles[doy0][2]);
                        f5 = squared(sin(SW_AtmDem->msun_angles[doy0][5])) -
                             squared(sin(SW_AtmDem->msun_angles[doy0][2]));
                    }


                    // Integrate the sine of the sun angle (= solar altitude
                    // angle) above tilted surface from (first) sunrise to
                    // (last) sunset
                    tmp1 = f1 * (b * g - a * h) - f2 * c * g +
                           f3 * (0.5 * b * h - a * g) + f4 * 0.25 * b * h +
                           f5 * 0.5 * c * h;
                    tmp2 = b * f1 - c * f2 - a * f3;
                    //  Allen et al. 2006: eq. 22
                    SW_AtmDem->memoized_int_sin_beta[doy0][1] =
                        fmax(0., tmp1 / tmp2);

                    // Integrate the cosine of the solar incidence angle on
                    // tilted surface from (first) sunrise to (last) sunset
                    //
                    // Allen et al. 2006: eqs 5 (one sunshine period) and 51
                    // (two periods)
                    //
                    // (drs): expressed eq. 5 with `abc` and `f1-3` via eq. 22
                    //
                    // (drs): standardize by 2 * pi because integral is across
                    // full day
                    SW_AtmDem->memoized_int_cos_theta[doy0][1] = tmp2 / swPI2;
                }

            } else {
                // Horizontal surface: grab horizontal values
                SW_AtmDem->memoized_int_sin_beta[doy0][1] =
                    SW_AtmDem->memoized_int_sin_beta[doy0][0];
                SW_AtmDem->memoized_int_cos_theta[doy0][1] =
                    SW_AtmDem->memoized_int_cos_theta[doy0][0];
            }
        }
    }

    // Grab memoized values
    int_cos_theta[0] = SW_AtmDem->memoized_int_cos_theta[doy0][0];
    int_cos_theta[1] = SW_AtmDem->memoized_int_cos_theta[doy0][1];
    int_sin_beta[0] = SW_AtmDem->memoized_int_sin_beta[doy0][0];
    int_sin_beta[1] = SW_AtmDem->memoized_int_sin_beta[doy0][1];

    for (i = 0; i < 7; i++) {
        sun_angles[i] = SW_AtmDem->msun_angles[doy0][i];
    }
}

/**
@brief Daily extraterrestrial solar irradiation

This function approximates the origin of the solar beam as the center of
the solar disk.
The function corrects daily irradiation to the amount that would be received
on a tilted surface on Earth in the absence of an atmosphere.

@note The function is memoized on `doy`.
The other argument `int_cos_theta` co-varies with `doy`
for any given SOILWAT2 run where latitude, slope, and aspect are fixed.
Call \ref SW_PET_init_run to initialize the memoization.

@param[in,out] memoized_G_o Memoized daily extraterrestrial solar
    irradiation incident on a horizontal plane at the top of the
    atmosphere [MJ / m2]
@param[in] doy Day of year [1-365].
@param[in] int_cos_theta Array of length 2 with
    daily integral during sunshine (one or two periods)
    of the cosine of the solar incidence angle
    on a horizontal (1st element) and tilted (2nd element) surface [-]

@param[out] G_o Daily extraterrestrial solar irradiation
    incident on a horizontal plane at the top of the atmosphere [MJ / m2].
    G_o is an array of size 2 returning
        1. G_oh Horizontal irradiation without topographic correction
        2. G_ot Horizontal irradiation but corrected for sunshine duration
           on tilted surface (topographic correction)
*/
void solar_radiation_extraterrestrial(
    double memoized_G_o[][TWO_DAYS],
    unsigned int doy,
    double int_cos_theta[],
    double G_o[]
) {

    unsigned int doy0 = doy - 1; // doy is base1

    if (missing(memoized_G_o[doy0][0])) {
        int k;
        double di2 = 1.;

        // Calculate sun-earth distance effect
        if (GT(int_cos_theta[0], 0.) || GT(int_cos_theta[1], 0.)) {
            di2 = sun_earth_distance_squaredinverse(doy);
        }

        for (k = 0; k < 2; k++) {
            // k = 0: horizontal surface; k == 1: tilted surface

            // Check that we have sunshine
            if (GT(int_cos_theta[k], 0.)) {
                // Allen et al. 2006: eq. 35 (horizontal surface) and
                // eqs 6 and 51 (tilted surface)
                memoized_G_o[doy0][k] = G_sc * di2 * int_cos_theta[k];

            } else {
                // no radiation
                memoized_G_o[doy0][k] = 0.;
            }
        }
    }

    // Grab memoized values
    G_o[0] = memoized_G_o[doy0][0];
    G_o[1] = memoized_G_o[doy0][1];
}

/**
@brief Cloud effects on incoming solar radiation by Kasten and Czeplak 1980

Estimate global horizontal irradiation H_gh from
clear-sky horizontal radiation H_{clearsky,h} as
    `H_gh = k_c * H_{clearsky}`
where k_c represents the effects of cloud cover based
on a relationship developed by Kasten and Czeplak 1980 @cite kasten1980SE.

@param cloud_cover Fraction of sky covered by clouds [0-1].

@return k_c [0-1]
*/
double overcast_attenuation_KastenCzeplak1980(double cloud_cover) {
    return fmax(0., fmin(1., 1. - 0.75 * pow(cloud_cover, 3.4)));
}

/**
@brief Cloud effects on incoming solar radiation by Angstrom 1924

Estimate global horizontal irradiation H_gh from
clear-sky horizontal radiation H_{clearsky,h} as
    `H_gh = k_c * H_{clearsky}`
where k_c represents the effects of relative sunshine,
e.g., limited due to cloud cover,
based on a relationship developed by Angstrom 1924 @cite angstrom1924QJRMS.

Note: This is not equivalent to the more widely used Angstrom-Prescott type
models that estimate H_gh from extraterrestrial radiation H_oh.

@param sunshine_fraction Ratio of actual to possible hours of sunshine [0-1]

@return k_c [0-1]
*/
double overcast_attenuation_Angstrom1924(double sunshine_fraction) {
    return fmax(0., fmin(1., 0.25 + 0.75 * sunshine_fraction));
}

/**
@brief Atmospheric attenuation by clear-sky model of direct beam radiation

Clearness index of direct beam radiation
based on relationships developed by Majumbar et al. (1972)
and ASCE-EWRI 2005 updated coefficients
as cited by Allen et al. 2006 @cite allen2006AaFM

@note Allen's empirical turbidity coefficient is here fixed at 1.

@param P Atmospheric pressure [kPa]
@param e_a Actual vapor pressure [kPa]
@param int_sin_beta Daily integral of sin(beta)
    where beta is the sun angle (= solar altitude angle)

@return Clearness index of direct beam radiation for cloudless conditions [-]
*/
double clearsky_directbeam(double P, double e_a, double int_sin_beta) {
    double W;
    double Kt = 1.;
    double K_b;

    /* Allen et al. 2006: "Kt is an empirical turbidity coefficient,
       0 < Kt <= 1.0 where Kt = 1.0 for clean air (typical of regions of
       agricultural and natural vegetation) and Kt = 0.5 for extremely turbid,
       dusty or polluted air"
    */

    // Equivalent depth of precipitable water in the atmosphere [mm]
    W = 2.1 + 0.14 * e_a * P; // Allen et al. 2006: eq. 18

    // Allen et al. 2006: eq. 17
    if (GT(int_sin_beta, 0.)) {
        K_b = 0.98 * exp(-0.00146 * P / (Kt * int_sin_beta) -
                         0.075 * pow(W / int_sin_beta, 0.4));

    } else {
        K_b = 0.;
    }

    return fmax(0., fmin(1., K_b));
}

/**
@brief Transmissivity index for actual direct beam radiation
on the horizontal surface

Based on Allen et al. 2006 @cite allen2006AaFM

@param tau Observed atmospheric transmissivity (direct + diffuse)
    for the horizontal surface [-]
*/
double actual_horizontal_transmissivityindex(double tau) {
    double K_bh;

    // Allen et al. 2006: eq. 41a-41c
    if (tau >= 0.42) {
        K_bh = 1.56 * tau - 0.55;

    } else if (tau <= 0.175) {
        K_bh = 0.016 * tau;

    } else {
        K_bh =
            0.022 - 0.280 * tau + 0.828 * squared(tau) + 0.765 * powe(tau, 3.);
    }

    return fmax(0., fmin(1., K_bh));
}

/**
@brief Clearness index of diffuse radiation

Based on relationships developed by Boes (1981) and ASCE-EWRI 2005 updated
coefficients as cited by Allen et al. 2006 @cite allen2006AaFM

@param K_b Clearness index of direct beam radiation
    for cloudless conditions [-]

@return Clearness index of diffuse radiation [-]
*/
double clearnessindex_diffuse(double K_b) {
    double K_d;

    // Allen et al. 2006: eq. 19
    if (GE(K_b, 0.15)) {
        K_d = 0.35 - 0.36 * K_b;

    } else if (GT(K_b, 0.065)) {
        K_d = 0.18 + 0.82 * K_b;

    } else {
        K_d = 0.10 + 2.08 * K_b;
    }

    return fmax(0., fmin(1., K_d));
}

/**
@brief Conversion factor from observed shortwave radiation to
daily global horizontal irradiation

@param[in] desc_rsds Description of the exact type and units of `rsds` with
    - 0: `rsds` represents daily global horizontal irradiation [MJ / m2]
    - 1: `rsds` represents flux density [W / m2] for a
      (hypothetical) flat horizon averaged over an entire day (24 hour period)
    - 2: `rsds` represents flux density [W / m2] for a
      (hypothetical) flat horizon averaged over the daylight period of the day
    - #DESC_RSDS_CLEARNESSINDEX (internal use only, not a user option):
      `rsds` represents the clearness index, i.e., the ratio of
      daily global horizontal irradiation to
      daily extraterrestrial horizontal irradiation [-]
@param[in] dl Day length when the sun is above a (hypothetical) flat horizon
    [radians], i.e., sunset minus sunrise hour angle (used if `desc_rsds` = 2)
@param[in] H_oh Daily extraterrestrial horizontal irradiation [MJ / m2]
    (used if `desc_rsds` = #DESC_RSDS_CLEARNESSINDEX)
@param[out] LogInfo Holds information on warnings and errors

@return Factor that converts `rsds` to daily global horizontal irradiation
    [MJ / m2], i.e., `H_gh = factor * rsds`;
    \ref SW_MISSING (with an error) if `desc_rsds` is not recognized.
*/
double rsds_to_H_gh_factor(
    unsigned int desc_rsds, double dl, double H_oh, LOG_INFO *LogInfo
) {
    double factor = SW_MISSING;

    switch (desc_rsds) {
    // 0: `rsds` represents daily global horizontal irradiation [MJ / m2]
    case 0:
        factor = 1.;
        break;

    // 1: `rsds` represents flux density [W / m2] for a (hypothetical)
    // flat horizon averaged over an entire day (24 hour period)
    case 1:
        // Daily global horizontal irradiation [MJ/m2] from observed rsds
        // [W/m2] 1e-6 [M] * (24 * 60 * 60) [s/day] * rsds [W/m2]
        factor = 0.0864;
        break;

    // 2: `rsds` represents flux density [W / m2] for a (hypothetical)
    //    flat horizon averaged over the daylight period of the day
    case 2:
        // Daily global horizontal irradiation [MJ/m2] from observed rsds
        // [W/m2] 1e-6 [M] * dl [radian] * (12 * 60 * 60 / pi) [s/radian] *
        // rsds [W/m2]
        factor = 1e-6 * 43200. / swPI * dl;
        break;

    // `rsds` represents the clearness index [-] (internal use only)
    case DESC_RSDS_CLEARNESSINDEX:
        factor = H_oh;
        break;

    default:
        LogError(
            LogInfo,
            LOGERROR,
            "`desc_rsds` has an unrecognized value: %u",
            desc_rsds
        );
        break;
    }

    return factor;
}

/**
@brief Mean monthly clearness index from mean monthly shortwave radiation

The mean monthly clearness index of month \f$m\f$ [-] is the ratio of
the sums over the days \f$d\f$ of month \f$m\f$ of global horizontal and
of extraterrestrial horizontal irradiation [MJ / m2]
\f[K_{t,m} = \frac{\sum_{d \in m} c_d R_m}{\sum_{d \in m} H_{oh,d}}\f]
where \f$R_m\f$ is the mean monthly downward surface shortwave radiation
input and \f$c_d\f$ is the daily factor that converts it to
global horizontal irradiation, see rsds_to_H_gh_factor().
Thus, for flux density averaged over the daylight period (`desc_rsds` = 2),
\f$R_m\f$ is interpreted as the monthly sum of irradiation divided by the
total daylight duration of the month (i.e., the mean of daily flux densities
weighted by day length).

The ratio of sums (and not the mean of daily ratios) is used so that
a clearness index that is constant within a month,
i.e., \f$\sum_{d \in m} K_{t,m} H_{oh,d}\f$, reproduces the monthly sum of
global horizontal irradiation, i.e., the mean monthly input.
Daily global horizontal irradiation is later estimated as the product
of a daily clearness index (linearly interpolated from the monthly values)
and daily extraterrestrial horizontal irradiation \f$H_{oh,d}\f$,
see SW_SKY_new_year() and solar_radiation().
This approach retains the daily astronomical variation of radiation
within a month. The linear interpolation, however, does not conserve
monthly means exactly (deviations of up to about 3% for the example
inputs, but up to tens of percent in months near polar night where
extraterrestrial irradiation changes steeply within a month).

Months with little extraterrestrial irradiation
(mean daily \f$H_{oh} <\f$ #MIN_HOH_CLEARNESSINDEX, i.e., at high latitudes
during and near polar night, when the sun is at most a few degrees above
the horizon): the ratio is undefined (\f$H_{oh} = 0\f$) or ill-conditioned
because extraterrestrial irradiation is calculated geometrically
(without refraction, solar disk, and twilight) whereas radiation inputs
include these contributions. The clearness index of such a month
is set to the value of the nearest month with sufficient extraterrestrial
irradiation (mean of both if equally near); the input of such a month
does not affect results (but must be valid, see checkSky()).

Upper limit: a clearness index larger than 1 (monthly global irradiation
larger than extraterrestrial irradiation) is an error unless the fix
`fixMAXRSDS` is requested, which resets it to 1 with a warning
(as for daily inputs, see solar_radiation()).

Plausibility: a warning is issued (and the value is kept) if the
clearness index of a month is larger than the modeled clear-sky
clearness index \f$K_{cs,m}\f$ of the month, i.e.,
the ratio of the monthly sums of clear-sky global horizontal irradiation
(direct beam and diffuse, Allen et al. 2006 @cite allen2006AaFM, eqs. 17-19,
for clean air and dry air, i.e., actual vapor pressure of zero, which
maximizes clear-sky transmissivity) and of extraterrestrial horizontal
irradiation. \f$K_{cs,m}\f$ is not a physical upper limit:
eqs. 17-19 are empirical and underestimate transmissivity at low sun
angles, and multiple reflections over snow can further increase
observed global irradiation. Daily observed radiation is likewise not
limited to clear-sky values, see solar_radiation().

@note The function utilizes memoized values for the site-specific
latitude, slope, and aspect, see sun_hourangles().

@param[in,out] SW_AtmDem Memoized variables pertaining to atmospheric demand.
@param[in] lat Latitude of the site [radians].
@param[in] elev Elevation of the site [m a.s.l.].
@param[in] slope Slope of the site
    between 0 (horizontal) and pi / 2 (vertical) [radians].
@param[in] aspect Surface aspect of the site [radians], see sun_hourangles().
@param[in] shortWaveRad Array of size #MAX_MONTHS with
    mean monthly downward surface shortwave radiation
    (type and units described by `desc_rsds`)
@param[in] desc_rsds Description of the exact type and units of
    `shortWaveRad`, see rsds_to_H_gh_factor()
    (#DESC_RSDS_CLEARNESSINDEX is not permitted)
@param[in] fixMAXRSDS Request to reset the clearness index
    if larger than 1 (otherwise, an error is reported).
@param[in] reportWarnings Report warnings (errors are always reported);
    used to avoid repeating the same warnings each time the values are
    re-calculated (e.g., at changes between leap and non-leap years).
@param[in] cum_monthdays Monthly cumulative number of days for "current"
    year
@param[out] clearnessIndex Array of size #MAX_MONTHS with mean monthly
    clearness index [0-1]
@param[out] LogInfo Holds information on warnings and errors
*/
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
) {
    unsigned int doy;
    unsigned int month;
    unsigned int ndays;
    unsigned int k;
    unsigned int mBefore;
    unsigned int mAfter;
    double sun_angles[7];
    double int_cos_theta[2];
    double int_sin_beta[2];
    double H_o[2];
    double factor;
    double K_b;
    double P;
    double K_cs;
    double sumH_gh[MAX_MONTHS] = {0.};
    double sumH_oh[MAX_MONTHS] = {0.};
    double sumH_cs[MAX_MONTHS] = {0.};
    Bool isDefined[MAX_MONTHS];
    Bool anyDefined = swFALSE;

    if (desc_rsds >= N_DESC_RSDS) {
        LogError(
            LogInfo,
            LOGERROR,
            "`desc_rsds` (%u) is not a valid description of "
            "mean monthly shortwave radiation inputs.",
            desc_rsds
        );
        return; // Exit function prematurely due to error
    }

    P = atmospheric_pressure(elev);

    //--- Monthly sums of extraterrestrial, clear-sky, and global
    //    horizontal irradiation
    for (doy = 1; doy <= cum_monthdays[Dec]; doy++) {
        month = doy2month(doy, cum_monthdays);

        sun_hourangles(
            SW_AtmDem,
            doy,
            lat,
            slope,
            aspect,
            sun_angles,
            int_cos_theta,
            int_sin_beta
        );

        solar_radiation_extraterrestrial(
            SW_AtmDem->memoized_G_o, doy, int_cos_theta, H_o
        );

        factor = rsds_to_H_gh_factor(
            desc_rsds, sun_angles[6] - sun_angles[1], H_o[0], LogInfo
        );
        if (LogInfo->stopRun) {
            return; // Exit function prematurely due to error
        }

        // Clear-sky (clean and dry air) transmissivity: eqs. 17 and 19
        K_b = clearsky_directbeam(P, 0., int_sin_beta[0]);

        sumH_oh[month] += H_o[0];
        sumH_cs[month] += (K_b + clearnessindex_diffuse(K_b)) * H_o[0];
        sumH_gh[month] += factor * shortWaveRad[month];
    }

    //--- Mean monthly clearness index of months with sufficient sun
    for (month = 0; month < MAX_MONTHS; month++) {
        ndays = (month == Jan) ?
                    cum_monthdays[Jan] :
                    cum_monthdays[month] - cum_monthdays[month - 1];

        isDefined[month] =
            (Bool) GE(sumH_oh[month] / ndays, MIN_HOH_CLEARNESSINDEX);

        if (!isDefined[month]) {
            continue;
        }

        anyDefined = swTRUE;
        clearnessIndex[month] = sumH_gh[month] / sumH_oh[month];
        K_cs = sumH_cs[month] / sumH_oh[month];

        if (GT(clearnessIndex[month], 1.)) {
            if (!fixMAXRSDS) {
                LogError(
                    LogInfo,
                    LOGERROR,
                    "Mean monthly shortwave radiation of month %u "
                    "(including any scaling) is larger "
                    "than extraterrestrial irradiation "
                    "(monthly sums: Hgh = %f > Hoh = %f [MJ m-2]).",
                    month + 1,
                    sumH_gh[month],
                    sumH_oh[month]
                );
                return; // Exit function prematurely due to error
            }

            if (reportWarnings) {
                LogError(
                    LogInfo,
                    LOGWARN,
                    "Mean monthly clearness index of month %u (%f) "
                    "(including any scaling) is larger than 1 "
                    "and is reset to 1.",
                    month + 1,
                    clearnessIndex[month]
                );
            }

            clearnessIndex[month] = 1.;

        } else if (reportWarnings && GT(clearnessIndex[month], K_cs)) {
            LogError(
                LogInfo,
                LOGWARN,
                "Mean monthly clearness index of month %u (%f) "
                "(including any scaling) is larger than the modeled "
                "clear-sky clearness index (%f); the value is used as is.",
                month + 1,
                clearnessIndex[month],
                K_cs
            );
        }
    }

    if (!anyDefined) {
        LogError(
            LogInfo,
            LOGERROR,
            "Mean monthly clearness index cannot be calculated because "
            "extraterrestrial irradiation is too small in every month."
        );
        return; // Exit function prematurely due to error
    }

    //--- Months with insufficient sun: value of nearest month(s) with sun
    for (month = 0; month < MAX_MONTHS; month++) {
        if (isDefined[month]) {
            continue;
        }

        for (k = 1; k <= MAX_MONTHS / 2; k++) {
            mBefore = (month + MAX_MONTHS - k) % MAX_MONTHS;
            mAfter = (month + k) % MAX_MONTHS;

            if (isDefined[mBefore] && isDefined[mAfter]) {
                clearnessIndex[month] =
                    (clearnessIndex[mBefore] + clearnessIndex[mAfter]) / 2.;
                break;
            }
            if (isDefined[mBefore] || isDefined[mAfter]) {
                clearnessIndex[month] = isDefined[mBefore] ?
                                            clearnessIndex[mBefore] :
                                            clearnessIndex[mAfter];
                break;
            }
        }
    }
}

/**
@brief Daily global irradiation on (tilted) surface

We use the clear-sky and separation model
by Allen et al. 2006 @cite allen2006AaFM which is
based on Majumdar et al. 1972 and updated by ASCE-EWRI 2005;
additionally, we incorporate effects of cloud cover based
on a relationship developed by Angstrom 1924 @cite angstrom1924QJRMS to
represent all-sky conditions.

We use the anisotropic HDKR transposition model
(Reindl et al. 1990 @cite reindl1990SE) to
transpose direct and diffuse radiation to a tilted surface.

The transposition equations of Allen et al. 2006 @cite allen2006AaFM
are rearranged to avoid their ratio of expected direct beam radiation
on the tilted vs. the horizontal surface (eq. 34)
\f[f_B = \frac{K_{bt}}{K_{bh}} \frac{H_{ot}}{H_{oh}}\f]
which divides by the clear-sky direct beam transmissivity index
of the horizontal surface \f$K_{bh}\f$ (eq. 17) and by \f$H_{oh}\f$;
\f$K_{bh}\f$ becomes exponentially small at low sun and is zero
if the sun does not rise. Allen et al. 2006 use \f$f_B\f$ only as product
with a horizontal direct beam transmissivity index \f$K_b\f$
(\f$K_{bh}\f$ or \f$K_{bh,obs}\f$) and with \f$H_{oh}\f$, i.e.,
\f[f_B K_b H_{oh} = r K_{bt} H_{ot}\f]
with \f$r = K_b / K_{bh}\f$ [-], i.e., the ratio of actual to clear-sky
direct beam transmissivity index of the horizontal surface, which is 1
if \f$K_b = K_{bh}\f$ (and is limited if \f$K_b = K_{bh,obs}\f$,
see notes). The isotropic and horizon-brightening part of the HDKR
diffuse factor \f$f_{ia}\f$ (eq. 33) is
\f[f_{ihz} = f_i (1 - K_b) \left(1 + \sqrt{\frac{K_b}{K_b + K_d}}
    \sin^3\left(\frac{s}{2}\right)\right)\f]
where \f$f_i\f$ is the isotropic factor (eq. 32), \f$K_d\f$ is the
diffuse transmissivity index of the horizontal surface [-], and \f$s\f$ is
the slope angle [radians] (symbol as in Allen et al. 2006);
thus, \f$f_{ia} = f_{ihz} + f_B K_b\f$.
The tilted direct beam \f$H_{bt}\f$ and diffuse \f$H_{dt}\f$
irradiation are then
    - without observed radiation (eqs. 30, 31, 33 with additional cloud
      effects \f$k_c\f$; \f$K_b = K_{bh}\f$, \f$K_d = K_{dh}\f$):
      \f[H_{bt} = k_c K_{bt} H_{ot}\f]
      \f[H_{dt} = k_c \left(f_{ihz} H_{dh} + K_{bt} K_{dh} H_{ot}\right)\f]
    - with observed radiation (eqs. 38, 40;
      \f$K_b = K_{bh,obs}\f$, \f$K_d = K_{dh,obs}\f$):
      \f[H_{bt} = r K_{bt} H_{ot}\f]
      \f[H_{dt} = f_{ihz} K_{dh,obs} H_{oh} + r K_{bt} K_{dh,obs} H_{ot}\f]

These rearrangements are mathematically identical to the original equations
but avoid large or undefined intermediate values.

@note
    - Surface irradiation is estimated from extraterrestrial radiation
      if observed downward surface shortwave radiation `rsds` is not available,
      i.e., equal to \ref SW_MISSING.
        - If observed `cloud_cover` is available, then additional cloud effects
          are estimated as part of atmospheric attenuation; otherwise, they are
          ignored.
        - relative sunshine duration is approximated by the cloud-free fraction
          of the sky which is known to be problematic,
          e.g., @cite essa2004MAP, @cite matuszko2012IJC
    - Surface irradiation is derived from observed downward surface shortwave
      radiation `rsds`, if available.
        - If observed `cloud_cover` is not available,
          i.e., equal to \ref SW_MISSING, then `cloud_cover` is estimated
          from both observed radiation and expected cloud-less radiation.
        - The direct beam transmissivity index derived from observed
          radiation (Allen et al. 2006: eq. 41) does not depend on sun
          angle whereas the clear-sky direct beam transmissivity index
          \f$K_{bh}\f$ (eq. 17) decreases exponentially at low sun.
          Without limit, the tilted direct beam irradiation \f$H_{bt}\f$
          can exceed the tilted extraterrestrial irradiation \f$H_{ot}\f$,
          e.g., on steep, equator-facing slopes at high latitudes.
          Thus, the ratio \f$r\f$ is limited to
          \f[r \le \min\left(\max\left(1,
              \frac{\tau_{obs}}{K_{bh} + K_{dh}}\right),
              \frac{1}{K_{bt}}\right)\f]
          where \f$\tau_{obs} = H_{gh} / H_{oh}\f$ (eq. 39).
          The first term allows the observed direct beam to exceed the
          clear-sky direct beam only if the observed sky is clearer than the
          modeled clear sky; then, the clear-sky direct beam fraction is
          maintained. The second term guarantees \f$H_{bt} \le H_{ot}\f$;
          it is applied only if \f$H_{ot} > 0\f$ (otherwise,
          \f$H_{bt} = 0\f$) and is a safeguard (it was not active in tests
          with \f$H_{ot} > 0\f$ because the first term is sufficient).
          \f$K_{bh,obs} = r K_{bh}\f$ is reduced accordingly and
          the excess is attributed to diffuse radiation (eq. 42)
          so that \f$K_{bh,obs} + K_{dh,obs} = \tau_{obs}\f$.
          The limit is active whenever eq. 41 attributes a larger direct beam
          fraction than the clear-sky model, i.e., results deviate from
          Allen et al. 2006 in these cases. Eq. 41a is eq. 19a expressed with
          \f$\tau = K_b + K_d = 0.35 + 0.64 K_b\f$. Thus, if
          \f$K_{bh} \ge 0.15\f$ (eq. 19a), eq. 41 does not exceed
          \f$K_{bh}\f$ for \f$\tau_{obs} \le K_{bh} + K_{dh}\f$; however,
          if the observed sky is clearer than the modeled clear sky, then
          eq. 41a increases direct beam by \f$1 / 0.64 \approx 1.56\f$ times
          the excess \f$\tau_{obs} - (K_{bh} + K_{dh})\f$ and reduces
          diffuse accordingly, and the first term is always active. If
          \f$K_{bh} < 0.15\f$ (low sun; eqs. 19b, 19c), the limit can also be
          active for \f$\tau_{obs} \le K_{bh} + K_{dh}\f$.
        - \f$\tau_{obs}\f$ is set to zero if there is no extraterrestrial
          horizontal irradiation, i.e., \f$H_{oh} = 0\f$ (polar night;
          then, observed \f$H_{gh}\f$ must be zero as well).

@param[in,out] SW_AtmDem Memoized variables pertaining to atmospheric demand.
@param[in] doy Day of year [1-366].
@param[in] lat Latitude of the site [radians].
@param[in] elev Elevation of the site [m a.s.l.].
@param[in] slope Slope of the site
    between 0 (horizontal) and pi / 2 (vertical) [radians].
@param[in] aspect Surface aspect of the site [radians]. A value of
    \ref SW_MISSING indicates no data, i.e., treat it as if slope = 0;
    South facing slope: aspect = 0, East = -pi / 2, West = pi / 2, North = ±pi.
@param[in] albedo Average albedo of the surrounding ground surface
    below the inclined surface [0-1].
@param[in,out] cloud_cover Percent of sky covered by clouds [0-100];
    optional, see notes
@param[in] e_a Actual vapor pressure [kPa]

@param[in] rsds Observed downward surface shortwave radiation;
    optional, see notes and `type_rsds` for units and definitions
@param[in] desc_rsds Description of the exact type and units of `rsds`,
    see rsds_to_H_gh_factor()
@param[in] fixMAXRSDS Request to reset \p rsds if larger than \p H_oh.

@param[out] H_oh Daily extraterrestrial horizontal irradiation [MJ / m2]
@param[out] H_ot Daily extraterrestrial tilted irradiation [MJ / m2]
@param[out] H_gh Daily global horizontal irradiation [MJ / m2]
@param[out] LogInfo Holds information on warnings and errors

@return H_gt Daily global (tilted) irradiation [MJ / m2]
*/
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
) {
    double P;
    double sun_angles[7];
    double int_cos_theta[2];
    double int_sin_beta[2];
    double H_o[2];
    double k_c = SW_MISSING;
    double dl;
    double convert_rsds_to_H_gh;
    double tau_h_obs;
    double H_bh_calc;
    double H_dh_calc;
    double K_bh_calc;
    double K_dh_calc;
    double K_bh_obs;
    double K_dh_obs;
    double H_bt;
    double H_dt;
    double H_rt;
    double K_bt_calc;
    double tau_h_calc;
    double r_b;
    double r_b_max;
    double f_ihz;
    double f_i;
    double H_g;


    //--- Calculate daily integration of cos(theta) and sin(beta)
    //    for horizontal and tilted surfaces
    sun_hourangles(
        SW_AtmDem,
        doy,
        lat,
        slope,
        aspect,
        sun_angles,
        int_cos_theta,
        int_sin_beta
    );


    //--- Daily extraterrestrial irradiation H_o [H_oh, H_ot]
    solar_radiation_extraterrestrial(
        SW_AtmDem->memoized_G_o, doy, int_cos_theta, H_o
    );

    *H_oh = H_o[0];
    *H_ot = H_o[1];


    //--- Atmospheric attenuation
    // Calculate atmospheric pressure
    P = atmospheric_pressure(elev);

    //--- Calculate expected H_gh components from extraterrestrial radiation
    //--- Separation/decomposition: separate global horizontal irradiation H_gh
    // into direct and diffuse radiation components

    // Atmospheric attenuation: clear-sky model for direct beam irradiation
    K_bh_calc = clearsky_directbeam(P, e_a, int_sin_beta[0]);
    H_bh_calc = K_bh_calc * (*H_oh); // Allen et al. 2006: eq. 24

    // Diffuse irradiation
    K_dh_calc = clearnessindex_diffuse(K_bh_calc);
    H_dh_calc = K_dh_calc * (*H_oh); // Allen et al. 2006: eq. 25


    //--- Global horizontal irradiation
    if (missing(rsds)) {
        // Atmospheric attenuation: additional cloud effects
        if (missing(*cloud_cover)) {
            k_c = 1.; // ignore additional cloud cover effects

        } else {
            // k_c = overcast_attenuation_KastenCzeplak1980(*cloud_cover /
            // 100.);

            // TODO: improve estimation of sunshine_fraction n/N
            // e.g., Essa and Etman 2004 (Meteorol Atmos Physics) and
            // Matuszko 2012 (Int J Climatol) suggest that n/N != 1 - C

            // Note: if `overcast_attenuation_Angstrom1924()` is changed, then
            // reflect updates in section `derive cloud cover if missing`
            k_c = overcast_attenuation_Angstrom1924(1. - *cloud_cover / 100.);
        }

        // Use calculated expected radiation for H_gh
        *H_gh =
            k_c * (H_bh_calc + H_dh_calc); // Allen et al. 2006: eq. 23 + k_c

    } else {
        // Use observed radiation for H_gh

        //--- Deal with specific type and units of observed `rsds`
        // Day length [radian] when sun is above a hypothetical flat horizon
        dl = sun_angles[6] - sun_angles[1];

        convert_rsds_to_H_gh =
            rsds_to_H_gh_factor(desc_rsds, dl, *H_oh, LogInfo);
        if (LogInfo->stopRun) {
            return SW_MISSING; // Exit function prematurely due to error
        }

        *H_gh = convert_rsds_to_H_gh * rsds;


        if (GT(*H_gh, *H_oh)) {
            /* Negative observed rsds errors out in checkYearlyWeather() */
            if (fixMAXRSDS) {
                LogError(
                    LogInfo,
                    LOGWARN,
                    "Observed rsds (Hgh = %f [MJ m-2]) is reset to "
                    "Hoh (%f [MJ m-2]).",
                    *H_gh,
                    *H_oh
                );

                *H_gh = *H_oh;

            } else {
                LogError(
                    LogInfo,
                    LOGERROR,
                    "Observed rsds (Hgh = %f [MJ m-2]) is larger than "
                    "Hoh (%f [MJ m-2]).",
                    *H_gh,
                    *H_oh
                );
            }
        }


        //--- Derive cloud cover if missing
        if (missing(*cloud_cover)) {
            // Estimate cloud cover from calculated cloud-less H_gh and observed
            // H_gh
            k_c = 1.;
            if (!EQ(H_bh_calc + H_dh_calc, 0.)) {
                k_c = fmax(0., fmin(1., *H_gh / (H_bh_calc + H_dh_calc)));
            }

            // Inverse of `overcast_attenuation_Angstrom1924(1. - cloud_cover /
            // 100.)`
            *cloud_cover =
                fmax(0., fmin(100., 100. * (1. - (k_c - 0.25) / 0.75)));
        }
    }


    //--- Global tilted irradiation ------
    //--- Transposition: transpose direct and diffuse radiation to tilted
    // surface
    if (has_tilted_surface(slope, aspect)) {

        // Tilted direct beam transmissivity index
        K_bt_calc = clearsky_directbeam(P, e_a, int_sin_beta[1]);

        // Note: the ratio of expected direct beam radiation on slope vs
        // horizontal surface f_B = K_bt_calc / K_bh_calc * H_ot / H_oh
        // (Allen et al. 2006: eq. 34) is not calculated explicitly;
        // it appears only in products f_B * K_b * H_oh (with K_b equal to
        // K_bh_calc or K_bh_obs) which are rearranged to
        // r_b * K_bt_calc * H_ot with r_b = K_b / K_bh_calc
        // (see function documentation)

        // Factor for diffuse irradiation (isotropic)
        // Allen et al. 2006: eq. 32
        f_i = 0.75 + 0.25 * cos(slope) - slope / swPI2;


        if (missing(rsds)) {
            //--- Estimate (expected) H_gt components from extraterrestrial
            // radiation

            // Direct beam irradiation
            // Allen et al. 2006: eq. 30 + k_c
            H_bt = K_bt_calc * k_c * (*H_ot);

            // Diffuse irradiation (anisotropic):
            // HDKR model (Reindl et al. 1990)
            // Allen et al. 2006: eqs. 31 and 33 rearranged:
            //   H_dt = f_ia * k_c * H_dh_calc
            //   with f_ia = f_ihz + f_B * K_bh_calc and
            //   f_B * K_bh_calc * H_dh_calc = K_bt_calc * K_dh_calc * H_ot
            //   (because H_dh_calc = K_dh_calc * H_oh)
            if (GT(K_bh_calc + K_dh_calc, 0.)) {
                // isotropic and horizon-brightening part of f_ia
                f_ihz = f_i * (1. - K_bh_calc) *
                        (1. + sqrt(K_bh_calc / (K_bh_calc + K_dh_calc)) *
                                  pow(sin(slope / 2.), 3.));

                H_dt =
                    k_c * (f_ihz * H_dh_calc + K_bt_calc * K_dh_calc * (*H_ot));
            } else {
                H_dt = 0.;
            }

        } else {
            //--- Estimate H_gt components from observed radiation

            // Observed atmospheric transmissivity for the horizontal surface

            // direct + diffuse transmissivity [-]
            // Allen et al. 2006: eq. 39; explicitly zero if there is no
            // extraterrestrial irradiation (polar night; then H_gh is zero)
            tau_h_obs = GT(*H_oh, 0.) ? (*H_gh) / (*H_oh) : 0.;

            // direct beam transmissivity index [-]: Allen et al. 2006: eq. 41
            K_bh_obs = actual_horizontal_transmissivityindex(tau_h_obs);

            // Ratio r_b of observed to clear-sky direct beam transmissivity
            // of the horizontal surface [-] with upper limit r_b_max:
            // eq. 41 does not depend on sun angle whereas the clear-sky
            // K_bh_calc (eq. 17) decreases exponentially at low sun;
            // without limit, H_bt can exceed H_ot (see function documentation)
            if (GT(K_bh_calc, 0.)) {
                // (i) observed direct beam may exceed clear-sky direct beam
                // only if observed sky is clearer than modeled clear sky;
                // then, direct beam is scaled by the same factor as total
                // transmissivity, i.e., clear-sky direct beam fraction is kept
                tau_h_calc = K_bh_calc + K_dh_calc; // > 0 (eq. 19)
                r_b_max = fmax(1., tau_h_obs / tau_h_calc);

                // (ii) tilted direct beam cannot exceed H_ot:
                // r_b * K_bt_calc <= 1 (safeguard; not needed if H_ot is zero
                // because then H_bt is zero; the check of H_ot is kept as a
                // safeguard against a positive K_bt_calc while H_ot is zero,
                // which occurred with the earlier sun_hourangles(), e.g.,
                // lat -80, slope 30, aspect 0, doy 281)
                if (GT(*H_ot, 0.) && GT(r_b_max * K_bt_calc, 1.)) {
                    r_b_max = 1. / K_bt_calc;
                }

                if (K_bh_obs > r_b_max * K_bh_calc) {
                    r_b = r_b_max;
                    K_bh_obs = r_b * K_bh_calc;
                } else {
                    r_b = K_bh_obs / K_bh_calc;
                }

            } else {
                // No clear-sky direct beam on the horizontal surface
                r_b = 0.;
                K_bh_obs = 0.;
            }

            // diffuse transmissivity index [-]: Allen et al. 2006: eq. 42
            // limited direct beam excess is attributed to diffuse
            // so that direct + diffuse continue to sum to observed tau_h_obs
            K_dh_obs = tau_h_obs - K_bh_obs;


            // Direct beam irradiation
            // Allen et al. 2006: eq. 38 part 1 rearranged:
            //   H_bt = f_B * K_bh_obs * H_oh = r_b * K_bt_calc * H_ot
            H_bt = r_b * K_bt_calc * (*H_ot);

            // Diffuse irradiation
            // Allen et al. 2006: eq. 38 part 2 and eq. 40 (see eq. 33)
            // rearranged:
            //   H_dt = f_ia * K_dh_obs * H_oh
            //   with f_ia = f_ihz + f_B * K_bh_obs and
            //   f_B * K_bh_obs * K_dh_obs * H_oh =
            //     r_b * K_bt_calc * K_dh_obs * H_ot
            if (GT(K_bh_obs + K_dh_obs, 0.)) {
                // isotropic and horizon-brightening part of f_ia
                f_ihz = f_i * (1. - K_bh_obs) *
                        (1. + sqrt(K_bh_obs / (K_bh_obs + K_dh_obs)) *
                                  pow(sin(slope / 2.), 3.));

                H_dt = f_ihz * K_dh_obs * (*H_oh) +
                       r_b * K_bt_calc * K_dh_obs * (*H_ot);
            } else {
                H_dt = 0.;
            }
        }


        // Reflected irradiation
        // based on Allen et al. 2006: eq. 36 if H_gh derived from H_oh
        // based on Allen et al. 2006: eq. 38 part 3 if observed H_gh
        H_rt = albedo * (1. - f_i) * (*H_gh);

        // Daily global tilted irradiation H_gt
        // if H_* are derived from H_oh: Allen et al. 2006: eq. 29
        // if H_* are derived from observed: Allen et al. 2006: eq. 38
        H_g = H_bt + H_dt + H_rt;

    } else {
        // Horizontal surface: no transposition; no reflected radiation
        H_g = *H_gh;
    }


    // Check for reasonable range of radiation [MJ/m2]
    //   - 50 MJ/m2 estimated as upper limit of H_oh from
    //     Duffie & Beckman 2013: Table 1.10.1
    if (!(H_g >= 0. && H_g <= 50)) {
        LogError(
            LogInfo,
            LOGERROR,
            "Solar radiation (%f) out of valid range (0-50 MJ m-2).",
            H_g
        );
    }

    return H_g;
}

/**
@brief Theoretical black-body radiation based on Stefan-Boltzmann's law

Stefan-Boltzmann law = `sigma * Ta^4 [W / m2]`
with Stefan-Boltzmann constant = sigma = 5.670374 * 1e-8 [W / m2 / K4]
(http://physics.nist.gov/cgi-bin/cuu/Value?sigma).

@param T Temperature [C]
@return Radiation [W / m2]
*/
double blackbody_radiation(double T) {
    double tmp_K;

    tmp_K = 0.01 * (T + 273.15); // convert [C] to [Kelvin]
    return 5.670374 * squared(squared(tmp_K));
}

/**
@brief Atmospheric pressure based on elevation

Based on equation 7 (chapter 3) of Allen et al. (1998) @cite allen1998 and
equation 3 of Allen et al. (2005) @cite ASCE2005.

@param elev Site elevation [m above mean sea level].
@return Atmospheric pressure [kPa]
*/
double atmospheric_pressure(double elev) {
    return 101.3 * powe((293. - 0.0065 * elev) / 293., 5.26);
}

/**
@brief Psychrometric constant `gamma`

Based on equation 8 (chapter 3) of Allen et al. (1998) @cite allen1998 and
equation 4 of Allen et al. (2005) @cite ASCE2005.

Prior to 2012-Oct-11, equation was based on
Penman (1948) @cite Penman1948 : `gamma [mmHg / F] = 0.27`

@param pressure Atmospheric pressure [kPa]

@return Psychrometric constant [kPa / K]
*/
double psychrometric_constant(double pressure) { return 0.000665 * pressure; }

/**
@brief Saturation vapor pressure of water and ice and the
slope of the saturation vapor pressure-temperature curve

Empirical equation derived from integrating the Clausius–Clapeyron equation
by Huang 2018 @cite huang2018JAMC.

The slope of the svp-T curve is obtained by derivation for temperature.

Saturation vapor pressure is over liquid water (Huang 2018: eq. 17) for
temperatures above 0 C and, if `overIce` is false, also for temperatures at
or below 0 C (supercooled water); the equation for water deviates from
the formulation for supercooled water by Murphy & Koop 2005
@cite murphy2005QJRMS by less than 0.15% down to -20 C and
by less than 1.5% down to -40 C.
Saturation vapor pressure is over ice (Huang 2018: eq. 18) for temperatures
at or below 0 C if `overIce` is true.

Humidity conversions use saturation over liquid water
(`overIce` is false), except for relative humidity inputs that are
relative to ice (see #SW_WEATHER_INPUTS.isRelHumidInputOverIce);
petfunc() uses saturation over ice below 0 C.

@param[in] T Temperature [C]
@param[in] overIce If true, then saturation vapor pressure is over ice at
    or below 0 C; if false, then over liquid water at all temperatures.
@param[out] slope_svp_to_t Slope of es:T [kPa / K]

@return Saturation vapor pressure [kPa]
*/
double svp(double T, Bool overIce, double *slope_svp_to_t) {
    double tmp;
    double tmp0;
    double tmp1;
    double tmp2;
    double tmp3;
    double dp;
    double svp;

    if (T > 0 || !overIce) {
        // Derivation for Huang 2018: eq. 17
        tmp0 = T + 105.;
        tmp1 = pow(tmp0, 1.57);
        tmp = T + 237.1;
        tmp2 = 4924.99 / squared(tmp);
        tmp3 = exp(34.494 - 4924.99 / tmp);
        dp = 1.57 * pow(tmp0, 0.57);

    } else {
        // Derivation for Huang 2018: eq. 18
        tmp0 = T + 868.;
        tmp1 = squared(tmp0);
        tmp = T + 278.;
        tmp2 = 6545.8 / squared(tmp);
        tmp3 = exp(43.494 - 6545.8 / tmp);
        dp = 2. * tmp0;
    }

    svp = tmp3 / tmp1;
    *slope_svp_to_t = svp * tmp2 - tmp3 / squared(tmp1) * dp;
    (*slope_svp_to_t) *= 1e-3;

    return 1e-3 * svp;
}

/**
@brief Calculate relative humidity from vapor pressure and temperature

Relative humidity is relative to saturation over liquid water at all
temperatures (convention used internally by SOILWAT2), see svp().

@param vp Daily mean vapor pressure [kPa]
@param meanTemp Daily mean air temperature [C]

@return Calculated relative humidity [0-100 %]
*/
double relativeHumidity1(double vp, double meanTemp) {
    double tempSlope;
    double svpVal = svp(meanTemp, swFALSE, &tempSlope);
    return 100. * vp / svpVal;
}

/**
@brief Calculate actual vapor pressure based on relative humidity and mean
temperature

Implements equation 14 by Allen et al. (2005) @cite ASCE2005
with saturation vapor pressure by svp() (Huang 2018 @cite huang2018JAMC).

@param hurs Daily mean relative humidity [%]
@param meanTemp Daily mean air temperature [C]
@param overIce If true, then relative humidity is relative to saturation
    over ice at or below 0 C; if false, then relative to saturation over
    liquid water at all temperatures (convention used internally by
    SOILWAT2 and by the inverse relativeHumidity1()), see svp().

@return Calculated actual vapor pressure [kPa]
*/
double actualVaporPressure1(double hurs, double meanTemp, Bool overIce) {
    double tempSlope;

    // Allen et al. 2005 eq 14 with saturation vapor pressure from svp()
    return (hurs / 100.) * svp(meanTemp, overIce, &tempSlope);
}

/**
@brief Calculate actual vapor pressure from daily minimum and maximum of
air temperature and relative humidity

Implements equation 11 by Allen et al. (2005) @cite ASCE2005
with saturation vapor pressure by svp() (via actualVaporPressure1()).

@param maxHurs Daily maximum relative humidity [%]
@param minHurs Daily minimum relative humidity [%]
@param maxTemp Daily maximum air temperature [C]
@param minTemp Daily minimum air temperature [C]
@param overIce If true, then relative humidity is relative to saturation
    over ice at or below 0 C; if false, then relative to saturation over
    liquid water at all temperatures, see actualVaporPressure1().

@return Calculated actual vapor pressure [kPa]
*/
double actualVaporPressure2(
    double maxHurs, double minHurs, double maxTemp, double minTemp, Bool overIce
) {
    // Allen et al. 2005 eq 11
    return (actualVaporPressure1(minHurs, maxTemp, overIce) +
            actualVaporPressure1(maxHurs, minTemp, overIce)) /
           2;
}

/**
@brief Calculate actual vapor pressure based on dew point temperature

Implements equation 8 by Allen et al. (2005) @cite ASCE2005
with saturation vapor pressure over liquid water by svp()
(dew point temperature is, by definition, relative to liquid water;
the equivalent relative to ice is the frost point temperature).

@param dewpointTemp 2m dew point temperature [C]

@return Calculated actual vapor pressure [kPa]
*/
double actualVaporPressure3(double dewpointTemp) {
    double tempSlope;

    // Allen et al. 2005 eq 8
    return svp(dewpointTemp, swFALSE, &tempSlope);
}

/**
@brief Calculate actual vapor pressure from specific humidity and elevation

@param huss Daily mean specific humidity [g kg-1]
@param elevation Site elevation [m above mean sea level].

@return Calculated actual vapor pressure [kPa]
*/
double actualVaporPressure4(double huss, double elevation) {
    // Rd = specific gas constant for dry air (J kg−1 K−1)
    // Rv = specific gas constant for water vapor (J kg−1 K−1)
    // e = vapor pressure (Pa)
    // p = air pressure (Pa)

    double vpVal;

    /* Rd / Rv = 287.052874 [J kg−1 K−1] / 461.50 [J kg−1 K−1] */
    static const double RdToRv = 0.6220;
    double p = atmospheric_pressure(elevation);

    huss *= 1e-3; /* convert [g kg-1] to [kg kg-1] */

    /* huss = q = Rd / Rv * e / (p - e * (1 - Rd / Rv)) */
    vpVal = huss * p / (RdToRv + huss * (1. - RdToRv));

    return vpVal;
}

/**
@brief Daily potential evapotranspiration

Equations based on Penman 1948 @cite Penman1948.

Note: Penman 1948 @cite Penman1948 assumes that net heat and vapor exchange
with ground and surrounding areas is negligible over a daily time step.

Humidity enters as actual vapor pressure (and not as relative humidity),
i.e., the same humidity variable that is used by solar_radiation().
Actual vapor pressure is limited to saturation vapor pressure at
average air temperature (calculated with svp()), i.e., the vapor pressure
deficit is not negative.

@param H_g Global horizontal/tilted irradiation [MJ / m2]
@param avgtemp Average air temperature [C]
@param elev Elevation of site [m asl]
@param reflec  Albedo [-]
@param actualVaporPressure Average actual vapor pressure [kPa]
@param windsp Average wind speed at 2-m above ground [m / s]
@param cloudcov Average cloud cover [%]
@param[out] LogInfo Holds information on warnings and errors

@return Potential evapotranspiration [cm / day], not negative; zero if
    the Penman (1948) estimate is negative (no minimum value);
    \ref SW_MISSING (with an error) if cloud cover or actual vapor pressure
    are missing or if the inputs result in a non-finite value
*/
double petfunc(
    double H_g,
    double avgtemp,
    double elev,
    double reflec,
    double actualVaporPressure,
    double windsp,
    double cloudcov,
    LOG_INFO *LogInfo
) {

    double Ea;
    double Rn;
    double Rc;
    double Rbb;
    double delta;
    double clrsky;
    double ea;
    double ed;
    double P_kPa;
    double gamma;
    double pet;

    /* Unit conversion factors:
     1 langley = 1 ly = 41840 J/m2 = 0.0168 evaporative-mm
      (1 [ly] / 2490 [kJ/kg heat of vaporization at about T = 10-15 C],
      see also Allen et al. (1998, ch. 1))
     1 mmHg = 101.325/760 kPa = 0.1333 kPa
     1 mile = 1609.344 m
     0 C = 273.15 K
    */
    static const double
        // [mmHg / F] = [kPa / K] * [mmHg / kPa] =
        //            = [kPa / K] * (760. / 101.325)
        convert_kPa__to__mmHg = 7.5006168;

    static const double
        // [mmHg / F] = [kPa / K] * [mmHg / kPa] =
        //            = [kPa / K] * (760. / 101.325)
        // [miles / day] = [m / s] * [miles / m] * [s / day] =
        //               = [m / s] * (1 / 1609.344) * 86400
        convert_m_per_s__to__miles_per_day = 53.686471;

    static const double
        // [mmHg / F] = [kPa / K] * [mmHg / kPa] =
        //            = [kPa / K] * (760. / 101.325)
        // [langley] = [evaporative mm] * [kJ / m2] / [heat of vaporization] =
        //           = [evaporative mm] * (41.840) / 2490
        // 2490 [kJ/kg heat of vaporization at about T = 10-15 C], see also
        // Allen et al. (1998, ch. 1) convert_ly__to__mm = 0.0168,

        // [W / m2] = [evaporative mm / day] * [kJ / s / m2] * [s / day] / [heat
        // of vaporization] =
        //            [evaporative mm / day] * 1e-3 * 86400 / 2490
        convert_W_per_m2__to__mm_per_day = 0.0346988;

    static const double
        // [mmHg / F] = [kPa / K] * [mmHg / kPa] =
        //            = [kPa / K] * (760. / 101.325)
        // [MJ / m2] = [evaporative mm / day] * [1e3 kJ / m2] / [heat of
        // vaporization] =
        //             [evaporative mm / day] * 1e3 / 2490
        convert_MJ_per_m2__to__mm_per_day = 0.4016063;


    //------ Convert input variables
    // Clear sky
    // Penman (1948): n/N = clrsky =
    //  = Ratio of actual/possible hours of sunshine =
    //  approximate with 1 - m/10 = 1 - fraction of sky covered by cloud

    if (missing(cloudcov)) {
        LogError(LogInfo, LOGERROR, "Cloud cover is missing.");

        return SW_MISSING; // Exit function prematurely due to error
    }

    if (missing(actualVaporPressure)) {
        LogError(LogInfo, LOGERROR, "Actual vapor pressure is missing.");

        return SW_MISSING; // Exit function prematurely due to error
    }

    clrsky = 1. - cloudcov / 100.;

    // Wind speed (2 meters above ground)
    windsp *= convert_m_per_s__to__miles_per_day;


    //------ Calculate incoming short wave radiation [mm / day]
    Rc = H_g * convert_MJ_per_m2__to__mm_per_day;


    // Calculate outgoing long wave radiation [mm / day]
    Rbb = blackbody_radiation(avgtemp);
    Rbb *= convert_W_per_m2__to__mm_per_day;


    //------ Calculate inputs to Penman's equation

    // Calculate atmospheric pressure [kPa]
    P_kPa = atmospheric_pressure(elev);

    // Calculate psychrometric constant [kPa / K]
    gamma = psychrometric_constant(P_kPa);


    // Saturation vapor pressure [mmHg]
    // and delta = slope of the svp-temperature curve [kPa / K]
    // (over ice below 0 C, i.e., evaporating surfaces are frozen)
    ea = svp(avgtemp, swTRUE, &delta); //   at air-Tave = ea
    ea *= convert_kPa__to__mmHg;

    // Actual vapor pressure [mmHg] (= saturation vapor pressure at dewpoint)
    // limited to saturation vapor pressure at average air temperature
    // (i.e., vapor pressure deficit is not negative)
    ed = fmin(ea, actualVaporPressure * convert_kPa__to__mmHg);


    //------ Calculate PET using Penman (1948):

    // Evaporation rate from open water:
    // Penman (1948), eqn. 19: par1 = Ea [mm / day] = evaporation rate from
    //  open water with ea instead of es as required in eqn. 16
    Ea = .35 * (ea - ed) * (1. + .0098 * windsp);

    // Net radiant energy available at surface = net irradiance:
    // Penman (1948), eqn. 13 [mm / day]: Rn = H [mm / day]
    // This assumes that net heat and vapor exchange with ground and surrounding
    // areas is negligible over time step (Penman 1948 eqn. 9)
    Rn = (1. - reflec) * Rc -
         Rbb * (.56 - .092 * sqrt(ed)) * (.10 + .90 * clrsky);

    // Penman's evaporation from open water = potential evapotranspiration
    // Penman (1948), eqn. 16: E [mm / day]
    // note: eqn. 16 expects units of delta and gamma to be [mmHg / F]; however,
    //       these units cancel each other out. Thus, we use here [kPa / K]
    pet = (delta * Rn + gamma * Ea) / (delta + gamma);

    if (!isfinite(pet)) {
        LogError(
            LogInfo,
            LOGERROR,
            "Potential evapotranspiration is not finite (%g) with "
            "H_g = %g, Tavg = %g, elev = %g, albedo = %g, e_a = %g, "
            "wind = %g, cloud cover = %g.",
            pet,
            H_g,
            avgtemp,
            elev,
            reflec,
            actualVaporPressure,
            windsp,
            cloudcov
        );

        return SW_MISSING; // Exit function prematurely due to error
    }

    // No evaporative demand if negative (i.e., condensation or deposition,
    // which are not simulated); no minimum value
    return fmax(0.1 * pet, 0.); // PET [cm / day]
}

/**
@brief Snow albedo with age-dependent decay

Power-decay form with separate accumulation/melt timescales based on equation 1
Livneh et al. (2010) @cite livneh2010JH.

    alpha(t) = max(alpha_min, alpha_max * A ^ (t ^ B))

Coefficients
    - alpha_max = 0.85
    - alpha_min = 0.40
    - Accumulation (T < 273.15 K):  A = 0.94, B = 0.58
    - Melt         (T >= 273.15 K): A = 0.82, B = 0.46

@param[in] snow_age  Days since last significant snowfall [days]
@param[in] tempC  Daily surface temperature [degC]
@param[in] alpha_max  Maximum snow albedo [0-1], default = 0.85
@return Broadband snow albedo [0-1]
*/
double snow_albedo(double snow_age, double tempC, double alpha_max) {
    static const double alpha_min = 0.40;
    static const double A_cold = 0.94;
    static const double B_cold = 0.58;
    static const double A_warm = 0.82;
    static const double B_warm = 0.46;
    static const double T_melt = 0.; /* degC */
    double A;
    double B;

    if (LE(snow_age, 0.)) {
        return alpha_max;
    }

    if (LT(tempC, T_melt)) {
        A = A_cold; /* accumulation season */
        B = B_cold;
    } else {
        A = A_warm; /* melt season */
        B = B_warm;
    }

    return fmax(alpha_min, alpha_max * pow(A, pow(snow_age, B)));
}

/**
@brief Bare-soil albedo with moisture-dependent darkening.

Exponential model following Lobell & Asner (2002) @cite lobell2002SSSAJ

\f[
    \alpha_\text{soil} = \alpha_\text{sat}
        + (\alpha_\text{dry} - \alpha_\text{sat})
        \cdot \exp\!\left(-c \cdot \frac{\theta}{\theta_\text{sat}}\right)
\f]

where \f$ \theta/\theta_\text{sat} \f$ is the degree of saturation.

@param[in] alpha_soil_dry Soil albedo at zero moisture [-];
    typical range 0.2-0.5
@param[in] alpha_soil_sat Saturated soil albedo [-];
    typical range 0.05-0.2; may be approximated by `f * alpha_dry` where
    f = 0.2-0.6 based on Lobell & Asner (2002) @cite lobell2002SSSAJ.
@param[in] c Exponential decay coefficient [-];
    range 3-13 across soil types and wavelengths
    (Fig. 3d of Lobell & Asner (2002) @cite lobell2002SSSAJ), e.g.,
    ~3.5 in Tibetan Plateau clay soils (Wang et al. 2005 @cite wang2005BM),
    12.7 in Bolivian moraine soils (Gascoin et al. 2009 @cite gascoin2009GRL)
@param[in] swcBulk Surface-layer SWC [cm]
@param[in] swcBulk_sat Saturated surface-layer SWC [cm]
@return Broadband bare-soil albedo [-]
 */
double soil_albedo(
    double alpha_soil_dry,
    double alpha_soil_sat,
    double c,
    double swcBulk,
    double swcBulk_sat
) {
    double S = GT(swcBulk_sat, 0.) ? fmin(1., swcBulk / swcBulk_sat) : 0.;
    double alpha_soil =
        alpha_soil_sat + (alpha_soil_dry - alpha_soil_sat) * exp(-c * S);
    return fmax(alpha_soil_sat, fmin(alpha_soil_dry, alpha_soil));
}

/**
@brief Vegetated surface albedo varying with LAI.

Vegetation albedo is a weighted combination of leaf albedo and soil albedo
(Houldcroft et al. 2009 @cite houldcroft2009JH), where the fractional weight of
leaf albedo increases with leaf area index (LAI) according to Beer's law for
radiative transfer in plant canopies (Ross 1981 @cite ross1981).

\f[
    \alpha_\text{veg}(LAI) = \alpha_\text{leaf} \cdot f_\text{radiative}
        + \alpha_\text{soil} \cdot (1 - f_\text{radiative})
\f]

where
\f[
    f_\text{radiative} = 1 - \exp(-k \cdot LAI)
\f]

Edge cases:
    - At `LAI = 0`: `alpha_veg = alpha_soil` (bare ground dominates).
    - At `LAI -> infinity`: `alpha_veg = alpha_leaf` (full canopy dominates).

@param alpha_leaf PFT leaf albedo at full canopy closure [-]
@param alpha_soil Local soil albedo [-]
@param k_ext Canopy extinction coefficient [-];
    default 0.5 for spherical leaf angle distribution
    (Ross 1981 @cite ross1981; Houldcroft et al. 2009 @cite houldcroft2009JH)
@param LAI Leaf area index [m2 m-2]
@return Vegetated surface albedo for a vegetation type [-]
*/
double vegetated_albedo(
    double alpha_leaf, double alpha_soil, double k_ext, double LAI
) {
    double fRadiative = 1. - exp(-k_ext * LAI);
    return alpha_leaf * fRadiative + alpha_soil * (1. - fRadiative);
}

/**
@brief Effective roughness length of a vegetation type

The effective roughness length of the vegetation type is a weighted
combination of canopy roughness and bare ground roughness.
Canopy roughness length is estimated as 10% of vegetation height.
The fractional weight of canopy roughness increases with leaf area index (LAI)
and saturates at LAI = 2 based on Zeng & Wang (2007) @cite zeng2007JH.

@param height Vegetation height [m]
@param LAI Leaf area index [m2 leaf / m2 ground]
@param z_0g Bare ground roughness length [m], default = 0.01 m
@return (Natural) logarithm of vegetation roughness length [m]
*/
double roughness_length_pft(double height, double LAI, double z_0g) {
    /* canopy roughness length [m] */
    double z0c = fmax(0.1 * height, z_0g);
    /* Fractional vegetation weight: beta = 1, LAI_crit = 2 */
    double V = (1. - exp(-fmin(LAI, 2.))) / (1. - exp(-2.));

    return V * log(z0c) + (1. - V) * log(z_0g);
}

/** Cover-weighted effective roughness length

The effective roughness length of a composite vegetation is a cover-weighted
combination of effective roughness length of each vegetationt type and
bare ground based on Zeng & Wang (2007) @cite zeng2007JH.

@param[in] sw Pointer to SW_RUN struct (all inputs read-only here)
@param[in] doy Day of year (base1) [1-366]
@return Effective roughness length of the vegetation canopy [m]
*/
double roughness_length_vegetation(SW_RUN *sw, TimeInt doy) {
    unsigned int k;
    double log_z0v = 0.; /* vegetation roughness length [m] */

    ForEachVegType(k) {
        log_z0v +=
            roughness_length_pft(
                sw->VegProdSim.veg.veg_height_daily[k][doy] / 100., /* m */
                sw->VegProdSim.veg.bLAI_total_daily[k][doy], /* compound LAI */
                sw->SiteIn->z_0g
            ) *
            sw->RunIn.VegProdRunIn.veg.cov[k].fCover;
    }

    log_z0v += log(sw->SiteIn->z_0g) * sw->RunIn.VegProdRunIn.bare_cov.fCover;

    return exp(log_z0v);
}

/**
@brief Calculate fixed surface albedo

This was the method for calculating surface albedo before v8.4.0.

@param[in] sw Pointer to SW_RUN struct (all inputs read-only here)
@return Cover-weighted surface albedo [-]
*/
double surface_albedo_fixed(SW_RUN *sw) {
    unsigned int k;
    double alpha_veg = 0.;

    ForEachVegType(k) {
        alpha_veg += sw->VegProdIn->veg.cov[k].albedo *
                     sw->RunIn.VegProdRunIn.veg.cov[k].fCover;
    }

    double f_bare = sw->RunIn.VegProdRunIn.bare_cov.fCover;
    double alpha_soil = sw->VegProdIn->bare_cov.albedo;
    double alpha_land = alpha_veg + f_bare * alpha_soil;
    return fmax(0., fmin(1., alpha_land));
}

/**
@brief Surface albedo with dynamic snow, soil and vegetation components

Surface albedo is a composite of dynamic components with
    - land cover type specific snow cover fraction based on
      Niu & Yang (2007) @cite niu2007JGRA,
    - age- and temperature-dependent snow albedo based on
      Livneh et al. (2010) @cite livneh2010JH,
    - soil albedo with moisture-dependent darkening based on
      Lobell & Asner (2002) @cite lobell2002SSSAJ, and
    - vegetated surface albedo with canopy attenuation based on
      Houldcroft et al. (2009) @cite houldcroft2009JH.

\f[
    \alpha_{surface} = f_{snow} \cdot \alpha_{snow}(age, T)
                      + \sum_{k=1}^{NVEGTYPES} \left[(1 - f_{snow,k})
                        \cdot f_{veg,k} \cdot \alpha_{veg,k}\right]
                      + (1 - f_{snow,bare}) \cdot f_{bare} \cdot \alpha_{bare}
\f]

where
    - \f$f_{snow}\f$ is the fractional snow cover of the land surface.
        It is the sum of the snow cover fractions of each land cover type
        weighted by their cover fraction.
        The snow cover fraction is estimated using the method of
        Niu & Yang (2007) @cite niu2007JGRA from snow depth, snow density and
        the roughness length of each land cover type.
        The roughness length is estimated with the method of
        Zeng & Wang (2007) @cite zeng2007JH from vegetation height,
        leaf area index and bare ground roughness length.
    - \f$\alpha_{snow}(age, T)\f$ is the age- and temperature-dependent snow
        albedo based on Livneh et al. (2010) @cite livneh2010JH.
    - \f$f_{veg,k}\f$ and \f$\alpha_{veg,k}\f$ are the cover fraction and
        albedo of vegetation type k, respectively. Vegetation albedo is a
        weighted combination of leaf albedo and soil albedo, where the
        fractional weight of leaf albedo increases with LAI
        (Houldcroft et al. 2009 @cite houldcroft2009JH).
    - \f$f_{bare}\f$ and \f$\alpha_{bare}\f$ are the cover fraction and
        albedo of bare ground, respectively. The soil albedo is estimated with
        moisture-dependent darkening based on
        Lobell & Asner (2002) @cite lobell2002SSSAJ.

@param[in] sw Pointer to SW_RUN struct (all inputs read-only here)
@param[in] doy Day of year (base1) [1-366]
@return Composite surface albedo [-]
 */
double surface_albedo_dynamic(SW_RUN *sw, TimeInt doy) {
    unsigned int k;
    double z0v = 0.; /* vegetation roughness length [m] */
    double f_snowTotal = 0.;
    double f_snow[NVEGTYPES + 1] = {0.};
    double f_landSnowFree[NVEGTYPES + 1] = {0.};
    double alpha_land[NVEGTYPES + 1] = {0.};

    /* Snow cover proportion of land cover types */
    if (GT(sw->SoilWatSim.snowpack[Yesterday], 0.)) {
        ForEachVegType(k) {
            z0v = roughness_length_pft(
                sw->VegProdSim.veg.veg_height_daily[k][doy] / 100., /* m */
                sw->VegProdSim.veg.bLAI_total_daily[k][doy],
                sw->SiteIn->z_0g
            );
            z0v = exp(z0v);
            f_snow[k] = snow_cover_fraction(
                sw->SoilWatSim.snowpack[Yesterday],
                sw->RunIn.SkyRunIn.snow_density_daily[doy],
                z0v,
                sw->SiteIn->snowFractionalCoverMeltingFactor
            );
            f_snowTotal += f_snow[k] * sw->RunIn.VegProdRunIn.veg.cov[k].fCover;
        }

        f_snow[NVEGTYPES] = snow_cover_fraction(
            sw->SoilWatSim.snowpack[Yesterday],
            sw->RunIn.SkyRunIn.snow_density_daily[doy],
            sw->SiteIn->z_0g,
            sw->SiteIn->snowFractionalCoverMeltingFactor
        );
        f_snowTotal +=
            f_snow[NVEGTYPES] * sw->RunIn.VegProdRunIn.bare_cov.fCover;
    }

    /* Snow-free cover of land cover types */
    ForEachVegType(k) {
        f_landSnowFree[k] =
            (1. - f_snow[k]) * sw->RunIn.VegProdRunIn.veg.cov[k].fCover;
    }
    f_landSnowFree[NVEGTYPES] =
        (1. - f_snow[NVEGTYPES]) * sw->RunIn.VegProdRunIn.bare_cov.fCover;


    /* Bare soil albedo with moisture-dependent darkening for snow-free areas */
    alpha_land[NVEGTYPES] = soil_albedo(
        sw->RunIn.SiteRunIn.alpha_soil_dry,
        sw->RunIn.SiteRunIn.alpha_soil_sat,
        sw->RunIn.SiteRunIn.paramSoilAlbedoDarkening,
        sw->SoilWatSim.swcBulk[Yesterday][0],
        sw->SiteSim.swcBulk_saturated[0]
    );

    /* Vegetated surface albedo with LAI dependence for snow-free areas */
    ForEachVegType(k) {
        alpha_land[k] = vegetated_albedo(
            sw->VegProdIn->veg.cov[k].albedo,
            alpha_land[NVEGTYPES],
            sw->VegProdIn->veg.kExtVegAlbedo[k],
            sw->VegProdSim.veg.bLAI_total_daily[k][doy]
        );
    }

    /* Snow albedo with age-dependent decay for snow-covered areas */
    double alpha_snow = snow_albedo(
        sw->WeatherSim.snow_age,
        sw->WeatherSim.temp_snow,
        sw->SiteIn->alpha_snow_max
    );

    /* Composite: blend snow and snow-free albedo over land surface types */
    double alpha_surface = f_snowTotal * alpha_snow;
    for (k = 0; k <= NVEGTYPES; k++) {
        alpha_surface += f_landSnowFree[k] * alpha_land[k];
    }

    return fmax(0., fmin(1., alpha_surface));
}

/**
@brief Calculate surface albedo

This function calls specific methods for calculating surface albedo
based on the `method` argument.
    - `albedoFixed`: cover-weighted sum over PFTs and
        bare ground with fixed values (used before v8.4.0)
    - `albedoDynamic1`: dynamic vegetation, soil and snow albedos

@param[in] sw Pointer to SW_RUN struct (all inputs read-only here)
@param[in] doy Day of year (base1) [1-366]
@param[in] method Albedo calculation method
@return Surface albedo [-]
 */
double surface_albedo(SW_RUN *sw, TimeInt doy, unsigned int method) {
    switch (method) {
    case albedoFixed:
        return surface_albedo_fixed(sw);
    case albedoDynamic1:
        return surface_albedo_dynamic(sw, doy);
    default:
        return SW_MISSING;
    }
}
