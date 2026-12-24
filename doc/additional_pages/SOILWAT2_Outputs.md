# SOILWAT2 Outputs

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
    make bin
    bin/SOILWAT2 -d ./tests/example -f files.in
```

  * The inputs comprise the main file \ref filesin and the contents of the
    `Input/` folder and `Input_nc/` if in nc-based mode.
    They are explained in detail
    [here](doc/additional_pages/SOILWAT2_Inputs.md).
  * The user can turn on/off different types of outputs via the
    input file \ref outsetupin in text-mode and
    \ref SW2_netCDF_output_variables in nc-mode.
  * Warning and error messages, if any, are written to logfiles at `logs/`
    (file name and path is controlled by input from \ref filesin).
  * The outputs are written to the folder `Output/`
    (folder name is controlled by input from \ref outsetupin).
    Outputs are explained in detail \ref explain_outputs "below".

<br>


<hr>
\section explain_outputs Outputs

SOILWAT2 uses the standard calendar for simulations and outputs.
The standard calendar corresponds to the Gregorian calendar for dates after
1582-October-15. A year is a leap year, according to the Gregorian rule,
if either it is divisible by 4 but not by 100 or it is divisible by 400.
A leap year has 29 days in February (instead of 28) resulting in a year with
366 days (instead of 365).

The simulations have a daily resolution (time step); however, the code can
accumulate or average values for output also at weekly, monthly, seasonal, and
yearly time steps.
  * Output months and years represent standard calendar months and years.
  * Output weeks represent pentads (5-day) or heptads (7-day) that
    restart each year (default are heptads).
  * Output seasons represent four groups of three calendar months each
    * Seasons are
        (1) March, April, May;
        (2) June, July, August;
        (3) September, October, November;
        (4) December, January, February.
    * The output starts with season 1 in March of the first simulated year;
      thus, the values of January and February of the first year are not
      included in the seasonal output (because the season does not have values
      for December from the previous year).
    * The output ends with season 3 in November of the last simulated year;
      thus, the values of December of the last year are not in included in the
      seasonal output (because the season does not have values for January and
      February from the following year).
    * Strided `netCDF` output includes a season 4 in the first of the two
      strides which intersect the season.
  * Only complete weeks, months, seasons, and years are output, i.e.,
    periods within the first (`StartDoy`) and last (`EndDoy`) day of
    output (see \ref domainin); for example, a simulation that starts on
    April 9 produces monthly output from May and yearly output from the
    second year on. Daily output starts on `StartDoy`.
  * The time axis of `netCDF` output files starts on January 1 of the first
    year of the file (seasons: on March 1) also if `StartDoy` > 1;
    time steps before the first output contain fill values.
  * Rows of in-memory output (rSOILWAT2, STEPWAT2) are aligned to the
    calendar: one row per day, week, month, season (from March-May of the
    first year), and year from January 1 of the first year; in rSOILWAT2,
    rows of periods that are not output contain missing values (`NA`).


### Selecting outputs
Two input files select and describe outputs.

\ref outsetupin is used in all modes and specifies
  * the output time steps (`TIMESTEP`: daily, weekly, monthly, seasonal,
    yearly),
  * for each output group (`KEY`) whether it is produced and how daily values
    are summarized across an output period (`SUMTYPE`: `OFF`, `SUM`, `AVG`,
    or `FIN`),
  * the output directory (`outputDir`; required once, on any line), and
  * the names of the output files in text-mode.

The comments in \ref outsetupin describe the variables, and their units,
of each output group.

\ref SW2_netCDF_output_variables is used additionally in nc-mode
(and in mpi-mode) and specifies for each variable
  * whether it is produced (`Do output?`) and at which of the time steps
    requested by \ref outsetupin (`Active output period(s)`),
  * its name, attributes, units (converted from SOILWAT2 internal units),
    and storage type (`double` or packed) in the `netCDF` output files.

In nc-mode, an output group is produced only if it is turned on in
\ref outsetupin and if at least one of its variables is turned on in
\ref SW2_netCDF_output_variables.
The `netCDF` files contain descriptions of each variable as attributes
(e.g., `long_name`, `comment`, `units`, `cell_methods`).


### Output in text-mode
SOILWAT2 may produce up to eight output files (depending on the value of
`TIMESTEP` which is a user in input in file \ref outsetupin).
The output files are text files in a `comma-separated values` (`.csv`)
format.
The output variables and measurement units are explained in \ref outsetupin.
The names of the output files are user inputs in the file \ref outsetupin.

* Output files for soil layer specific variables
  * Output file for daily output time period
  * Output file for weekly output time period
  * Output file for monthly output time period
  * Output file for seasonal output time period
  * Output file for yearly output time period

* Output files for other variables
  * Output file for daily output time period
  * Output file for weekly output time period
  * Output file for monthly output time period
  * Output file for seasonal output time period
  * Output file for yearly output time period

### Output in nc-mode
SOILWAT2 may produce many `"netCDF"` output files. All details including
variable names, units, and file names are provided via
\ref SW2_netCDF_output_variables.

Variables can be stored as `"double"` type (default).
Alternatively, they can be packed (with loss of precision)
to `"integer"` (32-bit) or `"short"` (16-bit) types.

Two parameters `"add_offset"` and `"scale_factor"` determine packing via
```{.sh}
    packed = nearbyint((original - add_offset) / scale_factor)
```
where `nearbyint()` rounds to the nearest integer
(ties to even in the default rounding mode).
Packing is applied after unit conversion, i.e., to values in the units
requested for the netCDF output variable ("netCDF units"), see
\ref SW2_netCDF_output_variables.

Packing parameters may be calculated from the minimum and maximum values
that the variable to be packed can take (in "netCDF units").
These equations spread the original values across the entire valid range
of the packed type,
i.e., they minimize the loss of precision:
```{.sh}
    scale_factor = (max - min) / (2^bits - 2)
    add_offset = (max + min) / 2
```
where `bits` is 16 for `"short"` and 32 for `"integer"`.
The denominator is `2^bits - 2` (instead of `2^bits - 1`) because
SOILWAT2 reserves the minimum packed value (`-2^(bits - 1)`)
as the fill value, i.e., `min` and `max` are packed to
`-(2^(bits - 1) - 1)` and `2^(bits - 1) - 1`, respectively
(see the NetCDF Users Guide, Best Practices, "Packed Data Values").

Values that cannot be represented by the packed type become missing,
i.e., values outside `[min, max]` by at least `scale_factor / 2`,
and missing or non-finite values.
Thus, `min` and `max` should bracket all values that may be simulated,
not only the values of a specific simulation run.


### Soil temperature
Output group `SOILTEMP` contains the daily maximum, minimum, and mean
soil temperature of each soil layer.
  * Soil temperature is simulated at the nodes of a soil temperature profile:
    the soil surface and every `deltaX` cm down to the maximum depth
    (inputs of `"siteparam.in"`). The deepest node is the lower boundary with
    a constant temperature and without a diurnal temperature range.
  * Soil layer values are point values at the bottom depth of each soil layer;
    they are not averages across the width of a soil layer.
  * Soil layer values are interpolated between the two nodes that bracket
    the bottom depth of the soil layer: mean temperature linearly with depth
    and the diurnal temperature range exponentially with depth, consistent
    with the exponential damping of the diurnal range with depth
    (Parton 1984 \cite Parton1984).
  * Daily maximum and minimum soil temperature are the daily mean plus and
    minus half of the diurnal temperature range.
  * The frozen state of soil layers (output group `FROZEN`) is based on the
    same mean soil temperature at the bottom depth of each soil layer.


### Derived metrics
Output groups `DERIVEDSUM` and `DERIVEDAVG` contain metrics that are derived
from daily simulated values and then summed or averaged across each output
period. Variable names encode thresholds and the soil depth range,
e.g., `ddd5C0SWE30bar000to100cm`:
  * `5C`: daily mean air temperature above 5 C
  * `0SWE`: no snowpack (snow water equivalent of zero)
  * `15bar`, `30bar`, `39bar`: soil water potential of -1.5, -3.0,
    and -3.9 MPa, respectively
  * `000to100cm`: soil depth range from 0 to 100 cm;
    `MAX` refers to the depth of the soil profile

Daily definitions:
  * Available soil water `swa` (cm): water held at less tension
    than the threshold, i.e., soil water content in excess of the soil water
    content at the threshold potential summed across soil layers;
    each soil layer is weighted by the fraction of its width that lies
    within the depth range.
  * Dry day: `swa` is zero, i.e., all soil moisture within the depth range is
    held at a tension at least as large as the threshold.
  * Wet day: `swa` is positive.
  * Dry degree-days `ddd` and wet degree-days `wdd` (C day):
    daily mean air temperature minus 5 C on dry and wet days, respectively,
    if daily mean air temperature is above 5 C
    (and if there is no snowpack for variables with `0SWE`).
  * Wet days `wet` (days): 1 on wet days, 0 otherwise.
  * Climatic water deficit `cwd` (cm): potential minus
    actual evapotranspiration.

A depth range ends at the soil profile depth if the soil profile is shallower.
Output of a depth range that no soil layer reaches is missing
(`NaN` in text output, in rSOILWAT2, and in STEPWAT2;
`_FillValue` in netCDF output),
i.e., `swa30bar020to060cm` if the soil profile is not deeper than 20 cm and
`swa30bar060toMAXcm` if the soil profile is not deeper than 60 cm.

Since v8.5.0, `ddd5C30bar000to100cm` and `wdd5C15bar000to100cm` no longer
require the absence of a snowpack; their definitions of v8.2.0 - v8.4.0
are now available as `ddd5C0SWE30bar000to100cm` and
`wdd5C0SWE15bar000to100cm`, respectively.


<br>


<hr>
Go back to the [main page](README.md) or
[user guide](doc/additional_pages/A_SOILWAT2_user_guide.md).
