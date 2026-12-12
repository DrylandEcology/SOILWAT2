# NEWS

# SOILWAT2 v8.5.0-devel
* This version produces similar but not identical simulation output
  as previously because of the following changes:
  * Litter interception is now correct also for more than one vegetation type
    with litter
  * Derived metrics `"ddd5C30bar000to100cm"` and `"wdd5C15bar000to100cm"`
    no longer require the absence of a snowpack (#538)
  * Solar radiation is estimated correctly on tilted surfaces also at
    high latitudes and with a low sun (#540)
  * Estimation of potential evaporation is improved for
    relative or specific humidity inputs (#541)
  * Potential evapotranspiration is now zero when Penman's estimate is negative

* The simulation approach is now space-before-time instead of time-before-space
  (#485; @N1ckP3rsl3y).

* An interrupted simulation can now be restarted from a cache-state netCDF.
  The cached state contains intermediate values that are written to disk when
  SOILWAT2 is interrupted or a restart is requested (#502; @N1ckP3rsl3y).
  An interrupt (`SIGINT`, `SIGTERM`, or `SIGUSR1`) takes effect after the
  current day has been simulated, i.e., stopping may take as long as reading
  one year of weather inputs and simulating one day, before output and cache
  are written. With Open MPI, send `SIGUSR1` to `mpirun`, which forwards it
  to all processes; `mpirun` kills the processes on `SIGINT` or `SIGTERM`.
  An interrupt during setup takes effect between the setup steps that create
  files (e.g., between two output files), so that no incomplete file remains.
  netCDF files are created (and the cache file is rewritten) under a temporary
  name and receive their final name only when complete, so that a kill
  (e.g., `SIGKILL`), a crash, or a full disk does not leave an incomplete file.
  A run that stops on an interrupt before the end of the simulation reports
  this and ends with exit status 3 (complete run: 0; error: 1).

* A completed simulation can now be restarted with an extended simulation
  end date. An extension requires that output files have been created such that,
  if strided, they cover the full output stride (and not trimmed to the
  simulated time period as by default), or that, if unstrided, the time
  dimension is unlimited (and not fixed as by default) (#504; @N1ckP3rsl3y).

* New command-line option `-s <number>` simulates the next `<number>` days of
  all simulation units and exits; it replaces the previous option `-s`
  that selected one specific simulation unit (@N1ckP3rsl3y).

* netCDF output variables can now be packed, i.e., stored with
  reduced precision as `"integer"` (32-bit) or `"short"` (16-bit) types
  instead of as `"double"`; packing is determined by user-provided
  `"scale_factor"` and `"add_offset"` (#527; @N1ckP3rsl3y, @dschlaep).

* Output time periods can now be selected individually for each netCDF output
  variable; the program reports an error if a netCDF output variable requests
  a time period that is turned off by `"outsetup.in"` (#530; @N1ckP3rsl3y).

* New time period for seasonal output: March-May, June-August,
  September-November, December-February (#533; @N1ckP3rsl3y, @dschlaep).

* Output weeks are either 7-day cycles (heptads, default) or new 5-day cycles
  (pentads), compile with `CPPFLAGS="-DSW_WEEKDAYS=\'P\'"`
  (#536; @N1ckP3rsl3y, @dschlaep).

* netCDF output files now contain the ACCD-recommended global attribute
  `"time_coverage_resolution"` (ISO 8601 duration of the output period):
  `"P1D"` (daily), `"P5D"` (pentad weeks) or `"P7D"` (heptad weeks),
  `"P1M"` (monthly), `"P3M"` (seasonal), and `"P1Y"` (yearly) (@dschlaep).

* Input and output netCDF files are now opened only while they are needed
  instead of keeping all of them open for the duration of a simulation which
  reduces the number of simultaneously open files
  (addressing #465; @N1ckP3rsl3y).

* Memory used for reading inputs and for writing output is now determined by
  the memory that a user allocates to a process via the new input file
  `"system.in"` (@N1ckP3rsl3y).

* The number of failed simulation units that the program tolerates before
  shutting down early is now a domain-wide threshold expressed as a
  percentage of active simulation units instead of a count of errors within
  a single rank; the threshold is now active in all nc-enabled modes
  (@N1ckP3rsl3y).

* Progress of simulations is now reported to the console as one dot per
  simulated year; warnings and errors of individual simulation units are
  reported after the simulation set completed instead of repeatedly during
  execution; and the final summary log additionally reports the average
  number of warnings per simulation unit (@N1ckP3rsl3y).

* New derived metrics: wet days, dry and wet degree-days on days without
  snowpack, and available soil water within the soil depth ranges
  0-20 cm, 20-60 cm, and 60 cm to the bottom of the soil profile
  (#538; @N1ckP3rsl3y, @dschlaep).

* Documentation now describes the replicability of SOILWAT2 simulations
  (addressing #529; @dschlaep).

* Increased test coverage of SOILWAT2 features and use cases by the
  `"ncTestRuns"` framework, including packed netCDF output, restarts with
  expanded simulation end dates, and simulation domains that are stored
  contiguously or in chunks smaller than the domain (@dschlaep).

* Actual vapor pressure is now the only humidity variable used by the
  simulation (#541; @dschlaep).

* A simulation can now start on any day of the first year
  (and end on any day of the last year, as before); outputs contain only
  complete weeks, months, seasons, and years. Spinup continues through the
  days before `"StartDoy"` of the first year (without output). Missing weather
  of days before `"StartDoy"` that the simulation needs
  (spinup, annual climate predictors) is filled with the same calendar dates of
  a complete year (with a warning) (@dschlaep).

* New option to use mean monthly downward surface shortwave radiation
  instead of daily inputs (#544; @dschlaep).


## Bugfixes
* Removed user-provided constant N_SUID_ASSIGN (#469; @N1ckP3rsl3y).
* Program can now run on multiple nodes and no longer stalls or degrades
  performance (#470; @N1ckP3rsl3y).
* The program no longer crashes, but reports an error, if the `TIMESTEP` line
  of `"outsetup.in"` contains characters other than letters and spaces
  (@N1ckP3rsl3y).
* The error message that reports mismatching dimension sizes of nc-output
  no longer crashes the program (@N1ckP3rsl3y).
* Litter interception is no longer underestimated if more than one vegetation
  type has both cover and litter (@dschlaep).
* Program reports an error if any text output file name(s) is missing within
  `"outsetup.in"` (@N1ckP3rsl3y).
* Inputs for the weather generator (`"mkv_prob.in"` and `"mkv_covar.in"`) are
  now checked for missing, repeated, extra, and out-of-sequence days or weeks
  and for a positive variance of maximum temperature (@dschlaep).
* Solar radiation on tilted surfaces is now correct also at high latitudes
  and with a low sun: sunlit periods are calculated from the exact sunrise and
  sunset hour angles on the slope (Allen et al. 2006 remains available with
  `CPPFLAGS=-Dsun_hourangles_Allen2006`); with observed radiation as input,
  direct beam radiation on the slope no longer exceeds extraterrestrial
  radiation; and radiation is no longer NaN during polar night
  (#540; @dschlaep).
* Daily humidity inputs no longer overestimate vapor pressure if
  estimated from specific humidity and now work correctly if only
  dew point temperature is provided (#541; @dschlaep).
  Specific humidity inputs now use correct internal units also from nc-inputs.
* nc-based inputs no longer use stale mean air temperature values
  (from the previous simulated year) on days with missing
  maximum or minimum air temperature (@dschlaep).
* Estimated potential evaporation coefficients are now correct also
  if a soils is shallower than 15 cm or if the top soil layer is
  impermeable (@N1ckP3rsl3y, @dschlaep).
* Potential evapotranspiration no longer has a minimum value of
  0.01 cm/day; it is zero if Penman's estimate is negative. Previously,
  the minimum value produced sublimation and evaporation on days with little
  or no evaporative demand (@dschlaep).
* A partial last simulation year (`"EndDoy"` before December 31) no longer
  corrupts annual climate predictors where they are used, i.e., vegetation
  estimated from long-term climate and, in a single-year simulation, dynamic
  vegetation and the soil temperature boundary from annual air temperature.
  The predictors are now based on a full calendar year; missing weather after
  the last day is an error (@dschlaep).
* Imputation by `"LOCF"` no longer produces a mean air temperature of about
  500 C if the preceding day lacks maximum or minimum air temperature (e.g.,
  on the first day of weather inputs); such a day remains missing and stops
  the simulation with an error when it is simulated or needed by annual
  climate predictors after `"EndDoy"` (days before `"StartDoy"` may be
  filled instead, see above) (@dschlaep).
* Vegetation estimated from long-term climate (`"veg_method"` 1) now stops
  with an error if weather of a day is missing after imputation (e.g., with
  historical weather only); previously, missing values (999) entered the
  climate normals (@dschlaep).
* Spatial index files now match each site or grid cell of the simulation
  domain with the correct input site or grid cell; they also need now much less
  memory and time (#545; @dschlaep).
* Time values of strided nc-output files are now correct also if the file of an
  earlier stride exists already, e.g., if an interrupted setup is resumed.
  Previously, such files started at the time of an earlier stride. The program
  now reports an error if the time axis of an existing nc-output file starts at
  an unexpected time (@dschlaep).
* Output values are no longer written under wrong dates if existing
  nc-output file do not cover the requested time period (@dschlaep).
* Changing `"EndYear"` before a simulation is complete now produces an error
  if output would be split over files with different names (@dschlaep).


## Changes to inputs
* New input file `"system.in"` with the amount of memory (RAM) that is
  allocated to a process in nc-enabled modes.
* New entries in `"files.in"` for the new input file `"system.in"` and
  for the cache-state file.
* New option for time step in `"outsetup.in"`: `"sn"` for seasonal output.
* Input `"MaxSimErrors"` of `"domain.in"`, i.e., the maximum number of
  simulation errors within one rank, is replaced by `"MaxPercSimErrors"`,
  i.e., the maximum percentage of failed simulation units among the active
  simulation units of the domain.
* The nc-input variable `"progress"` is renamed to `"progress_status"`
  (in `"SW2_netCDF_input_variables.tsv"`).
* New columns `"Output type"`, `"Scale factor"`, and `"Add offset"` via
  `"SW2_netCDF_output_variables.tsv"` to request packed values of a
  netCDF output variable.
* New column `"Active output period(s)"` via
  `"SW2_netCDF_output_variables.tsv"` to select the output time periods of
  each netCDF output variable; the selection must be a subset of the
  time steps requested by `"outsetup.in"`.
* New flag in `"weathsetup.in"` for mean monthly shortwave radiation.
* New row in `"climate.in"` with mean monthly downward surface
  shortwave radiation; values are used and validated only if mean monthly
  shortwave radiation is turned on (via `"weathsetup.in"`).
* New nc-input variable `"shortWaveRad"` of the input group `"inClimate"`
  (in `"SW2_netCDF_input_variables.tsv"`).
* New inputs `"trimOutputToSimulationTime"` and
  `"enableExpandedSimulationTime"` via `"desc_nc.in"` to trim output files
  to the simulated time period or to enable an expandable simulation
  end date.
* New input `"isRelHumidInputOverIce"` via `"weathsetup.in"` describes
  the convention of daily relative humidity inputs: relative to saturation over
  liquid water at all temperatures (default) or over ice at or below 0 C.
* If more than one daily humidity input is provided, then vapor pressure is
  determined, in order of precedence, from vapor pressure, dew point,
  specific humidity, max/min relative humidity, and relative humidity;
  each is used on days when it is not missing (see `"SOILWAT2_Inputs.md"`).
* Humidity scaling parameters in `"weathsetup.in"` are now applied to
  actual vapor pressure, scaling of maximum/minimum air temperature now
  affects actual vapor pressure and vapor pressure scaling is applied
  to the temperature-adjusted vapor pressure (see `"SOILWAT2_Inputs.md"`).
* `"SpinupScope"` of `"domain.in"` now counts complete simulation years.
  It is an error if spinup is requested and the scope exceeds the number of
  complete years (e.g., single-year simulation with `"StartDoy"` > 1).
* New column `"ncStrideEnd"` via `"SW2_netCDF_input_variables.tsv"` with the
  last year of a strided weather data set (`NA` if unknown).
* `"veg_method"` 1 of `"veg.in"` (vegetation estimated from long-term climate)
  is currently an error in nc-enabled modes, and any `"veg_method"` other
  than 0 is an error with STEPWAT2.

## Changes to outputs
* nc-output file names for unstrided expandable output (for which the time
  dimension is unlimited) is now `"<key>_<startYear>-Inf_<timestep>.nc"`.
* The variable `"progress"` is now by default named `"progress_status"`
  in `"progress.nc"`.
* The derived metrics `"ddd5C30bar000to100cm"` and `"wdd5C15bar000to100cm"`
  (output group `"DERIVEDSUM"`) no longer require the absence of a snowpack
  but use the same names (cf. v8.2.0 - v8.4.0); previous definitions are now
  named `"ddd5C0SWE30bar000to100cm"` and `"wdd5C0SWE15bar000to100cm"`.
* New derived metrics in output group `"DERIVEDSUM"`:
  `"ddd5C0SWE30bar000to100cm"`, `"wdd5C0SWE15bar000to100cm"`, and
  `"wet15bar000to100cm"`; new in output group `"DERIVEDAVG"`:
  `"swa30bar000to020cm"`, `"swa30bar020to060cm"`, and `"swa30bar060toMAXcm"`.
* Weeks, months, seasons, and years that start before `"StartDoy"` of the
  first year are not output; daily output starts on `"StartDoy"`.
  The time axis of nc-output files starts on January 1 also if `"StartDoy"` > 1
  (time steps before the first output contain fill values).
* Rows of array-based output (e.g., rSOILWAT2) are now aligned to the calendar:
  one row for every day, week, month, season (except December-February of
  the last year), and year of the simulated calendar years, also if
  `"StartDoy"` > 1 or `"EndDoy"` < 365.


# SOILWAT2 v8.4.0
* Simulation output remains the same as the previous version, but
  output of vegetation establishment is now correct. Additionally,
  output of the example differs slightly from previous example output
  because of the following changes to the example inputs:
  updated potential evaporation coefficients; updated rooting profiles.

* Rooting profiles can now be estimated with an equation and parameters
  for each vegetation type; soil impermeability represents (semi-)restrictive
  soil layers that reduce rooting profiles (#459; @dschlaep).

* Potential evaporation coefficients can now be estimated from soil properties
  (#409; @dschlaep).

* The weather generator is now functional for all modes
  (#497, #498; @N1ckP3rsl3y). However, nc-based SOILWAT2 cannot input
  site-based coefficients and is restricted to domain-wide coefficients.

* Error and warning messages now consistently identify program stage,
  simulation unit, and date when the problem occurred; netCDF-related errors
  additionally identify the specific file and/or variable, and the final
  summary log consistently reports the number of simulation units with
  warnings and with errors, even if zero (#509; @dschlaep, @N1ckP3rsl3y).

* Increased test coverage of SOILWAT2 features and use cases by the
  `"ncTestRuns"` framework and the `"allOutputChecks.sh"` script (@dschlaep).

* For netCDF output, relative positions of vertical and time coordinate values
  can now be selected to left, center, or right align within bounds
  (#518; @dschlaep).

* Surface albedo can now be estimated with dynamic snow, soil and
  vegetation components (#522; @dschlaep).


## Bugfixes
* Output of vegetation establishment is no longer reported one output time
  period too early; the bug occurred only for events on the first day of an
  output time period (#494; @N1ckP3rsl3y).

* The mpi-mode of `"ncTestRuns"` now works again also for the reference run
  (#500, @N1ckP3rsl3y).

* Output of nc-based runs no longer produce incorrect values if the last
  simulated year is incomplete (#503; @N1ckP3rsl3y).

* Simulations with nc-based inputs now only require forcing data for the
  simulation time period; in particular, forcing data are no longer needed past
  an early end date until the end of the last calendar year
  (#506; @N1ckP3rsl3y, @dschlaep).

* Weekly, monthly and yearly output are no longer incorrectly impacted
  by a shortened output time window. The functionality of shortened output
  time windows is removed (#185; @dschlaep).

* Several fixes for mpi-mode
  (#512, #513, #515, #516; @N1ckP3rsl3y, @dschlaep)
    * preventing the stalling of the program,
    * avoiding communication errors in specific workload configurations (#512),
    * no longer incorrectly marking sites/gridcells as failed when the program
      is terminated before the entire simulation set completed (#513),
    * correctly reading parameters of soil water release curve
      from nc-inputs for all values of `N_SUID_ASSIGN` (#515),
    * correctly handling daily weather inputs in leap years from nc-inputs
      with `"noleap"` calendars for all values of `N_SUID_ASSIGN` (#516),
    * correctly reading latitude of all grid cells -- including when
      mean monthly windspeed is read from nc-inputs (#516).

* Improve compliance of `"netCDF"` output with `CF` 1.10 (#520; @dschlaep).

* Output of nc-based runs no longer produces an out-of-bounds error if a user
  requests only a subset of the four output time steps
  (daily, weekly, monthly, yearly) (@dschlaep).

* The output directory specified via `"outsetup.in"` is now used correctly
  even if a user does not include a trailing `"/"` (@N1ckP3rsl3y).

* Fixed off-by-one errors in an internal size and a format-specifier mismatch
  used for reading nc-input variables and attributes (@dschlaep).

* Several fixes for spatial index files that are used to map simulation domains
  to nc-inputs (@N1ckP3rsl3y, @dschlaep)
    * construction and querying of KD-trees no longer fail if coordinates
      contain duplicates,
    * index file directories are now created automatically if they do not
      already exist,
    * the simulation domain input file is no longer incorrectly checked
      against itself when determining index file use.

## Changes to inputs
* New input via `"siteparam.in"` to select the input option for potential
  evaporation coefficients: either provided as inputs by `"soils.in"` or
  estimated from soil properties.
* New input via `"siteparam.in"` to select the input option for
  rooting profiles: either provided as inputs by `"soils.in"` or
  estimated with an equation and parameters for a vegetation type.
* New input via `"siteparam.in"` to select the albedo method and values for
  ground surface roughness length, fresh snow albedo,
  soil albedo at zero moisture and at saturation, shape parameter for
  soil albedo darkening with moisture, and shape parameter for the snow
  fractional cover relationship.
* New nc-inputs via `"inSite"` for soil albedo at zero moisture,
  soil albedo at saturation, and a shape parameter for
  soil albedo darkening with moisture.
* New inputs via `"veg.in"` to provide values for the three parameters of the
  rooting profile equation for each vegetation type.
* New inputs via `"veg.in"` for values of the extinction coefficient for
  canopy albedo for each vegetation type.
* `"START"` and `"END"` day of year from `"outsetup.in"` are now ignored.
* New input via `"desc_nc.in"` to select position of vertical and time
  coordinate values relative to bounds.

## Changes to outputs
* All modes (including txt-based) now output values of soil evaporation
  at each soil layer.
* All modes (including nc-based) now output only complete weeks, months, and
  years, i.e., time periods that are not affected by a delayed simulation start
  (after January 1 of the first year) or an early simulation end
  (before December 31 of the last year).
* New variable `"pft_labels"` for `"netCDF"` output now provides vegetation
  type names along the `"pft"` dimension; this replaces the
  variable `"pft"` which previously provided vegetation type names via
  attributes `"flag_meaning"` and `"flag_values"`.
* New output group `"ENERGYAVG"` which currently includes surface albedo.


# SOILWAT2 v8.3.0
* Simulation output remains the same as the previous version.
  However, output of the new plant functional types are renamed and include
  additional variables.

* Parallelization in the `SWMPI` mode of SOILWAT2 now uses a simplified
  internal approach that no longer separates simulation computations from
  input and output processes (#475; @N1ckP3rsl3y).

* Soil temperature at the lower boundary can now be approximated by a
  long-term moving window of mean annual air temperature that is updated yearly
  (#466; @dschlaep, @N1ckP3rsl3y).

* Vegetation (currently, fractional cover of bare ground and vegetation types)
  can now be estimated dynamically from predictors based on soil properties and
  long-term and short-term moving windows of climate conditions that are
  updated yearly (#396; @N1ckP3rsl3y, @dschlaep).

* Vegetation is now represented with six (previously, four) plant functional
  types (#472; @dschlaep).
    * treeNL: needle-leaved trees
    * treeBL: broad-leaved trees
    * shrub: shrubs
    * forbs: forbs
    * grassC3: grasses with a C3 photosynthetic pathway
    * grassC4: grasses with a C4 photosynthetic pathway

* The rooting profiles no longer must start at the surface and may now have
  gaps (@dschlaep).

* The (internal) `addtl_yr` is now removed. It represented an offset between
  values of the calendar years of the simulation period and the calendar years
  used for atmospheric CO2 concentration values. `rSOILWAT2` previously used it
  for an outdated approach to create simulation runs at different time periods.

## Changes to inputs
* New input via `"siteparam.in"` that specifies the method for soil temperature
  at the lower boundary.
* New inputs via `"veg.in"` that specify if vegetation should be estimated
  dynamically and that specify durations of the short-term and long-term moving
  windows (for dynamic vegetation and soil temperature at the lower boundary).
* New input via `"veg.in"` and `"veg*.nc"` to provide parameters for the
  new plant functional types. All inputs are now consistently ordered by
  plant functional type.
* New input via `"soils.in"` and `"soil.nc"` to specify the rooting profiles
  for the new plant functional types. All variables in `"soils.in"` have been
  re-organized.
* New input via `"nc-inputs.tsv"` to describe parameters of the
  new plant functional types.

## Changes to outputs
* Output contains additional variables for the new plant functional types.



# SOILWAT2 v8.2.0
* This version produces similar but not identical simulation output
  as previously because of the following changes:
    * CO2-fertilization effects are now using provided atmospheric CO2 of the
      reference year 1995; previously, 360 ppm was assumed.
    * Transpiration regions are no longer one soil layer too shallow.

* SOILWAT2 gained a third mode `SWMPI` which is parallelized across sites or
  grid cells with a time-before-space scheme using `MPI` (#399; @N1ckP3rsl3y)
  and extends the nc-mode. See the extended documentation for details.
  The mpi-based SOILWAT2 is compiled with
    * `make CPPFLAGS=-DSWMPI`
  The two previous modes continue to be available
    * `make CPPFLAGS=-DSWTXT` (or as previously `make all`) for txt-based
    * `make CPPFLAGS=-DSWNC` for nc-based SOILWAT2.

* Several improvements to the code base including a new organization of
  variables between inputs, simulated values, and outputs.

* Several improvements to the testing infrastructure including automatic
  identification of (common) parallel setups such as availability of `mpicc` for
  compilation and `mpirun` vs. `srun` for execution of mpi-based SOILWAT2.

* Annual time series of atmospheric CO2 concentrations can now be
  combined from multiple data sets, e.g., `"CMIP6_historical|CMIP6_SSP585"`
  (#456; @dschlaep).

* CO2-fertilization is now adjusted for the year when vegetation inputs
  were made (#328; @dschlaep).

* The user can now specify if vegetation biomass inputs reflect
  conditions on the ground (at the specified surface cover) or
  if they represent vegetation as if that plant functional type occurred
  at 100% surface cover (#328; @dschlaep).

* If specific humidity is provided as input instead of relative humidity, then
  relative humidity is now calculated using minimum and maximum temperature
  (instead of mean temperature as previously).

* User-requested corrections are now applied to problematic weather inputs
  (#457; @dschlaep),
    * Swap min/max values if min > max (air temperature, relative humidity).
    * Reset percentages to 100% if they are larger than 100%
      (relative humidity, cloud cover).
    * Reset observed solar radiation to extraterrestrial radiation if
      the observed value is larger than expected.

* Transpiration regions no longer require roots of every plant functional type
  (@dschlaep).

* Solar radiation on tilted surfaces no longer fails if observed radiation
  is zero (#476; @dschlaep).

* Derived metrics including climatic water deficit, dry degree-days,
  wet degree-days, and total profile available soil moisture can now be
  requested as output (#466; @dschlaep).

## Bugfixes
* The KD-tree algorithm is now correctly calculating index positions for
  lookup netCDFs also when the domain is a subset of the inputs (@N1ckP3rsl3y).
* Inputs from netCDFs are now correctly handling missing values and unit
  conversions for soil and vegetation inputs (@dschlaep).
* Transpiration regions are now correctly assigned to soil layers
  (#460; @dschlaep).

## Changes to inputs
* The user provided file names of inputs now represent paths relative to the
  project/execution location, i.e., the directory provided via the `-d` option.
  Previously, they represented paths relative to the directory that
  contains `"files.in"`.
* New input via `"domain.in"` that specifies the maximum number of failed
  sites/grid cells after which a mpi-based SOILWAT2 run terminates early.
* New input via `"veg.in"` to specify the year for which vegetation inputs
  are valid, i.e., the year when CO2-fertilization has no effect on biomass
  and water-use efficiency (default is 1995).
* New input via `"veg.in"` to identify the spatial reference of biomass inputs
  `"isBiomAsIf100Cover"` (default `"true"`).
* `"carbon.in"` now provides annual time series of atmospheric CO2 concentration
  for CMIP5 and CMIP6.
* New inputs via `"weathsetup.in"` to request corrections for problematic
  weather inputs (turned off by default).
* New inputs via `"outsetup.in"` and, for nc-based SOILWAT2, via
  `"SW2_netCDF_input_variables.tsv"` to request derived metrics as output.

## Changes to outputs
* Several derived metrics in output groups `"DERIVEDSUM"` and `"DERIVEDAVG"`.
* Vegetation types now use consistent names (previously, vegetation type names
  different between txt-mode and nc/mpi-mode outputs; @dschlaep).


# SOILWAT2 v8.1.2
* Simulation output of the example remains the same as the previous version;
  however, simulations set cover of at least one plant functional type to zero
  may produce different output, particularly for cooler and wetter sites with
  slightly reduced evaporation and slightly increased soil moisture.

* Bugfix such that zero cover of one plant functional no longer directly affects
  evaporation of intercepted water by other plant functional types or
  evaporation from open surface water (#471; @dschlaep).


# SOILWAT2 v8.1.1
* Simulation output remains the same as the previous version.

* Soil water retention curve parameters that are non-finite now throw an error.

* Fix scaling of daily meteorological variables (#454).

* Warning and error messages are now, by default, written to logs/logfile.log

* nc-based SOILWAT2 can now use a `"netCDF"` file to provide inputs for
  constant soil temperature at depth `"Tsoil_constant"`
  (which now can vary across the simulation domain).
  The new example input is `"inSite/tas-clim.nc"` reproducing the
  corresponding value from text-based `"siteparam.in"`.


# SOILWAT2 v8.1.0
* This version produces similar but not identical simulation output
  as previously because of the following changes:
    * Small deviations arise from replacing all remaining variables of
      type float with type double (see commit 62237ae on 2024-July-30).
    * Saturated percolation is now limited which leads to different outcomes
      during periods of high infiltration (e.g., snowmelt) and during conditions
      of low hydraulic conductivity (e.g., frozen soils, sapric organic matter).
    * Depth of snowpack is now consistent with snowpack water content.
    * Surface temperature extremes are now less sensitive to high biomass, and
      average surface temperature is now more consistent with daily extremes.

* The two modes of SOILWAT2 can now be compiled with the following flags:
    * `make CPPFLAGS=-DSWTXT` (or as previously `make all`) for txt-based
    * `make CPPFLAGS=-DSWNC` for nc-based SOILWAT2.

* SOILWAT2 now ends gracefully with termination (SIGTERM) and
  interrupt (SIGINT, commonly CTRL+C on the keyboard) signals.

* nc-based SOILWAT2 can now use a large variety of `"netCDF"` data sources
  as inputs (#389; @N1ckP3rsl3y, @dschlaep).
  The user identifies in `"SW2_netCDF_input_variables.tsv"` which
  input variables are provided by `"netCDF"`
  (and vary among simulation runs, i.e., sites or grid cells);
  remaining inputs are obtained from the same text files as in txt-based mode
  (and are constant among simulation runs).

* `"ncTestRuns"` provide a new framework that comprehensively tests
  nc-based SOILWAT2 via the script `"tools/check_ncTestRuns.sh"` by
  creating, executing, and checking more than 40 test runs.
    * Comprehensive set of spatial configurations of simulation domains and
      input netCDFs (see `"tests/ncTestRuns/data-raw/metadata_testRuns.csv"`)
    * Runs with daily inputs from external data sources
      including `"Daymet"`, `"gridMET"`, and `"MACAv2METDATA"` (if available)
    * One site/grid cell in the simulation domain is set up to correspond
      to the reference run (which, by default, is equivalent to
      `"tests/example"` in txt-based mode); output at that site/grid cell is
      compared against the reference output

* Tests now require `c++17` and utilize `googletest` `v1.15.2` (issue #427).

* SOILWAT2 can now represent the influence of soil organic matter on the
  soil water retention curve and the saturated hydraulic conductivity
  parameter (#397; @dschlaep). The implemented approach first determines
  organic matter properties for the soil layers assuming fibric peat
  characteristics at the soil surface and characteristics of sapric peat
  at a user-specified depth. Then, bulk soil parameters of the soil water
  retention curve are estimated as linear combinations of properties for
  the mineral soil component and of properties for the organic matter soil
  component using the proportion of organic matter in the bulk soil as weights.
  The bulk soil saturated hydraulic conductivity parameter accounts for
  flow pathways through organic matter above a threshold and assumes
  conductivities through mineral and organic components in series outside of
  those pathways.

* Saturated percolation is now limited. The upper bound is a function based on
  the saturated hydraulic conductivity parameter
  (which includes effects of organic matter), frozen soils, and a
  user-specified `"permeability"` factor.

* Fix the calculation of depth of snowpack (#441; @dschlaep).
  Depth of snowpack is now calculated after sublimation occurred and
  is based on snowpack density that now is always larger than 0; this now makes
  depth of snowpack and snowpack water content consistent.

* Fix the estimation of surface temperature (#440; @dschlaep).
  Biomass effects are now capped at a value at which
  cooling and heating effects on minimum and maximum surface temperature
  result, across average conditions, in no change for mean surface temperature.
  Effects of maximum air temperature on maximum surface temperature are limited
  to air temperatures above freezing.
  Minimum and maximum surface temperature are now set to their average
  (with a warning) if the initial estimate of minimum surface temperature is
  larger than the initial estimate of maximum surface temperature.
  Average surface temperature is now (by default) estimated from minimum and
  maximum surface temperature (instead of independently as previously), but
  the old method can be selected.

## Changes to inputs
* New input via `"siteparam.in"` to specify the depth at which characteristics
  of organic matter have completely switched from fibric to sapric peat
  (default is 50 cm).
* New input via `"siteparam.in"` to select the method for estimating
  surface temperature (with a new default).
* New input via `"soils.in"` to provide the proportion of soil organic matter
  to bulk soil by weight for each soil layer.
* New input via `"swrc_params*.in"` to provide parameter values of the
  soil water retention curve representing fibric and sapric peat.
  Note: Some parameter values for the `"FXW"` SWRC are missing.
* `"climate.in"`: new snow density values for July, August and September
  estimated with linear interpolation from June and October values.
* New command line option `"-p"` to prepare the domain/progress,
  index, and output files; with this flag, no simulations will be run.

## Changes to inputs for nc-based SOILWAT2
* New tab-separated value `"tsv"` input file `"SW2_netCDF_input_variables.tsv"`
  that lists, activates, and describes each input from `"netCDF"` files.
  This file replaces `"files_nc.in"`.
* `"desc_nc.in"` provides new inputs for the names of
  geographic and projected `"CRS"` variables as well as names for the spatial
  coordinate axes and variables.
* New example inputs as `"netCDF"` files that exactly txt-based inputs
    * `"inClimate/monthlyClimate.nc"` corresponding to `"climate.in"`
    * `"inSoil/soil.nc"` and `"inSoil/swrcp.nc"`
      corresponding to `"soils.in"` and `"swrc_params.in"`
    * `"inTopo/topo.nc"` corresponding to `"modelrun.in"`
    * `"inVeg/veg2.nc"` and `"inVeg/vegPFT.nc"`
      corresponding to `"veg.in"`
    * `"inWeather/weather.nc"` corresponding to `"data_weather/weath.*"`


# SOILWAT2 v8.0.1
* Simulation output remains the same as the previous version unless
  relative humidity is calculated from vapor pressure or specific humidity.

* Fix the calculation of relative humidity (#435; @dschlaep).
  Previously, relative humidity was incorrectly calculated if based on
  vapor pressure or specific humidity.
  The calculation of relative humidity from specific humidity now
  also uses elevation (to estimate air pressure).

* Fix the count of days on which a missing weather value was replaced by a
  non-missing value from the preceding day for the method `"LOCF"`
  (last observation carried forward; #437; @dschlaep). Previously, any day
  with a missing weather value was counted.

## Changes to inputs
* Units of specific humidity inputs changed from `"%"` to `"g kg-1"`.


# SOILWAT2 v8.0.0
* Simulation output remains the same as the previous version.
  However, output of establishment/recruitment for two species is now
  generated by default by the example simulation run.

* SOILWAT2 can now be compiled in one of two modes: `"nc"` and `"text"`
  (#361, #362, #363; @N1ckP3rsl3y, @dschlaep):
    * `"nc"`-based SOILWAT2: output files are produced in `"netCDF"` format;
      input files in `"netCDF"` format are currently limited to the `"domain"`.
      This mode is compiled if the new preprocessor definition `"SWNETCDF"`
      and the `"netCDF-c"` library are available,
      e.g., `make CPPFLAGS=-DSWNETCDF all`
    * `"text"`-based SOILWAT2 (as previously): output files are plain text
      that are formatted as comma-separated values `"csv"`;
      input files are plain text.

* SOILWAT2 now represents a simulation `"domain"`, i.e.,
  a set of (independent) simulation units/runs (#360; @N1ckP3rsl3y, @dschlaep).
  A `"domain"` is defined by either a set of `"sites"` or by a `"xy"`-grid.
  The current simulation set consists of simulation units within a `"domain"`
  that have not yet been simulated.
  Simulation units are identified via `"suid"` (simulation unit identifier).
    * Input text files are read once and now populate a `"template"`
      that is used for each simulation unit.
    * New `SW_CTL_RunSimSet()` loops over the simulation set or
      runs one user specified simulation unit.
      It writes warning and error messages from all simulation units to the
      `logfile` but does not exit if a simulation unit fails
      (`main()` will exit with an error if it fails or
      if every simulation unit produced an error).
    * New `SW_CTL_run_sw()` takes a deep copy of the `"template"` as basis
      for each simulation unit.
    * For `"netCDF"`-based SOILWAT2, information about the `"domain"`
      (i.e., simulation units and their geographic locations) is obtained from
      `"domain.nc"` (#361; @N1ckP3rsl3y, @dschlaep).
    * For `"nc"`-based SOILWAT2, simulation progress (success/failure) is
      tracked by `"progress.nc"` (#387; @N1ckP3rsl3y, @dschlaep);
      progress tracking makes re-starts after partial completion of the
      simulation set by an earlier execution possible.

* SOILWAT2 can now be compiled with `"udunits2"` to convert output to user
  requested units (#392; @dschlaep, @N1ckP3rsl3y).
    * Unit conversion is available only in `"nc"`-mode and if compiled
      with the new preprocessor definition `"SWUDUNITS"`
      and if the `"udunits2"` library is available,
      e.g., `make CPPFLAGS='-DSWNETCDF -DSWUDUNITS' all`.
    * Users request output units via field `"netCDF units"` of the
      input file `"SW2_netCDF_output_variables.tsv"`.

* Tests now utilize the same template/deep-copy approach (@dschlaep),
  i.e., input files from `test/example/` populate a `"template"` and
  test fixture deep copy the `"template"` (avoiding repeated reading from disk).

* SOILWAT2 gained basic time tracking and reporting (#380; @dschlaep).
  Temporal resolution may only be full seconds (for C99) but
  could be sub-seconds (for C11 or later).
  The runs over the simulation set end gracefully
  if a user specified wall time limit is (nearly) reached
  (nearly is defined by `SW_WRAPUPTIME`).
  A report is written to `stdout` or (silently) to the `logfile` if user
  requested quiet mode; the report includes
    * Overall wall time and proportion of wall time for the simulation set
    * Time of simulation units and reports average, standard deviation
      minimum and maximum time.

* SOILWAT2 gained spin-up functionality (#379; @niteflyunicorns, @dschlaep).
  A user-requested sequence of (random) years is simulated (without output)
  before the actual simulation run to provide better starting values
  (e.g., soil moisture, soil temperature).
  User inputs are obtained from `"domain.in"`.

* The random number generator `"pcg"` is now a submodule of a forked copy
  of the previous repository `imneme/pcg-c-basic` (#353; @dschlaep).
  This allowed us to fix a function declaration without a prototype.

* Specified a consistent code style and formatted code,
  header include directives, doxygen documentation, and
  updated code contribution guidelines (#316; @dschlaep).

## Changes to inputs
* New input file `"domain.in"` with input variables that specify
  type and spatial dimensions of the simulation `"domain"`
  (with a backwards compatible default of one site),
  start and end year (the latter previously in `"years.in"`), and
  spin-up information (mode, duration, scope).
  This input file uses a key-value pair approach, i.e., inputs must use
  the correct key while they don't have to be on a specific line
  (as they have to be in other input files).
* Input file `"years.in"` was removed (content moved to `"domain.in"`).
* New input file `"modelrun.in"` with inputs for geographic coordinates and
  topography (previously in `"siteparam.in"`).
* Input file `"siteparam.in"` lost inputs for geographic coordinates and
  topography (content moved to `"modelrun.in"`).
* Input file `"files.in"` gained two entries for `"nc"`-based SOILWAT2.
* New command line option `"-s X"` where `X` is a simulation unit identifier;
  if the option `"-s X"` is absent or `X` is `0`, then all simulation units
  in the simulation `"domain"` are run;
  otherwise, only the simulation unit `X` is run.
* New command line option `"-t X"` where `X` is the wall time limit in seconds.
  The code gracefully ends early if the wall time reaches a limit of
  `X - SW_WRAPUPTIME` seconds; if the option `"-t X"` is absent,
  then there is (practically) no wall time limit.
* New command line option `"-r"` to rename netCDF domain template file
  to domain file name provided in `"Input_nc/files_nc.in"`.

## Changes to outputs
* Output of establishment/recruitment for two species is now
  generated by default by the example simulation run (#411; @dschlaep).

## Changes to inputs and outputs for `"nc"`-based SOILWAT2
* `"nc"`-based SOILWAT2 is compiled if the new preprocessor definition
  `"SWNETCDF"` is available, e.g., `make CPPFLAGS=-DSWNETCDF all`;
  the capability to convert units is compiled with the new preprocessor
  definition `"SWUDUNITS"`, e.g., `make CPPFLAGS='-DSWNETCDF -DSWUDUNITS' all`
* User-specified paths to external headers and libraries can be provided
    * `"netCDF-c"` headers: `NC_CFLAGS="-I/path/to/include"`
    * `"netCDF-c"` library: `NC_LIBS="-I/path/to/lib"`
    * `"udunits2"` headers: `UD_CFLAGS="-I/path/to/include"`
    * `"udunits2"` library: `UD_LIBS="-I/path/to/lib"`
    * `"expat"` headers: `EX_CFLAGS="-I/path/to/include"`
    * `"expat"` library: `EX_LIBS="-I/path/to/lib"`
* New input directory `"Input_nc/"` that describes `"nc"`-based inputs
  (paths provided by new entries in `"files.in"`).
* New text input file `"files_nc.in"` that lists for each input purpose
  (currently, `"domain"` and `"progress"` are implemented)
  the path to the `"netCDF"` input file and associated variable name.
* New text input file `"attribues_nc.in"` to provide global attributes and a
  geographic (and optionally a projected) `"CRS"` (coordinate reference system)
  that describe the `"domain.nc"`.
* A user provided `"domain.nc"` that describes the simulation `"domain"`.
  Specifications must be consistent with `"domain.in"`.
  If absent, a template is automatically generated based on `"domain.in"`.
* A user provided `"progress.nc"` that describes the simulation `"progress"`.
  Specifications must be consistent with `"domain.nc"`.
  The `"progress"` variable can optionally be contained in `"domain.nc"`
  instead of a separate file.
  If absent, it is automatically generated based on `"domain.nc"`.
* New tab-separated value `"tsv"` input file `"SW2_netCDF_output_variables.tsv"`
  that lists, activates, and describes each output variable in `"netCDF"` mode.
* All outputs are written to `"netCDF"` files based on user requests from
  `"SW2_netCDF_output_variables.tsv"`.
  Each `"netCDF"` output file contains the output variables from one output
  group `"outkey"` and one output period (daily, weekly, monthly, yearly).


# SOILWAT2 v7.2.0
* Simulation output remains the same as the previous version.

* SOILWAT2 now handles errors more gracefully (#346; @N1ckP3rsl3y, @dschlaep).
    * Code no longer crashes on error immediately (except for STEPWAT2).
    * Code stores messages of warnings and error status.
    * All functions now check for errors and return early
      (after cleaning up memory).

* SOILWAT2 now defines its own structure for random numbers (#373; @dschlaep).
  This allows to hide implementation details, i.e., STEPWAT2 will no
  longer need to interact directly with `pcg` and rSOILWAT2 will no longer
  depend on `pcg` which it never has used.

* New `sw_strtok()` is thread-safe and replaces not thread-safe `strtok()`
  (#376; @N1ckP3rsl3y).

* Obsolete code in DEBUG_MEM* sections is removed (#369; @dschlaep).


# SOILWAT2 v7.1.0
* Simulation output remains the same as the previous version.

* Prepare for SOILWAT2 to become thread-safe and reentrant
  (#346; @N1ckP3rsl3y, @dschlaep)
    * Definition clarifications
        * Thread-safe - Multiple threads (a future SOILWAT2 development)
          will not influence each other unintentionally. Here, we implemented
          structures to enable thread-local storage, i.e., each thread operates
          on local data structures or with static data.
        * Reentrant - The ability to correctly execute any part of the program
          by multiple threads simultaneously but independently from others.
    * All non-static variables are replaced by local variables;
      functions gained arguments to pass local variables by reference
      (replacing global variables).
    * New main abstract types
        * SW_ALL - Contains the existing structures that are relevant
          for the simulation itself, e.g., SW_MODEL, SW_SOILWAT, SW_WEATHER.
        * PATH_INFO - Holds information about location of input and output data,
          e.g., directories, file paths to input data.
        * SW_OUTPUT_POINTERS - Points to requested output subroutines.
        * LOG_INFO - Manages information for logging warnings and errors.

* Tests now require `c++14` and utilize `googletest` `v1.14.0` (issue #339).

* Bugfixes
    * Fix an error where a pointer was freed even though it was not allocated
      (issue #356; @dschlaep).
    * Fix memory leak in test of `SW_VPD_construct()` (issue #205; @dschlaep).

## Changes to inputs
* The output separator `OUTSEP` has been unused since the switch (`v4.0.0`)
  from writing free-form text files to `"csv"` spreadsheets
  (where the separator is fixed to a comma); the occurrence of
  `OUTSEP` in `"outsetup.in"` is now deprecated and triggers a warning.


# SOILWAT2 v7.0.0
* This version produces nearly identical simulation output
  as the previous release under default values for the new inputs.
  Small deviations arise due to a fix in the handling of soil moisture values
  when between field capacity and saturation.

* Multiple soil water release curves (`SWRC`) are now implemented and can be
  selected with new input `swrc_name`. Implemented `SWRCs` currently include
  `"Campbell1974"`, `"vanGenuchten1980"`, and `"FXW"`. New input `has_swrcp`
  determines if parameters for a `SWRC` are estimated at run-time via an
  implemented pedotransfer function (`PTF`) based on new input `ptf_name` or
  if they are provided as inputs via new input file `"swrc_params.in"`.
  `rSOILWAT2` implements additional pedotransfer functions. See documentation
  entry of `"swrc_ptf"` for additional details and for guidance on how to
  implement additional `SWRCs` and `PTFs` (issue #315; @dschlaep).

* Soil density inputs can now represent either matric or bulk density
  (issue #280; @dschlaep).
    * Automatic conversion between matric and bulk density as needed
      using the new input `type_soilDensityInput`.

* Daily weather inputs that force a simulation are now processed
  all at once; previously, values were processed for one year at a time during
  the main simulation loop (issue #311; @dschlaep, @N1ckP3rsl3y).
    * Daily weather inputs are now obtained by `readAllWeather()`
      via `SW_WTH_read()` during `SW_CTL_read_inputs_from_disk()`, i.e.,
      the same time as other inputs are read from files.
    * Then, weather values are "finalized", i.e., missing values are imputed
      (e.g., by the weather generator) and scaled with monthly parameters,
      by `finalizeAllWeather()` via `SW_WTH_finalize_all_weather()`;
      this must occur before the simulation is "initialized"
      by `SW_CTL_init_run()`.
    * Imputation of missing daily weather values by `generateMissingWeather()`
      can be done either by last-observation-carried-forward `"LOCF"`
      (which handles all daily weather variables) or by the Markov weather
      generator (which handles only temperature and precipitation).

* Daily weather inputs, in addition to the previous variables
  maximum air temperature, minimum air temperature, and precipitation amount,
  can now process the following variables (issue #341; @dschlaep, @N1ckP3rsl3y):
    * Cloud cover (can be replaced by shortwave radiation)
    * Wind speed (can be replaced by wind components)
    * Wind speed eastward component (optional)
    * Wind speed northward component (optional)
    * Relative humidity (can be replaced by max/min humidity, specific humidity,
      dew point temperature, or vapor pressure)
    * Maximum relative humidity (optional)
    * Minimum relative humidity (optional)
    * Specific humidity (optional)
    * Dew point temperature (optional)
    * Actual vapor pressure (optional)
    * Downward surface shortwave radiation (optional)

* SOILWAT2 gains the ability to calculate long-term climate summaries
  (issue #317; @N1ckP3rsl3y, @dschlaep).
    * New `calcSiteClimate()` calculates monthly and annual time
      series of climate variables from daily weather.
    * New `averageClimateAcrossYears()` calculates long-term climate summaries.
    * Both functions are based on `rSOILWAT2::calc_SiteClimate()`
      which was previously coded in R.
    * This version fixes issues from the previous R version:
       * Mean annual temperature is now the mean across years of
         means across days within year of mean daily temperature.
       * Years at locations in the southern hemisphere are now adjusted to start
         on July 1 of the previous calendar year.
       * The cheatgrass-related variables, i.e., `Month7th_PPT_mm`,
         `MeanTemp_ofDriestQuarter_C`, and `MinTemp_of2ndMonth_C`,
         are now adjusted for location by hemisphere.

* SOILWAT2 gains the ability to estimate fractional land cover
  representing a potential natural vegetation based on climate relationships
  (using new input `veg_method`) instead of reading land cover values
  from input files (issue #318; @N1ckP3rsl3y, @dschlaep).
    * New `estimatePotNatVegComposition()` estimates
      fractional land cover representing a potential natural vegetation
      based on climate relationships.
      This function is based on `rSOILWAT2::estimate_PotNatVeg_composition()`
      which was previously coded in R.
    * New `estimateVegetationFromClimate()`
      (which is called by `SW_VPD_init_run()`) uses `veg_method` to determine
      at run time if a simulation utilizes `averageClimateAcrossYears()` and
      `estimatePotNatVegComposition()` to set land cover values
      instead of using the cover values provided in the input file.
    * This version fixes issues from the previous R version:
       * The `C4` grass correction based on Teeri & Stowe 1976 is now applied
         as documented (`rSOILWAT2` issue #218).
       * The sum of all grass components, if fixed, is now incorporated into
         the total sum of all fixed components (`rSOILWAT2` issue #219).


## Changes to inputs
* New inputs via `"weathsetup.in"` determine whether monthly or daily inputs
  for cloud cover, relative humidity, and wind speed are utilized;
  describe which daily weather variables are contained in the weather input
  files `weath.YYYY`; and describe units of (optional) input shortwave
  radiation.
* New (optional) variables (columns) in weather input files `weath.YYYY` that
  are described via `"weathsetup.in"`.
* New inputs via `"siteparam.in"` select a soil water release curve `swrc_name`
  and determine parameter source `has_swrcp`, i.e.,
  either estimated via selected pedotransfer function `ptf_name` or
  values obtained from new input file `"swrc_params.in"`.
  Default values `"Campbell1974"`, `"Cosby1984AndOthers"`, and 0
  (i.e., use `PTF` to estimate paramaters) reproduce previous behavior.
* New input file `"swrc_params.in"` to provide parameters of the selected
  soil water release curve (if not estimated via a pedotransfer function)
  for each soil layer.
* SOILWAT2 gains `type_soilDensityInput` as new user input (`siteparam.in`)
  with default value 0 (i.e., matric soil density)
  that reproduces previous behavior.
* SOILWAT2 gains `veg_method` as new user input (`"veg.in"`)
  with default value 0 (i.e., land cover are obtained from input files)
  that reproduces previous behavior.


# SOILWAT2 v6.7.0
* This version produces exactly the same simulation output
  as the previous release under default values
  (i.e., vegetation establishment is turned off).

* Functionality to calculate and output establishment/recruitment of species
  now works again and is now covered by tests (issue #336, @dschlaep).
  Note that this functionality assesses yearly the chances of
  species to recruit/establish based on simulated daily conditions;
  however, establishment/recruitment outcomes are not utilized to inform the
  simulation.

## Changes to inputs
* New input via `"<species>.estab"` sets the vegetation type of
  a species establishment parameters'.


# SOILWAT2 v6.6.0
* Random number generators now produce sequences that can be exactly reproduced
  (@dschlaep).
    * `RandSeed()` gains arguments "initstate" and "initseq" (and lost "seed")
      to fully seed a `pcg32` random number generator.
    * `RandNorm()` is now re-entrant and discards one of the two generated
      values. Compilation with `"RANDNORMSTATIC"` re-produces the old,
      not re-entrant implementation.
    * `SW_MKV_construct()` now only seeds `markov_rng` (the random number
      generator of the weather generator) if run as `SOILWAT2` using the new
      input `rng_seed`; `SW_MKV_construct()` does not seed `markov_rng`
      when run as part of `STEPWAT2` or `rSOILWAT2`
      (both of which use their own `RNG` initialization procedures).
* `SW_WTH_init_run()` now also initializes yesterday's weather values
  (@dschlaep).

## Changes to inputs
* SOILWAT2 gains `rng_seed` as new user input (`"weathsetup.in"`).
