# SOILWAT2 Spin-up, cache files, and restarts

[SOILWAT2]: https://github.com/DrylandEcology/SOILWAT2

Note: this document is best viewed as part of the doxygen-built documentation
(there may be text artifacts if viewed as standalone-markdown).

<br>
\section spinup_restarts Spin-up, cache files, and restarts

This page describes how the nc-based modes (nc and mpi mode) stop and
continue a simulation. In txt mode, there is no cache file: a stopped
simulation cannot be continued and has to be run again from the start.

### Spin-up

Spin-up simulates years before the first simulation year so that state
variables (e.g., soil moisture, soil temperature, snowpack) start from
values that are consistent with the climate of a site instead of from the
initial values of the inputs. It is controlled by `"SpinupMode"`,
`"SpinupScope"`, `"SpinupDuration"`, and `"SpinupSeed"` of `"domain.in"`
(\ref domainin):
  * spin-up samples `"SpinupDuration"` years from the first
    `"SpinupScope"` complete simulation years, either at random
    (mode 1, with `"SpinupSeed"`) or as a sequence (mode 2);
  * spin-up produces no output;
  * if `"StartDoy"` is later than 1, spin-up continues through days 1 to
    `"StartDoy"` - 1 of the first simulation year (the "bridge"); these days
    are already part of the simulation, but produce no output.

### Cache file and progress file

Two files record the state of an nc-based simulation project:
  * the progress file (variable `"progress"` of the `"inDomain"` input group)
    holds the status of each simulation unit (site or grid cell):
    0 (ready to simulate), 1 (done), or -1 (failed);
  * the cache file (e.g., `"Input_nc/cached_state.nc"`, see `"files.in"`)
    holds the next simulation day, the time settings of the run that created
    it (`"StartYear"`, `"EndYear"`, `"StartDoy"`, `"EndDoy"`, the first
    simulated day, and the last sampled spin-up year), and, for each
    simulation unit, the state variables and the partly aggregated output
    values that a simulation needs to continue.

The cache file is created during setup (also by option `-p`), before any
simulation; its variables are compressed (deflate level 1). It is written at
the end of each run that simulated at least one day but has not completed the
simulation (unless all simulation units failed); a run that stops before its
first simulated day leaves the cache file unchanged. The cache file is removed
when the simulation is complete. With `"enableExpandedSimulationTime"` set to
1 in `"desc_nc.in"` (\ref desc_nc), the cache file is kept after completion so
that a later run can extend `"EndYear"`.

The progress file is created during setup from the domain file as template;
if the progress file exists without the progress variable (e.g., if the
progress variable is to be stored in the domain file), the variable is added.
An existing progress file with the progress variable is checked against the
domain.

SOILWAT2 writes each netCDF file that it creates (domain template, progress
file, index files, output files, and cache file) under a temporary name (suffix
`".tmp"`, e.g., `"Input_nc/progress.nc.tmp"`) and gives the file its final
name only when it is complete. Likewise, the cache file at the end of a run and
an existing file to which the progress variable is added are written to a
temporary copy that then replaces the file. A run that is killed or crashes
while it writes such a file, or that runs out of disk space, therefore leaves at
most a `".tmp"` file, which the next run overwrites (it can also be removed),
but never an incomplete file under the final name; a file that is replaced
keeps its previous content. Writing a cache file at the end of a run needs
disk space for a second copy of the cache file.

A run that stops because of a program-level error (exit status 1), e.g.,
because the limit of failed simulation units is reached (see
`"maxPercSimErrors"`) or inputs cannot be read, leaves the progress file as
it was at the start of the run; simulation units that failed in that run are
therefore simulated again by the next run (e.g., after temporarily unavailable
inputs become available again). An error after the start of the simulation
also leaves the cache file as it was at the start of the run, because the
state of the last day and the output held in memory may be incomplete. After
the cause of the error is fixed, the next run simulates again from the
unchanged cache file and overwrites the output of the days that the failed run
had written. An error before the first simulated day leaves the cache file of
a restarted run unchanged and removes the cache file of a run that started
with the first simulation day (it is created again by the next run).

### Stopping a run

A run stops before the last simulation day if
  * option `-s <n>` is used: the run simulates the next `n` days, or
  * the program receives `SIGINT` (e.g., `CTRL+C`), `SIGTERM`
    (e.g., from a job scheduler before the time limit of a job;
    see `"templateProject/scripts/run-sw2_hpc.sh"`), or `SIGUSR1`.

A signal takes effect after the current day is completed for all simulation
units, i.e., after the day is prepared (including the reading of weather
inputs for a new year), simulated, and its output is stored. The run then
writes the output that it holds in memory and the cache file. With mpi, a
signal to one SOILWAT2 process stops all processes after the same day.

The signal must reach the SOILWAT2 processes:
  * Open MPI's `mpirun` kills the processes if it receives `SIGINT` or
    `SIGTERM` (including `CTRL+C`): no cache file is written and the next run
    starts again from the first day. Instead, send `SIGUSR1` to `mpirun`
    (`kill -USR1 <pid of mpirun>`), which forwards it to all processes, or
    send `SIGTERM` to one SOILWAT2 process (`kill -TERM <pid>`).
  * Slurm: start the processes with `srun` (as in
    `"templateProject/scripts/run-sw2_hpc.sh"`); then
    `#SBATCH --signal=15@<seconds>` signals the SOILWAT2 processes. Do not
    use `--signal=B:...`, which signals only the batch script. To stop a job
    by hand, use `scancel --signal=TERM <job id>`: the processes stop after
    the current day and the job then ends. A plain
    `scancel <job id>` kills the processes after Slurm's `KillWait` (often
    30 seconds), which may be too short to complete the day and to write
    output and cache file.

    The grace period `<seconds>` must be longer than the time that a run needs
    from the signal to its end. This time is longest for a signal during the
    simulation: the run completes the current day (which may include the reading
    of the weather inputs of a new year), writes the output held in memory, and
    then writes the cache file; the two writes take most of the time. A signal
    during setup takes effect after the current setup step; a run that stops
    before its first simulated day (during setup, spin-up, or the reading of the
    cache file) does not write the cache file (see below). The time therefore
    **depends on the size of the project** and on the file system. The writes
    cover the whole simulation domain, including the inactive cells of a gridded
    domain (fill values): the time grows mainly with the number of grid cells
    (or sites), the number of output variables, and the number of time steps
    held in memory, and less with the number of active sites. Measure it for
    your project instead of assuming a value, e.g., with a short test job that
    is signalled during the simulation, and add a margin. For example, for a
    grid of 1386 x 585 cells (about 476,000 active sites) run with 128 MPI
    processes on one node, the stop during the simulation took 73 s to 107 s (3
    measurements): writing the output that is buffered in memory took most of
    the 45 s to 70 s from the signal to the start of caching, and writing the
    cache file (3.1 GB) took 26 s to 41 s. The worst case, a signal at the start
    of a regular write of buffered output, was estimated at about 165 s; output
    writes took up to twice as long in some jobs as in others because of the
    node or the load of the file system. A grace period of 60 s was too short; a
    grace period of 240 s (`--signal=15@240`) covers the worst case with a
    margin of about 75 s. A stop during the restart setup (e.g., while the cache
    file is read, which takes 30 s to 45 s) took a few seconds. Small projects
    need only a few seconds. Slurm may send the signal up to 60 s earlier than
    requested, never later.

A signal during setup (before the simulation) takes effect after the current
setup step, e.g., after the output file that is being created; the run then
ends with the message "stopped on request before the simulation". The files
that were created are complete; the next run creates the missing files (and
the cache file) and starts the simulation from the beginning. A signal during
the reading of the inputs of the simulation units or during spin-up takes
effect before the first simulation day (see "Special case: stopping during
spin-up" below). A signal during the reading of the cache file (restart)
takes effect after the variable that is being read. A run that stops before
its first simulated day does not write the cache file, which is still valid:
the next run continues from the same state. A process that is killed during
setup (e.g., with `SIGKILL` at the end of the grace period of a job scheduler)
leaves complete files and at most one `".tmp"` file (see "Cache file and
progress file" above); the next run creates the missing files.

A run that stops on a signal before the end of the simulation (also during
setup) prints a message that it "stopped on request" and ends with exit
status 3. A run that completes the requested days ends with exit status 0
(also with option `-s <n>`) and a run that stops because of an error with
exit status 1. A script can therefore start the next run while the exit
status is 3.
For a stop during spin-up, see "Special case: stopping during spin-up" below.

### Continuing a simulation

The same command continues the simulation. A run is
  * fresh, if there is no cache file or if the cache file records
    simulation day 1 as the next day: spin-up (if requested) and simulation
    start from the initial values of the inputs;
  * a restart, if the cache file records a next day later than 1
    (`startSimDay` > 1): spin-up is skipped (i.e., assumed to be completed),
    and the simulation continues from the cached state with the next day.

If a cache file exists, a run requires the same `"StartYear"` and
`"StartDoy"` as the run that created it and an `"EndYear"` (with `"EndDoy"`)
that is not earlier. If `"StartDoy"` is later than 1, spin-up must also stay
on or off as in the run that created the cache file, because spin-up (with its
bridge) changes the first simulated day; to change this, start a new project
without the cache file. Simulation units that are done or failed in the
progress file are not simulated again.

All nc-output files that contain output of previous runs must be present when a
simulation continues; otherwise, the run stops with an error. Move or delete
these files only after the simulation is complete. The error also occurs if
`"EndYear"` is changed before the simulation is complete and the end year is
part of the file names, i.e., if all years are stored in one file
(`"strideOutYears"` is `Inf` and `"enableExpandedSimulationTime"` is 0) or if
the last file is trimmed (`"trimOutputToSimulationTime"` is 1): restore the
previous `"EndYear"` to continue, or start a new project without the cache,
progress, and output files.

A run without any day left to simulate stops with the error
"All simulation days completed."

### Special case: stopping during spin-up

A stop during spin-up ends the spin-up after the current day; the remaining
spin-up years are skipped, and the simulation stops before its first day.
The cache file is not written and still records simulation day 1 as the next
day; the next run is therefore a fresh run that repeats the whole spin-up.
The spin-up years that were simulated before the stop are lost, but the result
is identical to that of an uninterrupted run. A stop during the bridge (days
before `"StartDoy"` of the first year) is a stop of the simulation: the next
run is a restart and continues the bridge from the cached state.

With option `-s <n>`, spin-up is not counted in the `n` days: the first run
completes the spin-up and then simulates `n` days.
