# A SOILWAT2 user guide

[clang/llvm]: https://clang.llvm.org
[cygwin]: https://www.cygwin.com
[docker]: https://www.docker.com
[doxygen]: https://github.com/doxygen/doxygen
[gcc]: https://gcc.gnu.org
[git]: https://git-scm.com
[issue]: https://github.com/DrylandEcology/SOILWAT2/issues
[rSOILWAT2]: https://github.com/DrylandEcology/rSOILWAT2
[SOILWAT2]: https://github.com/DrylandEcology/SOILWAT2
[tinytex]: https://yihui.name/tinytex/
[xcode]: https://developer.apple.com/xcode
[netCDF]: https://downloads.unidata.ucar.edu/netcdf/
[udunits2]: https://downloads.unidata.ucar.edu/udunits/
[MPI]: https://www.open-mpi.org/
[hdf5]: https://www.hdfgroup.org/solutions/hdf5/


Note: this document is best viewed as part of the doxygen-built documentation
(there may be text artifacts if viewed as standalone-markdown).

<br>

The `SOILWAT2` program must be downloaded as source code and compiled from the
command line. The program is written in `C` and has no graphical user interface.
If you are more familiar with `R`, then you may prefer to use our R package
[rSOILWAT2][].

We are continuously checking the successful installation, compilation,
and passing of logical tests of `SOILWAT2` on different platforms including
ubuntu, macOS, and Windows OS (via `cygwin`).
You can confirm yourself that these checks are passing
by visiting the online `README` page of [SOILWAT2][] and double check that the
badges are green. Thus, if installation
doesn't work for you and our checks are passing, then it is likely a problem
on your side.
  * If you believe that you have found a bug in our code, then please report
    it with a minimal reproducible example as an [issue][].
  * However, we do not have the resources to offer support.

<br>

### Minimal requirements
  - on any platform:
    - to compile the `SOILWAT2` simulation program
      - `C99` compliant [gcc][] or [clang/llvm][] toolchains
    - to compile the `SOILWAT2` for testing or debugging (using `googletest`)
      - `C++17` compliant [gcc][] or [clang/llvm][] toolchains
         (see [googletest cxx support](https://github.com/google/oss-policies-info/blob/main/foundational-cxx-support-matrix.md));
      - `POSIX API` (needs to be activated on `cygwin`, see `makefile`)
      - [gcc][] version 13 or newer and [clang/llvm][] version 15 or newer
        that support compilation flags used by testing and debugging scripts
        (see `tools/compile_flags.sh`);
        recent versions of macOS may require a newer version, see section
        "Sanitizers & leaks" of the
        [contribution guidelines](doc/additional_pages/code_contribution_guidelines.md)
    - GNU-compliant [make](https://www.gnu.org/software/make/)
    - [git][] to download the code from the `github` repository
  - additionally, on Windows OS:
    - a `*nix` emulator, e.g., an installation of [cygwin][] or [docker][]
  - on Mac OSX:
    - xcode command line tools (run `xcode-select --install` on the command line)
    - having agreed to the xcode license (run `xcodebuild -license`)
    - or, alternatively, the full [xcode][] installation
  - to build the documentation (optional)
    - [doxygen][] (ideally `>= v1.9.3`) and
    - a minimal `latex` installation (see below)
  - to build with [netCDF][] support (optional)
    - the `netCDF-C` library
  - to build with [udunits2][] support (optional)
    - the `udunits2` library
  - to build with [MPI][] support (optional)
    - the `mpi` library
    - the `netCDF-C` library with a parallel [hdf5][] backend


#### Example instructions for a minimal `latex` installation
  * details on [tinytex][]
  * install the R package `tinytex`
```{.r}
    install.packages("tinytex")
    tinytex::install_tinytex()
```
  * if you don't have write permission to `/usr/local/bin`, then appropriate symlinks
    are not generated; thus, locate the path to `tlmgr`,
    e.g., with help of `tinytex::tinytex_root()`, and fix symlinks with
    escalated privileges
```{.sh}
    sudo [path/to/]tlmgr path add
```

<br>




### Download
  * Note: Downloading the `SOILWAT2` code as `zip` file (via green button
    on website) or directly from
    [here](https://github.com/DrylandEcology/SOILWAT2/archive/master.zip)
    doesn't work out of the box because this will not download required code for the
    "submodules".

  * Use `git` to download the latest version of [SOILWAT2][] from our repository on
    [github](https://github.com), e.g.,
```{.sh}
    git clone -b master --single-branch --recursive https://github.com/DrylandEcology/SOILWAT2.git SOILWAT2
```

  * Download a specific version of [SOILWAT2][], e.g., version 5.0.0,
```{.sh}
    git clone -b v5.0.0 --single-branch --recursive https://github.com/DrylandEcology/SOILWAT2.git SOILWAT2
```

  * If you are a developer, then clone the repository (instead of a single branch), e.g.,
  ```{.sh}
    git clone --recursive https://github.com/DrylandEcology/SOILWAT2.git SOILWAT2
```
<br>


### Compilation
  * Compile an executable binary with text-based input/output, e.g.,
```{.sh}
    make
```
    or
```{.sh}
    make CPPFLAGS=-DSWTXT
```

  * Compile an executable binary with [netCDF][] support, e.g.,
```{.sh}
    make CPPFLAGS=-DSWNC
```

  * User-specified paths to [netCDF][] header and library can be provided, e.g.,
```{.sh}
    make CPPFLAGS=-DSWNETCDF NC_CFLAGS="-I/path/to/include" NC_LIBS="-L/path/to/lib"
```

  * Compile an executable parallelized binary with [MPI][] support; depending
    on your parallel compiler you may or may not need to specify it, e.g.,
```{.sh}
    make CPPFLAGS=-DSWMPI CC=mpicc
```

  * User-specified username and hostname, e.g.,
```{.sh}
    make USERNAME=nobody HOSTNAME=nowhere
```

  * Request pentads as output weeks (instead of heptads), e.g.,
```{.sh}
    make CPPFLAGS="-DSW_WEEKDAYS=\'P\'"
```

  * Use several processors to compile faster, e.g.,
```{.sh}
    make -j 4 CPPFLAGS=-DSWNC
```

  * Remove previously compiled files before compiling with a different compiler
    or with different options, e.g., to switch from text-mode to nc-mode
    (otherwise, `make` does not update the existing executable)
```{.sh}
    make clean
    make CPPFLAGS=-DSWNC
```
<br>


### Documentation
  * Code documentation
```{.sh}
    cd SOILWAT2/
    make doc
    make doc_open
```

  * Documentation of user inputs and outputs
    * \subpage doc/additional_pages/SOILWAT2_Inputs.md "SOILWAT2 Inputs"
    * \subpage doc/additional_pages/SOILWAT2_Outputs.md "SOILWAT2 Outputs"

  * Additional notes on SOILWAT2
    * \subpage doc/additional_pages/SOILWAT2_Notes.md "SOILWAT2 Notes"

  * Spin-up, cache files, and restarts of nc-based simulations
    * \subpage doc/additional_pages/SOILWAT2_Restarts.md "SOILWAT2 Spin-up, cache files, and restarts"

  * Additional documentation for the mpi-based SOILWAT2
    * \subpage doc/additional_pages/SOILWAT2_Parallelization.md "SOILWAT2 Parallelization"

  * Brief outline of the main steps for setting up a simulation project
    * \subpage templateProject/README-PROJECT.md "SOILWAT2 Template Project"
<br>



### Example simulation
  * The source code contains a complete example simulation in
    `tests/example/`

  * The inputs comprise the configuration file `files.in` and
    the content of the `Input/` folder and
    `Input_nc/` folder if in nc-mode or mpi-mode.
    Inputs are explained in detail
    [here](doc/additional_pages/SOILWAT2_Inputs.md).

  * Run the example simulation in text-mode, e.g.,
```{.sh}
    make bin_run
```
    or, equivalently,
```{.sh}
    make
    bin/SOILWAT2 -d ./tests/example -f files.in
```

  * Run the example simulation in nc-mode, e.g.,
```{.sh}
    make CPPFLAGS=-DSWNC bin_run
```
    or, equivalently,
```{.sh}
    make CPPFLAGS=-DSWNC
    bin/SOILWAT2 -d ./tests/example -f files.in -r
```
    Option `-r` uses the automatically created template as domain netCDF;
    without it, the first run stops after creating the template.

    See the section "nc-based SOILWAT2" in `makefile` for an overview on how to
    provide the compilation with specific headers and libraries of
    the dependencies including netcdf-c and udunits2.

  * Run the example simulation in mpi-mode, e.g.,
```{.sh}
    make CPPFLAGS=-DSWMPI CC=mpicc SW_NTASKS=1 bin_run
```
    or, equivalently,
```{.sh}
    make CPPFLAGS=-DSWMPI CC=mpicc
    mpirun -n 1 bin/SOILWAT2 -d ./tests/example -f files.in -r
```
    The example simulation has only one site and can use only one process;
    simulations with more sites or grid cells can use more processes.

    See the section "mpi-based SOILWAT2" in `makefile` for an overview on how to
    provide the compilation with specific headers and libraries of
    the dependencies including netcdf-c and udunits2.

  * Remove output, logfiles, and automatically created netCDFs before repeating
    the example simulation
    (otherwise, nc-mode and mpi-mode stop because all sites are completed), e.g.,
```{.sh}
    make clean_example
```

  * Warning and error messages, if any, are written to a
    logfile `logs/logfile.log`
    (the file name and path is controlled by input from `"files.in"`) or,
    if in mpi-mode, to a separate logfile for each process
    `logs/rank_<rank>_logfile.log`.

  * The exit status is non-zero if the program stops because of an error,
    e.g., invalid inputs or too many failed simulation units.
        * In text-mode, the program stops if the simulation fails.
        * In nc-mode and mpi-mode, the program stops if the number of failed
          simulation units reaches the limit set by `MaxPercSimErrors` in
          \ref domainin. The exit status is zero if some simulation units fail
          but fewer than this limit; the number of failed simulation units
          is printed at the end of the run (unless run quietly) and
          failed simulation units are marked in the progress netCDF file.
        * In mpi-mode, the error message of the first (lowest rank) process
          with an error is printed to the console (unless run quietly).

  * The exit status is 3 if the program stops on request (signal `SIGINT`,
    `SIGTERM`, or `SIGUSR1`) before the end of the simulation; in nc-mode and
    mpi-mode, the next run continues the simulation
    (see \ref spinup_restarts).
    The exit status is 0 if the run completes the requested days,
    including a partial run with option `-s <n>`.

  * Simulation outputs are written to `Output/`.
        * In text-mode, the output files are in `.csv` format
        * In nc-mode and mpi-mode, the output files are in `.nc` format
  * Outputs are explained in detail
    [here](doc/additional_pages/SOILWAT2_Outputs.md).

  * Checks of the code and comparisons of output between simulation runs are
    described in the
    [contribution guidelines](doc/additional_pages/code_contribution_guidelines.md).

<br>

<hr>
Go back to the [main page](README.md).
