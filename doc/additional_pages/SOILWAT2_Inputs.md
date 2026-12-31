# SOILWAT2 Inputs

[SOILWAT2]: https://github.com/DrylandEcology/SOILWAT2

Note: this document is best viewed as part of the doxygen-built documentation
(there may be text artifacts if viewed as standalone-markdown).

<br>

### Example
  * The source code contains a complete example simulation project in
    `tests/example/`
  * Modify inputs as desired and run a simulation, e.g.,
```{.sh}
    make bin_run
```
    or, equivalently,
```{.sh}
    make all
    bin/SOILWAT2 -d ./tests/example -f files.in
```


  * The inputs comprise the main file \ref filesin and the contents of the
    `Input/` folder and `Input_nc/` if in nc-based mode.
    Inputs are explained in detail \ref explain_inputs "below";
    see also \ref weather_inputs "weather inputs".
  * Warning and error messages, if any, are written to logfiles at `logs/`
    (file name and path is controlled by input from \ref filesin).
  * The outputs are written to the folder `Output/`
    (folder name is controlled by input from \ref outsetupin).
    Outputs are explained in detail
    [here](doc/additional_pages/SOILWAT2_Outputs.md).


<hr>
\section general_input_principles General input information

### Spatial configurations between simulation domain and nc-based input domain

#### Supported spatial combinations

| Simulation domain: type | Simulation domain: CRS | Input domain: type | Input domain: CRS |
|------------------------:|-----------------------:|-------------------:|------------------:|
|                    site |             geographic |               site |        geographic |
|                    site |             geographic |            gridded |        geographic |
|                    site |              projected |               site |         projected |
|                    site |              projected |            gridded |         projected |
|                 gridded |             geographic |            gridded |        geographic |
|                 gridded |              projected |            gridded |         projected |
|                    site |           projected`1` |               site |        geographic |
|                    site |           projected`1` |            gridded |        geographic |
|                 gridded |           projected`1` |            gridded |        geographic |

`1`, Possible if the simulation domain provides a secondary geographic CRS
in addition to the primary projected CRS (see \ref desc_nc).


#### Unsupported spatial combinations

The following combinations will fail.

| Simulation domain: type | Simulation domain: CRS | Input domain: type | Input domain: CRS |
|------------------------:|-----------------------:|-------------------:|------------------:|
|                    site |             geographic |               site |         projected |
|                    site |             geographic |            gridded |         projected |
|                 gridded |             geographic |               site |        geographic |
|                 gridded |             geographic |               site |         projected |
|                 gridded |              projected |               site |        geographic |
|                 gridded |              projected |               site |         projected |
|                 gridded |             geographic |            gridded |         projected |


<br>

### Grid mappings of nc-based simulation domains

Grid mappings are identified by the `"CF"` attribute `grid_mapping_name`
(see [Appendix F](https://cfconventions.org/Data/cf-conventions/cf-conventions-1.13/cf-conventions.html#appendix-grid-mappings)
of the `"CF"` convention;
inputs `geo_grid_mapping_name` and `proj_grid_mapping_name`, see \ref desc_nc).
SOILWAT2 does not transform coordinates between coordinate reference systems;
it compares the attributes of a grid mapping among files and
copies them to the files that it creates.

The primary coordinate variables of a gridded domain (`lat` and `lon`,
if the primary CRS is geographic; `y` and `x`, if it is projected)
must be one-dimensional and use two different dimensions;
two-dimensional `lat` and `lon` are accepted only as auxiliary coordinates
of a projected domain. Curvilinear grids, i.e., grids with only
two-dimensional coordinate variables, are not supported.

#### Supported grid mappings

| CRS        | Grid mapping                   | Standard parallels (`proj_standard_parallel`) | Notes |
|-----------:|:-------------------------------|:----------------------------------------------|:------|
| geographic | latitude_longitude             | not applicable                                |       |
|  projected | albers_conical_equal_area      | one or two, required                          |       |
|  projected | lambert_conformal_conic        | one or two, required                          |       |
|  projected | lambert_cylindrical_equal_area | one                                           | `1`   |
|  projected | transverse_mercator            | none                                          | `2`   |

`1`, The domain file must also contain the attribute
`latitude_of_projection_origin` (0) even though `"CF"` does not define it for
this grid mapping. The alternative `scale_factor_at_projection_origin`
(deprecated by `"CF"`) is neither compared nor copied.

`2`, This includes UTM. The attribute `scale_factor_at_central_meridian` is
neither compared nor copied; the complete definition is
available only from `crs_wkt`.

If the primary CRS is projected, then the CRS variable of the domain file must
contain all of the following attributes, even though some of them are optional
(e.g., `false_easting`) or not defined (`datum`, `units`) by `"CF"`:
`long_name`, `grid_mapping_name`, `crs_wkt`, `datum`, `units`,
`longitude_of_central_meridian`, `latitude_of_projection_origin`,
`false_easting`, `false_northing`, `longitude_of_prime_meridian`,
`semi_major_axis`, and `inverse_flattening`.

#### Examples of unsupported grid mappings

The following grid mappings are defined by attributes that SOILWAT2 does not
represent.

| Grid mapping                 | Attributes that are not represented (examples)                                     |
|:-----------------------------|:-----------------------------------------------------------------------------------|
| azimuthal_equidistant        | `longitude_of_projection_origin`                                                   |
| geostationary                | `longitude_of_projection_origin`, `perspective_point_height`                       |
| lambert_azimuthal_equal_area | `longitude_of_projection_origin`                                                   |
| mercator                     | `longitude_of_projection_origin`                                                   |
| oblique_mercator             | `azimuth_of_central_line`, `longitude_of_projection_origin`                        |
| orthographic                 | `longitude_of_projection_origin`                                                   |
| polar_stereographic          | `longitude_of_projection_origin` or `straight_vertical_longitude_from_pole`        |
| rotated_latitude_longitude   | `grid_north_pole_latitude`, `grid_north_pole_longitude`                            |
| sinusoidal                   | `longitude_of_projection_origin`                                                   |
| stereographic                | `longitude_of_projection_origin`, `scale_factor_at_projection_origin`              |
| vertical_perspective         | `longitude_of_projection_origin`, `perspective_point_height`                       |


<br>

### Supported calendars for input datasets

nc-based SOILWAT2 accepts a range of calendars for inputs;
however, they all are interpreted through the lense of a standard calendar
which is the only calendar currently implemented for simulations and outputs.

Supported calendars
  * standard, gregorian, proleptic_gregorian
  * no_leap
    * Accepted synonyms: noleap, 365day, 365_day
    * There are no leap days and every year has 365 days.
    * SOILWAT2 interprets inputs for days 60 and 365 during a year
      that has a leap day in the standard calendar (e.g., 1980)
      as February 29 and December 30;
      thus, there are no inputs to SOILWAT2's December 31 in leap years.
  * all_leap
    * Accepted synonyms: allleap, 366day, 366_day
    * Every year has a leap day (Feb-29) for a total of 366 days.
    * SOILWAT2 ignores inputs for day 366 during years that have no leap day
      in the standard calendar (e.g., 1981).

There are additional calendars accepted by the `"CF"` convention which are
not supported as SOILWAT2 inputs including 360_day, 360day, julian.


<br>

### Missing data

txt-based SOILWAT2 uses the value `999` to represent missing data
(see \ref SW_MISSING).

nc-based SOILWAT2 recognizes the approaches documented by the `"CF"` convention
to identify missing data and valid data ranges.
Each variable may use different value(s) to represent missing data.
The following variable attributes are recognized:
  * `_FillValue` (with netCDF library defaults)
  * `missing_value`
  * `valid_min` and `valid_max`, or `valid_range`


<hr>
\section input_checks Input checks and preparation of nc-based runs

SOILWAT2 checks inputs at two stages:
  * setup: once for the simulation domain, before any simulation unit
    (site or grid cell) is set up;
  * simulation: for each simulation unit, while it is set up and,
    for daily weather, for each simulated year.

An error during setup stops the program.
An error for one simulation unit fails only that unit: the error is written
to the logfile and, in nc-based mode, the unit is marked as failed
(value `-1`) in the progress file; the other units continue.

### Option `-p`: prepare files without simulating

`SOILWAT2 -p` runs the setup and then stops with the message
"completed simulation preparations." It creates (if missing)
  * the domain template and the progress file,
  * the index files,
  * the output netCDF files, and
  * the netCDF cache file.

Option `-p` applies only to nc-based runs (nc and mpi mode).
In txt mode, `-p` is accepted but has no effect: the simulations run.

Output files are created once and reused by later runs.
The chunking of their variables depends on how the run that created them
divides the domain:
  * nc mode: the spatial chunk size is about the square root of the number of
    sites (or of the size of each grid axis);
  * mpi mode: the spatial chunk size is the extent of the subdomain of each
    process, i.e., it depends on the number of processes;
  * both modes: the temporal chunk size is derived from the available memory
    (`AvailableMem` in `Input_nc/system.in`) and the size of the domain.

Prepare the output files with the same mode, number of processes,
and `AvailableMem` as the production run; otherwise, the production run
may write into chunks that do not match. This does not affect output values but
may slow down the output. A run warns (once, in the log file) if existing
output files that it continues to write
  * have temporal chunks with more time steps than the run can write at once, or
  * have spatial chunks that differ from the subdomains of the processes
    (mpi mode only).

### Checks that occur during setup (included in a `-p` run)

  * Text inputs: \ref filesin and all text-based input files are read;
    reading checks their format and, for many values, their ranges.
  * nc-based configuration: \ref SW2_netCDF_input_variables and
    \ref SW2_netCDF_output_variables are read; units of input variables are
    checked for convertibility to SOILWAT2 units.
  * Domain: the domain file is checked against the domain inputs
    (\ref domainin), e.g., dimensions and coordinates.
  * Soil inputs: the soil variables required by the selected methods
    (e.g., estimation of SWRC parameters by a pedotransfer function versus
    SWRC parameters as inputs) are enabled.
  * Input files: each enabled netCDF input file is checked against the
    domain or its index file (dimensions, coordinates);
    temporal indices of weather input files are determined.
  * Memory: the minimum memory required by a simulation unit is checked
    against the available memory.

These checks concern the structure of the inputs (configuration, files,
dimensions, coordinates, units). They do not concern the values of
inputs that vary among simulation units.

### Checks that occur only during simulations (not included in a `-p` run)

  * Output units: units of output variables are checked for
    convertibility.
  * Values of nc-based inputs (spatial, topographic, climate, site,
    vegetation, and soil inputs) are read for each simulation unit
    when the simulation set starts.
  * Each simulation unit is set up; this checks, e.g.,
    - mean monthly climate (sky) inputs,
    - site parameters and the number of soil layers,
    - compatibility of the selected SWRC and pedotransfer function,
    - SWRC parameters of the organic soil components,
    - soil properties of each soil layer, and
    - the soil temperature profile.
  * Vegetation inputs are checked when the vegetation of a simulation unit
    is calculated at the start of the simulation.
  * Daily weather is read in blocks of years; the weather of a year is
    checked when that year is simulated (after imputation of missing values
    and after scaling). An invalid value in a later year is detected only
    when the simulation reaches that year.

Consequently, a successful `-p` run shows that domain, configuration,
input files, and input units are consistent; it does not show that the
values of the inputs of each simulation unit are valid.
Option `-s <number>` runs the full setup and the given number of days for all
simulation units; it therefore checks the inputs of each simulation unit,
but daily weather only for the simulated period.


<hr>
\section weather_inputs Weather inputs

### Activation and sources of weather inputs

Daily weather:
  * txt-based: the flags for daily weather inputs in \ref weathsetupin
    activate variables, which are read from text files `weath.YYYY`
    (path prefix in \ref filesin).
  * nc-based: if at least one variable (other than `indexSpatial`) of the
    input group `inWeather` is enabled ("Do nc-input?" is `1`) in
    \ref SW2_netCDF_input_variables, then all daily weather is read from
    netCDF files; the enabled `inWeather` variables determine the daily
    weather inputs and the flags for daily weather inputs in
    \ref weathsetupin are ignored.
    Otherwise, daily weather is read from text files as for txt-based runs.

Mean monthly climate (cloud cover, wind speed, relative humidity, and
downward surface shortwave radiation):
  * The flags for mean monthly inputs in \ref weathsetupin
    activate the use of mean monthly values (for all modes).
  * Values are read from \ref climatein (txt-based) or,
    for each variable of the input group `inClimate` that is enabled in
    \ref SW2_netCDF_input_variables, from netCDF files (nc-based).
  * All rows of \ref climatein are required, but values of a variable
    are used and validated only if its monthly flag is activated;
    otherwise, they may be `nan`.
    Mean monthly snow density and number of precipitation events per day
    (\ref climatein) are always used.

All other settings in \ref weathsetupin (e.g., weather generator,
fixes to weather inputs, description of shortwave radiation, and scaling
parameters) apply to all modes.

### Daily weather variables

| Variable | SW2 units | SW2 variable | Requirement |
|:---------|:----------|:-------------|:------------|
| Maximum air temperature | C | `temp_max` | required |
| Minimum air temperature | C | `temp_min` | required |
| Precipitation | cm | `ppt` | required |
| Cloud cover | % | `cloudcov` | cloud cover or shortwave radiation |
| Wind speed | m s-1 | `windspeed` | wind speed or its components |
| Eastward and northward wind components | m s-1 | `windspeed_east`, `windspeed_north` | |
| Relative humidity | % | `r_humidity` | one humidity input |
| Maximum and minimum relative humidity | % | `rmax_humidity`, `rmin_humidity` | |
| Specific humidity | g kg-1 | `spec_humidity` | |
| Dew point temperature | C | `temp_dewpoint` | |
| Actual vapor pressure | kPa | `actualVaporPressure` | |
| Downward surface shortwave radiation | see \ref weathsetupin | `shortWaveRad` | cloud cover or shortwave radiation |

  * "SW2 units" are the units used internally by SOILWAT2.
    * txt-based: daily weather inputs must be provided in "SW2 units".
    * nc-based: daily weather inputs may use any units that can be converted
      to "SW2 units" by `udunits2`; the units of an input are specified by
      the column "ncVarUnits" of \ref SW2_netCDF_input_variables
      (which should match the attribute "units" of the netCDF variable);
      if "ncVarUnits" is `NA`, then no conversion is attempted and
      inputs are assumed to be in "SW2 units".
  * "SW2 variable" is the SOILWAT2 internal name of a variable
    (column "SW2 variable" of \ref SW2_netCDF_input_variables).
    * txt-based: the order of daily variables in `weath.YYYY` must match
      the order of the activated flags in \ref weathsetupin
      (variable names are not used).
    * nc-based: the name of the variable in a netCDF input file can differ
      from "SW2 variable"; it is specified by the column "ncVarName"
      of \ref SW2_netCDF_input_variables.

  * Daily mean air temperature is the mean of maximum and minimum
    air temperature.
  * Wind speed is calculated from its eastward and northward components
    if wind speed itself is not an input.
  * Mean monthly cloud cover, wind speed, and relative humidity are
    interpolated to daily values if the corresponding monthly flag in
    \ref weathsetupin is activated; a monthly flag overrides the
    corresponding daily inputs (for humidity: all daily humidity inputs),
    including enabled `inWeather` variables in nc-based runs.
  * Mean monthly downward surface shortwave radiation is used if the
    corresponding monthly flag in \ref weathsetupin is activated
    (see \ref monthly_rsds); it overrides daily shortwave radiation inputs.
  * Daily shortwave radiation overrides mean monthly cloud cover:
    on days with shortwave radiation, cloud cover is estimated from
    radiation (as without cloud cover inputs), so that shortwave and
    net longwave radiation (of potential evapotranspiration) are based on
    the same cloudiness; days without shortwave radiation use
    mean monthly cloud cover; a warning is issued.
    Daily cloud cover inputs are used together with daily shortwave
    radiation (for net longwave and shortwave radiation, respectively).
  * Every simulated day requires values of air temperature, precipitation,
    wind speed, actual vapor pressure (from any humidity input), and
    cloud cover or shortwave radiation (daily or mean monthly).
    Missing values may be imputed (see weather generator in
    \ref weathsetupin).

### Mean monthly shortwave radiation {#monthly_rsds}

Mean monthly downward surface shortwave radiation inputs are used
if the monthly flag in \ref weathsetupin is activated. The input values are
obtained from \ref climatein (txt-based) or via variable `shortWaveRad` from
the input group `inClimate` (nc-based).
Units and definition are described by the same setting of \ref weathsetupin
as for daily inputs (`desc_rsds`):
  * 0: mean daily global horizontal irradiation [MJ m-2 d-1]
  * 1: flux density [W m-2] averaged over 24 hours
  * 2: flux density [W m-2] averaged over the daylight period

Mean monthly inputs are interpreted as
  * options 0 and 1: the monthly sum of irradiation divided by the number
    of days in the month (i.e., the arithmetic mean of daily values);
  * option 2: the monthly sum of irradiation divided by the total daylight
    duration of the month. This is the mean of daily radiation
    (each day as flux density averaged over its daylight period) weighted
    by day length; it differs from the unweighted mean of daily radiation
    if daily radiation changes together with day length within a month
    (mostly at high latitudes). Check the definition of the product in use.

Inputs are not converted to other units, also not in nc-based runs
(column "ncVarUnits" is ignored for `shortWaveRad`).
Check the units of the product in use.

Mean monthly radiation is not interpolated directly. Instead,
  * mean monthly radiation is multiplied by the monthly scaling parameter
    of shortwave radiation,
  * the mean monthly clearness index of each month is calculated as the
    ratio of the monthly sums of global horizontal irradiation
    (from the scaled mean monthly input) and of extraterrestrial horizontal
    irradiation of the site (calculated for the current calendar year),
  * the mean monthly clearness index is linearly interpolated to daily values
    (mean monthly values represent the 15th day of a month), and
  * daily global horizontal irradiation is the product of the daily
    clearness index and daily extraterrestrial horizontal irradiation.

Thus, daily radiation retains the astronomical variation within a month.
Linear interpolation of the clearness index does not exactly preserve
monthly means, e.g., up to about 3% for the example site;
deviations can reach tens of percent in months near polar night
where extraterrestrial irradiation changes steeply within a month
(e.g., about -46% in February at 75 degrees north for a test case),
whereas annual sums are much less affected (e.g., -0.6%).

Limits of the mean monthly clearness index:
  * Months with mean daily extraterrestrial horizontal irradiation below
    1 MJ m-2 d-1 (at latitudes above about 63 degrees, during and near polar
    night): the clearness index is undefined or poorly behaved;
    these months use the clearness index of the nearest month(s) with more
    extraterrestrial irradiation. Their radiation inputs do not affect
    results, but they must be valid (finite and not negative).
  * Mean monthly radiation (after scaling) larger than extraterrestrial
    radiation is an error unless the fix of radiation inputs is requested in
    \ref weathsetupin; the fix resets the clearness index to 1 with a warning.
  * A warning (without modification of the value) is issued if the
    clearness index of a month is larger than the modeled clear-sky
    clearness index for clean and dry air (Allen et al. 2006).
    The modeled clear-sky clearness index is not a physical upper limit:
    it is empirical, underestimates transmissivity at low sun angles,
    and does not account for multiple reflections over snow.
  * The mean monthly clearness index is checked when a simulation run
    is set up (for the calendar of the first simulation year),
    i.e., before the simulation starts; warnings are reported only then
    (and not again when values are re-calculated at changes between
    leap and non-leap years).

Daily radiation is otherwise treated as observed radiation, e.g.,
for the estimation of global irradiation on tilted surfaces and,
if cloud cover is not an input, for the estimation of cloud cover
(which affects net longwave radiation of potential evapotranspiration).
If cloud cover is an input (daily or mean monthly), then cloud cover is used
for longwave radiation and mean monthly radiation for shortwave radiation;
a warning is issued because the two inputs may be inconsistent.

Notes:
  * Tilted surfaces: observed radiation (including mean monthly radiation)
    is separated into direct beam and diffuse radiation with a diffuse
    fraction that increases with decreasing clearness index
    (Allen et al. 2006, eq. 41), whereas radiation estimated from cloud cover
    keeps the diffuse fraction of the clear-sky model. Therefore, switching
    from cloud cover to mean monthly radiation can change radiation on
    tilted surfaces considerably even if global horizontal radiation is
    the same; e.g., for the example site with a 30-degree north-facing slope,
    annual global tilted irradiation increased by about 20% and potential
    evapotranspiration by about 10%, whereas potential evapotranspiration of
    the horizontal site changed by about 0.1%.
    (The example mean monthly radiation inputs approximate the global
    horizontal irradiation that the model estimates from cloud cover;
    thus, these numbers compare two methods to separate and transpose
    radiation, not observed vs. modeled radiation.)
    In addition, the diffuse fraction is a nonlinear function of the
    clearness index; a clearness index that does not vary from day to day
    (as from mean monthly inputs) underestimates direct beam and
    overestimates diffuse radiation compared to daily radiation inputs
    with the same mean (e.g., by about 9% and 15%, respectively, if half of
    the days have a clearness index of 0.75 and the other half of 0.35);
    the bias increases with day-to-day variability of the clearness index
    and vanishes if the daily clearness index is at least 0.42 on all days
    (where eq. 41 is linear).
    Global irradiation on tilted surfaces (and thus potential
    evapotranspiration) is therefore biased, particularly for steep slopes,
    whereas global horizontal irradiation does not depend on the separation
    into direct beam and diffuse radiation.
  * Mean monthly radiation does not represent day-to-day variation of
    radiation, e.g., lower radiation on wet days; this affects, for instance,
    potential evapotranspiration on days with precipitation.

### Humidity

Actual vapor pressure is the humidity variable used by the simulation:
clear-sky solar radiation (via precipitable water) and
potential evapotranspiration (via vapor pressure deficit and
net longwave radiation) are calculated from it.

If more than one daily humidity input is provided, actual vapor pressure
is determined in the following order of precedence, which follows the
decreasing accuracy of the conversion to daily mean actual vapor pressure:
  1. Actual vapor pressure: no conversion.
  2. Dew point temperature:
     \f$e_a = e^{\circ}_w(T_{dew})\f$.
     Exact if vapor pressure is constant throughout the day;
     otherwise, a daily mean dew point slightly underestimates mean vapor
     pressure (typically by < 1 %).
  3. Specific humidity \f$q\f$, together with
     atmospheric pressure \f$p\f$ estimated from site elevation
     (site elevation is required on days when specific humidity is used):
     \f$e_a = q p / (0.622 + 0.378 q)\f$ (\f$q\f$ in kg kg-1).
     Independent of air temperature and nearly linear in \f$q\f$;
     the error is due to deviations of actual atmospheric pressure from
     the elevation-based estimate (e.g., synoptic variations of about
     \f$\pm\f$ 1.5 kPa result in errors of about \f$\pm\f$ 2 % at 1500 m).
  4. Maximum and minimum relative humidity, together with
     maximum and minimum air temperature
     (ASCE 2005 eq. 11 \cite ASCE2005):
     \f$e_a = [e^{\circ}(T_{min}) RH_{max} + e^{\circ}(T_{max}) RH_{min}] / 200\f$.
     Exact if vapor pressure is constant throughout the day and if the
     extremes of relative humidity coincide with those of air temperature;
     errors occur if these assumptions are violated.
  5. Relative humidity, together with daily mean air temperature:
     \f$e_a = e^{\circ}(T_{avg}) RH / 100\f$.
     Biased high even if vapor pressure is constant throughout the day:
     because \f$1 / e^{\circ}(T)\f$ is convex, daily mean relative humidity
     exceeds \f$100 e_a / e^{\circ}(T_{avg})\f$; for example, for a sinusoidal
     daily cycle of air temperature, vapor pressure is overestimated by
     about 3 % for a range of 0 - 10 C, 4 % for -10 - 0 C,
     11 % for 10 - 30 C, and 12 % for 5 - 25 C
     (twice that if daily mean relative humidity is the mean of the values
     at minimum and maximum air temperature).

This ranking agrees with Allen et al. (1998, ch. 3) \cite allen1998,
who recommend dew point temperature and caution against
daily mean relative humidity.
Each humidity input is used only on days when it is not missing;
otherwise, the next available humidity input is used for that day.
Relative humidity inputs are checked only on days when they are used.

Mean monthly relative humidity (if the monthly flag is activated) replaces
all daily humidity inputs and is converted to actual vapor pressure
as daily relative humidity.

Conventions:
  * Saturation vapor pressure \f$e^{\circ}\f$ follows
    Huang (2018) \cite huang2018JAMC;
    \f$e^{\circ}_w\f$ is saturation over liquid water at all temperatures
    (i.e., over supercooled water below 0 C).
  * Daily relative humidity inputs (mean, maximum, minimum) are,
    by default, interpreted as relative to saturation over
    liquid water at all temperatures (WMO convention).
    Some datasets (e.g., some climate model outputs) report relative humidity
    relative to saturation over ice at or below 0 C; such inputs are
    supported by setting the convention of daily relative humidity inputs
    in \ref weathsetupin to 1 (the convention applies to all daily
    relative humidity inputs and to all simulation units).
    Mean monthly relative humidity inputs are always interpreted as relative
    to saturation over liquid water;
    dew point temperature is defined over liquid water.
  * Relative humidity used internally (e.g., for imputation and checks)
    is derived from actual vapor pressure at daily mean air temperature
    relative to saturation over liquid water and limited to 100 %;
    thus, it is consistent with actual vapor pressure, except on days when
    actual vapor pressure exceeds saturation at daily mean air temperature.
    Actual vapor pressure is not limited to saturation at daily mean air
    temperature because daily mean vapor pressure can exceed it
    (e.g., from maximum and minimum relative humidity);
    potential evapotranspiration limits vapor pressure to saturation.
  * Relative humidity inputs > 100 % and relative humidity > 100 % that is
    derived from vapor pressure, dew point, or specific humidity inputs
    (e.g., dew point above daily mean air temperature) cause an error
    unless the fix "Reset percentages" in \ref weathsetupin is activated
    (which limits relative humidity to 100 % and leaves actual vapor pressure
    unchanged). Relative humidity > 100 % that is derived from maximum and
    minimum relative humidity is limited to 100 % without an error.
  * Humidity that cannot be calculated because air temperature is missing
    is calculated after imputation of air temperature (see weather generator
    in \ref weathsetupin); on such days, maximum and minimum relative humidity
    are represented by their mean (less accurate, see above);
    imputed relative humidity is derived from
    (observed or imputed) actual vapor pressure.
  * Potential evapotranspiration uses saturation vapor pressure over ice
    below 0 C (and over liquid water otherwise) and a vapor pressure deficit
    of at least 0.

### Scaling

Monthly scaling parameters in \ref weathsetupin modify daily weather values
for each calendar month (applied after imputation of missing values):
  * Additive: maximum and minimum air temperature, cloud cover,
    relative humidity (limited to 0 - 100 %)
  * Multiplicative: precipitation, wind speed, actual vapor pressure,
    shortwave radiation (the latter three limited to values \f$\geq 0\f$);
    for mean monthly shortwave radiation, the scaling parameter applies to
    the mean monthly input (see section on mean monthly shortwave radiation)

Humidity scaling is applied to actual vapor pressure, and relative humidity
follows (order: temperature, relative humidity, actual vapor pressure):
  * Temperature scaling changes actual vapor pressure in proportion to
    saturation vapor pressure at daily mean air temperature, i.e.,
    relative humidity (and not vapor pressure) is held constant.
    This applies to every humidity input, including vapor pressure,
    dew point, and specific humidity.
  * Relative humidity scaling is additive to relative humidity as calculated
    from actual vapor pressure and limited to 0 - 100 %; supersaturated
    vapor pressure (relative humidity > 100 %) is not increased further
    (i.e., the upper limit is the larger of 100 % and the unscaled value).
  * Actual vapor pressure scaling is multiplicative and is applied
    to the temperature-adjusted actual vapor pressure.
    Thus, if temperature is scaled as well, then actual vapor pressure scaling
    represents the change in relative humidity terms;
    a scaling factor that represents the total change of vapor pressure
    (e.g., a ratio of future to historical vapor pressure) needs to be divided
    by the ratio of saturation vapor pressure
    \f$e^{\circ}_w(T + \Delta T) / e^{\circ}_w(T)\f$
    to avoid double counting the effect of temperature.
  * Since version 8.5.0, all three humidity-related scaling parameters
    affect both potential evapotranspiration and solar radiation
    (previously, temperature scaling did not modify humidity,
    relative humidity scaling affected only potential evapotranspiration, and
    actual vapor pressure scaling affected only solar radiation).



<hr>
\section explain_inputs Input files

SOILWAT2 needs the following input files for a simulation run:
\secreflist
\refitem filesin files.in
\refitem modelrunin modelrun.in
\refitem domainin domain.in
\refitem siteparamin siteparam.in
\refitem soilsin soils.in
\refitem swrcpin swrc_params.in
\refitem weathsetupin weathsetup.in
\refitem mkvprobin mkv_prob.in
\refitem mkvcovarin mkv_covar.in
\refitem climatein climate.in
\refitem vegin veg.in
\refitem estabin estab.in
\refitem carbonin carbon.in
\refitem swcsetupin swcsetup.in
\refitem outsetupin outsetup.in
\endsecreflist

Additional inputs for nc-based runs include:
\secreflist
\refitem desc_nc desc_nc.in
\refitem SW2_netCDF_input_variables SW2_netCDF_input_variables.tsv
\refitem SW2_netCDF_output_variables SW2_netCDF_output_variables.tsv
\endsecreflist

and any identified `"netCDF"` input files.

<br>
<hr>


\section filesin files.in
\verbinclude files.in

Go back to the \ref explain_inputs "list of input files"
<hr>

\section modelrunin modelrun.in
\verbinclude tests/example/Input/modelrun.in

Go back to the \ref explain_inputs "list of input files"
<hr>

\section domainin domain.in
\verbinclude tests/example/Input/domain.in

Go back to the \ref explain_inputs "list of input files"
<hr>

\section siteparamin siteparam.in
\verbinclude tests/example/Input/siteparam.in

Go back to the \ref explain_inputs "list of input files"
<hr>

\section soilsin soils.in
\verbinclude tests/example/Input/soils.in

Go back to the \ref explain_inputs "list of input files"
<hr>

\section swrcpin swrc_params.in
\verbinclude tests/example/Input/swrc_params.in

Go back to the \ref explain_inputs "list of input files"
<hr>

\section weathsetupin weathsetup.in
See also \ref weather_inputs "weather inputs".
\verbinclude tests/example/Input/weathsetup.in

### Weather-generator coefficient files

When the Markov weather generator is enabled, the coefficient-estimation
setting determines whether coefficients are estimated from weather inputs or
read from existing files:

* **Text mode:** With estimation enabled, if both coefficient files exist,
  SOILWAT2 reads them, warns, and skips estimation. If neither exists, it
  estimates the coefficients and creates both files; if only one exists, it
  stops with an error. With estimation disabled, both files must exist.
* **netCDF and MPI modes:** The `inMarkov` coefficient variables in
  `SW2_netCDF_input_variables.tsv` must be enabled or disabled together
  (the spatial index is separate). When enabled:
  * On a new run, estimation requires that no coefficient file exists;
    SOILWAT2 estimates and writes the coefficients. With estimation disabled,
    all coefficient files must exist and are read.
  * On a \ref spinup_restarts "restart", all coefficient files must exist.
    SOILWAT2 reads them, warns, and disables estimation.
  If `inMarkov` is disabled, estimation is not allowed and coefficients are
  read from the text files.

Existing netCDF Markov files must have the global integer attributes
`time_coverage_start` and `time_coverage_end`, matching the requested
estimation start and end years, respectively. A missing or mismatched
attribute is an error.
Missing coefficients read from netCDF or remaining after estimation cause the
affected site to fail.
Estimated coefficients for failed sites are not stored.

Go back to the \ref explain_inputs "list of input files"
<hr>

\section mkvprobin mkv_prob.in
\verbinclude tests/example/Input/mkv_prob.in

Go back to the \ref explain_inputs "list of input files"
<hr>

\section mkvcovarin mkv_covar.in
\verbinclude tests/example/Input/mkv_covar.in

Go back to the \ref explain_inputs "list of input files"
<hr>

\section climatein climate.in
\verbinclude tests/example/Input/climate.in

Go back to the \ref explain_inputs "list of input files"
<hr>

\section vegin veg.in
\verbinclude tests/example/Input/veg.in

Go back to the \ref explain_inputs "list of input files"
<hr>

\section estabin estab.in
\verbinclude tests/example/Input/estab.in
<hr>
Go back to the \ref explain_inputs "list of input files"

\section carbonin carbon.in
\verbinclude tests/example/Input/carbon.in

Go back to the \ref explain_inputs "list of input files"
<hr>

\section swcsetupin swcsetup.in
\verbinclude tests/example/Input/swcsetup.in

Go back to the \ref explain_inputs "list of input files"
<hr>

\section outsetupin outsetup.in
\verbinclude tests/example/Input/outsetup.in

Go back to the \ref explain_inputs "list of input files"
<hr>

Additional inputs for `"nc"`-based runs include:

\section desc_nc desc_nc.in
\verbinclude tests/example/Input_nc/desc_nc.in

Go back to the \ref explain_inputs "list of input files"
<hr>

\section SW2_netCDF_input_variables SW2_netCDF_input_variables.tsv

This input file lists, activates, and describes each input variable
from `"netCDF"` files.

Every cell of an input row must contain a value
(use "NA" to indicate a cell without a value);
however, an entire row may be empty.

`"indexSpatial"` contain spatial lookup indices that translate the spatial
setup (sites/grid cells) of the simulation domain to the spatial setup of the
input `"netCDFs"` if grid mappings are matching.
SOILWAT2 can generate these automatically
if needed and if not provided by the user.

SOILWAT2 matches each site or grid cell of the simulation domain with
  * the input site whose latitude/y and longitude/x are each within
    `SpatialTolerance` (\ref domainin) of those of the domain site
    (site-based inputs);
  * the input grid cell that contains the domain site or grid cell center,
    i.e., the cell with the nearest center (gridded inputs);
    for geographic inputs, distances are those of a local equirectangular
    projection at the latitude of the domain site or grid cell
    (longitude differences wrap at 180 degrees and are scaled by the cosine
    of the latitude); a cell at the edge of the input grid extends half a cell
    (plus half of `SpatialTolerance`) beyond its center; cells of an input
    grid with one row (column) are assumed to extend across the row (column)
    by as many units (degrees) as along it;
  * the cell of a 1x1 input if its center is within `SpatialTolerance`
    of the domain site or grid cell.

SOILWAT2 stops with an error if an active site or grid cell of the
simulation domain has no match, and, when it creates an index file for a
site-based input, if two input sites have latitude/y and longitude/x that are
each within `SpatialTolerance` of each other (ambiguous match).
Masked sites or grid cells (fill value of the variable `"domain"`) are
not matched; their index values are fill values.

SOILWAT2 creates an index file only if it does not exist and
reuses an existing index file in later runs.
Delete index files after changing the simulation domain or
the spatial coordinates of an input file, so that SOILWAT2 recreates them.
SOILWAT2 checks an existing index file before reusing it:
  * The domain coordinates of an index file (a copy of the domain file) must
    not differ from those of the current domain by more than
    `SpatialTolerance`. An index file without domain coordinates
    (e.g., one provided by the user) cannot be checked in this way;
    SOILWAT2 issues a warning.
  * The index variables must be of an integer type and have the dimensions
    of the simulation domain (lengths and order); the values of active sites or
    grid cells must lie within the input (e.g., no fill values); values of
    masked sites or grid cells are not checked.
  * Each index value of an active site or grid cell must point to the input
    site or grid cell that matches the site or grid cell of the simulation
    domain (see above); for an input with 2-D geographic coordinates, the
    check may also accept a neighboring cell of a point near a cell corner.
    A mismatch stops SOILWAT2 with an error, e.g., if SOILWAT2 created the
    index file with an earlier version or for a different domain or input
    file (recognized by the attribute `"comment"` of the index variables;
    delete the index file so that SOILWAT2 recreates it).
    A user-provided index file may map sites or grid cells intentionally in
    a different way (e.g., a coastal site to the nearest land cell); its
    index variables then declare this with the text attribute
    `"custom_mapping"` set to `"yes"`, and a mismatch issues a warning only
    (the index file is used as provided).
    Index values outside the input are always an error.

The two variables `"domain"` and `"progress"` of the `"inDomain"` input group
are always required. The provided information must match corresponding inputs
from "desc_nc.in" (\ref desc_nc).
SOILWAT2 creates the progress file (from the domain file as template) or, if
the progress file exists without the variable (e.g., the progress variable is
located in the domain file), adds the progress variable.

\includedoc doc/additional_pages/Description__SW2_netCDF_input_variables.md

**The file SW2_netCDF_input_variables.tsv:**
\verbinclude tests/example/Input_nc/SW2_netCDF_input_variables.tsv

Go back to the \ref explain_inputs "list of input files"
<hr>

\section SW2_netCDF_output_variables SW2_netCDF_output_variables.tsv

This input file lists, activates, and describes each output variable in nc-mode.

The file names of the output `"netCDF"` follows the pattern
    `outkey_years_timestep.nc`
where
    * `"outkey"` represents the `"SW2 output group"`
    * `"years"` represents calendar year(s), e.g., 1980 or 1980-1990
    * `"timestep"` represents the output time step with possible values of
      day, week, month, season and year

Note that a week can either be defined as a heptad (default) or a pentad.

\includedoc doc/additional_pages/Description__SW2_netCDF_output_variables.md

**The file SW2_netCDF_output_variables.tsv:**
\verbinclude tests/example/Input_nc/SW2_netCDF_output_variables.tsv

Go back to the \ref explain_inputs "list of input files"
<hr>


<hr>
Go back to the [main page](README.md) or
[user guide](doc/additional_pages/A_SOILWAT2_user_guide.md).
