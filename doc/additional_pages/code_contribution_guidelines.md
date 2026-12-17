# Contributing to SOILWAT2

[SOILWAT2]: https://github.com/DrylandEcology/SOILWAT2
[rSOILWAT2]: https://github.com/DrylandEcology/rSOILWAT2
[STEPWAT2]: https://github.com/DrylandEcology/STEPWAT2
[issues]: https://github.com/DrylandEcology/SOILWAT2/issues
[pull request]: https://github.com/DrylandEcology/SOILWAT2/pulls
[guidelines]: https://github.com/DrylandEcology/workflow_guidelines
[doxygen]: https://github.com/doxygen/doxygen
[GoogleTest]: https://github.com/google/googletest
[semantic versioning]: https://semver.org/
[netCDF]: https://downloads.unidata.ucar.edu/netcdf/
[udunits2]: https://downloads.unidata.ucar.edu/udunits/
[MPI]: https://www.open-mpi.org/
[hdf5]: https://www.hdfgroup.org/solutions/hdf5/
[ClangFormat]: https://clang.llvm.org/docs/ClangFormat.html
[clang-tidy]: https://clang.llvm.org/extra/clang-tidy
[iwyu]:https://include-what-you-use.org/


Go back to the [main page](README.md).

# Table of contents
1. [SOILWAT2 code](#SOILWAT2_code)
2. [Code guidelines](#guidelines)
    1. [Code format](#code_format)
    2. [Code checks](#code_checks)
    3. [Include directives](#includes)
    4. [Other guidelines](#other_guidelines)
3. [Code documentation](#code_documentation)
4. [Code tests](#code_tests)
    1. [Example use cases](#output_use_cases)
    2. [Unit tests](#unit_tests)
    3. [Integration tests](#int_tests)
    4. [Extra checks](#extra_tests)
    5. [Continuous integration checks](#ci_tests)
    6. [Sanitizers & leaks](#leaks_tests)
5. [Code debugging](#code_debugging)
6. [Code versioning](#code_versioning)
7. [Reverse dependencies](#revdep)
8. [Some additional notes](#more_notes)

<br>


## Code development, documentation, and tests go together

We develop code on development branches and,
after they are reviewed and pass our checks,
we merge them into the main branch and issue a release.
Each release is documented with the main changes in `NEWS` and
on the GitHub release page.

<br>


<a name="SOILWAT2_code"></a>
## `SOILWAT2` code is used as part of three applications
  * Stand-alone,

  * Part/submodule of [STEPWAT2][] (code flag `STEPWAT`), and

  * Part/submodule of the R package [rSOILWAT2][] (code flag `RSOILWAT`)

Changes in `SOILWAT2` must be reflected by updates
to `STEPWAT2` and `rSOILWAT2`;
please see section [reverse dependencies](#revdep).

<br>



<a name="guidelines"></a>
## Code guidelines

All code style checks that are discussed below in greater detail,
can be run with one script (note that `iwyu` output is verbose)

```{.sh}
    tools/allCodeChecks.sh
```
<br>


<a name="code_format"></a>
### Code format

We use a `LLVM`-derived code style for the `SOILWAT2` repository.

The file `".clang-format"` documents all details of the code style.
We use `clang-format v18` (see [ClangFormat][]);
please, note that other versions of `clang-format` do format code differently
even if using the same `".clang-format"`.


A short illustration of our code style
```{.c}
void my_function(
    TYPE1 argument1,
    TYPE2 argument2,
    TYPE3 argument3,
    TYPE4 argument4,
    TYPE5 argument5,
    TYPE6 argument6,
    TYPE7 argument7
) {
    short k; /* short comments are ok after code */

    for (k = 0; k < (short) argument1; k++) {
        /* place long comments on their own line for better readability */
        function_with_few_arguments(k, argument2, argument3);

        function_with_some_arguments(
            k, argument2, argument3, argument4, argument5
        );

        function_with_many_arguments(
            k,
            argument1,
            argument2,
            argument3,
            argument4,
            argument5,
            argument6,
            argument7
        );
    }
}
```

A git integration allows to format just the lines that differ
between the working directory and `HEAD`.
This can be useful when preparing a new commit.
More details can be found in the documentation ([ClangFormat][]) including
how to use options `--staged` or `--diff`
```{.sh}
    git clang-format --style=file
```

We have a script `"tools/run_format.sh"` that applies the code style to all
files in `"include/"`, `"src/"`, and `"tests/gtests/"` directories.
However, please don't include formatting changes to a commit that are unrelated
to the developed implementation for that commit.

A github action workflow `".github/workflows/clang-format-check.yml"`
checks code style for pull requests into the main branch and release branches.

<br>



<a name="code_checks"></a>
### Code checks

We use [clang-tidy][] to check code in the `SOILWAT2` repository.

The files `".clang-tidy"` and `".clang-tidy_swtests"` document all details
related to these code checks.

We have `make` targets `"tidy-bin"` and `"tidy-test"` to run these checks on
the code and on the test code respectively.

We also have a script `"tools/run_tidy.sh"` that runs all appropriate checks.
The script exits with a failure code if any check reports code issues.

Versions of [clang-tidy][] differ in the issues that they report.
We use version 18; script and `make` targets search for it
(see `"tools/findClangTidy.sh"`) and otherwise use the closest newer version.
Set the environment variable `CLANG_TIDY` to use a specific version, e.g.,
`CLANG_TIDY=clang-tidy-22 tools/run_tidy.sh`.

A github action workflow `".github/workflows/clang-tidy-check.yml"`
checks code for pull requests into the main branch and release branches.

<br>


<a name="includes"></a>
### Include directives

Our goal is to include headers only if actually used, and
include all headers that are used.

The tool `include-what-you-use` ([iwyu][]) can provide helpful information.

We have a script `"tools/run_iwyu.sh"` that illustrates some use cases.

<br>


<a name="other_guidelines"></a>
### Other guidelines
Additional (and partially outdated) guidelines can be found [here][guidelines]

<br>


<a name="code_documentation"></a>
## Code documentation
Document new code with [doxygen][] inline documentation.

Check that new documentation renders correctly and does not
generate `doxygen` warnings, i.e.,
run `make doc` and check that it returns successfully
(it checks that `doxygen doc/Doxyfile | grep warning` is empty).
Also check that new or amended documentation displays
as intended, i.e., run `make doc_open` (this opens `doc/html/index.html`)
and visually inspect the item in question.

Please note that the generated documentation at `doc/html/` is kept local,
i.e., git ignores the local copy and it is not pushed to the repository.

Use regular c-style comments for additional code documentation.
Please note line width limit of 80 characters and prefer to place
comments on their own line.

A short illustration of our `doxygen` style (using markdown is ok)
```
/**
@brief Short description

Some longer description.
Continuation of some longer description.

@param[in] argument1 Argument for foo
    Some more text for argument1
@param[in,out] *argument2 Argument for foo
*/
void foo(int argument1, int *argument2) {
    /* tmp is most important */
    int tmp;

    /* More code here */
}
```

<br>


<a name="code_tests"></a>
## Code output tests

All output checks that are discussed below in greater detail,
can be run with one script

```{.sh}
    tools/allOutputChecks.sh --outTag=<ref> --ntasks=2 --jobs=4
```

where
  * `--outTag` identifies the reference output, i.e.,
    `tests/example/Output_<ref>-txt/` and `tests/example/Output_<ref>-nc/`
    (they are created if they do not exist),
  * `--ntasks` is the number of tasks of mpi-based ncTestRuns,
  * `--jobs` is the number of ncTestRuns that are run and compared in parallel,
  * `--walltime` is the maximum time (in seconds) of each target, e.g.,
    compiling and running the example simulation (default is 600).

SOILWAT2 is compiled with as many parallel jobs as there are processors
(within a `slurm` job: processors allocated on the current node), but not more
than 8 because additional jobs hardly reduce build time; set
the environment variable `SW2_BUILD_JOBS` to use a different number.

See [example use cases](#output_use_cases) for checks that are tailored to
specific types of code changes.

<br>

__Testing framework__

The goal is to cover all code development with new or amended tests.
`SOILWAT2` comes with unit tests, integration tests, and extra checks.
Additionally, the github repository runs continuous integration checks.

Ideally, create a reference output from a known state and name it
`"Output_<ref>-txt"` (text-based) and `"Output_<ref>-nc"`
(nc-based and mpi-based), where `<ref>` could be `"v820"` for example.
The scripts add the endings `"-txt"` and `"-nc"`, i.e.,
they expect the name `"Output_<ref>"`.

Most of these tests and checks can be run with the following steps
(after substituting `<ref>` with the actual name)

```{.sh}
    # Run text-based and nc-based SOILWAT2 and compare output against Output_<ref>/
    tools/check_functionality.sh check_SOILWAT2 "CC=" "CXX=" "txt" "" "tests/example/Output_<ref>" "false"
    tools/check_functionality.sh check_SOILWAT2 "CC=" "CXX=" "nc" "" "tests/example/Output_<ref>" "false"

    # Run mpi-based SOILWAT2 (using compiler mpicc/mpicxx) and compare output against Output_<ref>/
    tools/check_functionality.sh check_SOILWAT2 "CC=mpicc" "CXX=mpicxx" "mpi" "1" "tests/example/Output_<ref>" "false"

    # Compare output between text-based, nc-based, mpi-based SOILWAT2 and rSOILWAT2
    tools/check_outputModes.sh

    # Check output of a large set of nc-based and mpi-based simulation experiments against a reference
    tools/check_ncTestRuns.sh
    tools/check_ncTestRuns.sh --mode=mpi --ntasks=2

    # Run checks with additional special use flags
    tools/check_extras.sh
```


These checks can be modified to run the checks with a specific compiler and
compare output from example runs against a previously created reference output
(here, `Output_<ref>/` -- instead of creating a new reference), e.g.,
```{.sh}
    tools/check_functionality.sh check_SOILWAT2 "CC=clang" "CXX=clang++" "txt" "" "tests/example/Output_<ref>" "false"
```

The arguments of `check_SOILWAT2` are the C compiler, the C++ compiler,
the mode (`"txt"`, `"nc"`, or `"mpi"`), the number of tasks (mpi-mode only;
the example simulation has one site and thus can use only one task),
the reference output, and whether messages are verbose.


__How output is compared__

  * Output is compared by value against the reference; missing output files and
    files that cannot be read count as differences.
    The comparison requires `R` and, for nc-based output, the package `ncdf4`.
  * Values of a variable are equal if their mean difference and their largest
    difference are within the (relative) tolerance of the R function
    `all.equal()`, i.e., about 1.5e-8.
  * Attributes of netCDFs, e.g., units, are not compared.

The outcome is one of

| Message | Meaning |
|:--------|:--------|
| output reproduces reference exactly | files are identical |
| output values reproduce reference exactly | values are identical but files are not, e.g., because netCDFs contain their creation date |
| output reproduces reference within tolerance but not exactly | rounding differences, e.g., due to a different compiler |
| output deviates beyond tolerance from reference | output changed; followed by a list of files that differ |


<a name="output_use_cases"></a>
### Example use cases

Run the following commands from the top-level folder of the repository.


__1) Code changes that should not affect output, e.g., refactoring__

Create a reference before making changes
(or after checking out the branch to compare against)

```{.sh}
    make clean clean_example
    make bin_run
    cp -r tests/example/Output tests/example/Output_before-txt

    make clean clean_example
    make CPPFLAGS=-DSWNC bin_run
    cp -r tests/example/Output tests/example/Output_before-nc
```

Then, after each step of the code development, run the example simulation again
and compare (here, for nc-based SOILWAT2)

```{.sh}
    make clean clean_example
    make CPPFLAGS=-DSWNC bin_run
    tools/check_functionality.sh compare_output_against_reference "nc" "tests/example/Output_before-nc" "false"
```

Finally, run the complete set of checks against the same reference

```{.sh}
    tools/allOutputChecks.sh --outTag=before --ntasks=2 --jobs=4
```


__2) Code changes that should affect only some output__

Create a reference as in the first use case and run the modified code.
The comparison lists all output files that differ; check that the list
contains only the expected variables.
Files with names that contain a specific text can be excluded with an
additional argument, e.g., ignore weekly output

```{.sh}
    tools/check_functionality.sh compare_output_against_reference "nc" "tests/example/Output_before-nc" "false" "week"
```

Then, plot the output of both versions and their differences

```{.sh}
    Rscript tools/rscripts/Rscript__SW2_compareOutputNC.R \
        --pathToOut1=tests/example/Output_before-nc \
        --pathToOut2=tests/example/Output \
        --pathToFigures=tools/figures/before_vs_after
```


__3) Code changes to inputs or outputs of nc-based SOILWAT2__

Check that all modes still produce the same output and that a relevant subset
of the ncTestRuns is successful

```{.sh}
    tools/check_outputModes.sh

    make clean
    make CPPFLAGS=-DSWNC all
    tools/check_ncTestRuns.sh --testRun=1-10 --jobs=4
```


__4) Compare ncTestRuns between two versions of the code__

ncTestRuns are checked against reference runs that are created by the same
version of the code. To identify how output of all simulation experiments
changes between two versions, keep the results of the first version and compare
the two sets (here, with four parallel processes; `"true"` lists all
test runs that differ)

```{.sh}
    # on the first version (compiled as nc-based SOILWAT2)
    tools/check_ncTestRuns.sh cleanReference clean all --jobs=4
    mv tests/ncTestRuns/results/testRuns tests/ncTestRuns/results/testRuns-before

    # on the second version (compiled as nc-based SOILWAT2)
    tools/check_ncTestRuns.sh cleanReference clean all --jobs=4
    tools/check_functionality.sh compare_ncTestRunSets \
        tests/ncTestRuns/results/testRuns-before \
        tests/ncTestRuns/results/testRuns \
        "true" "4"
```

Note: each set of all ncTestRuns requires several gigabytes of disk space.


__5) Compare output of any two simulation runs, e.g., in a script__

```{.sh}
    Rscript tools/rscripts/Rscript__SW2_checkOutputEquality.R \
        --mode=nc --path1=<path/to/reference/Output> --path2=<path/to/Output> \
        --jobs=4
    echo $?
```

The script lists files that differ; the exit status is
0 if all values are identical, 2 if they are equal within tolerance, and
1 if they differ (or if the comparison failed).


__6) Run checks with a specific compiler__

```{.sh}
    tools/check_functionality.sh has_working_sanitizer clang-mp-23 && echo "ok"
    tools/check_functionality.sh check_SOILWAT2 "CC=clang-mp-23" "CXX=clang++-mp-23" "nc" "" "tests/example/Output_before" "false"

    # mpi-based SOILWAT2 if mpicc/mpicxx are provided by Open MPI
    OMPI_CC=clang-mp-23 OMPI_CXX=clang++-mp-23 tools/check_functionality.sh check_SOILWAT2 "CC=mpicc" "CXX=mpicxx" "mpi" "1" "tests/example/Output_before" "false"
```

The first command tests if programs with sanitizers work with that compiler,
see [sanitizers](#leaks_tests).


The next sections provide additional details.

<br>

<a name="unit_tests"></a>
### Unit tests

We use [GoogleTest][] for unit tests
to check that individual units of code, e.g., functions, work as expected.

These tests are organized in the folder `tests/gtests/`
in files with the naming scheme `test_*.cc`.

Note: `SOILWAT2` is written in C whereas `GoogleTest` is a C++ framework. This
causes some complications, see `makefile`.


Run unit tests locally on the command-line with
```{.sh}
    make test_run              # compiles and executes the tests
    make test_severe           # compiles/executes with strict/severe flags
    make clean_test            # cleans build artifacts
```


Users of `SOILWAT2` work with a variety of compilers across different platforms
and we aim to test that this works across a reasonable selection.
We can do that manually or use a bash-script
which runs tests with different compiler versions.
Please note that this script currently works only with `macports`.
```{.sh}
    tools/check_withCompilers.sh
```


<br>

<a name="int_tests"></a>
### Integration tests

We use integration tests to check that the entire simulation model works
as expected when used in a real-world application setting.


#### Example

The folder `tests/example/` contains all necessary inputs to run `SOILWAT2`
for one generic location
(it is a relatively wet and cool site in the sagebrush steppe).

```{.sh}
    make bin_run                                           # text-based SOILWAT2
    make CPPFLAGS=-DSWNC bin_run                           # nc-based SOILWAT2
    make CPPFLAGS=-DSWMPI CC=mpicc SW_NTASKS=1 bin_run     # mpi-based SOILWAT2
```

The simulated output is stored at `tests/example/Output/`.


#### ncTestRuns

The folder `tests/ncTestRuns` contains several complete simulation projects
for nc-based SOILWAT2.
They are designed to cover the most common combinations of simulation domains
and inputs, e.g., gridded vs. site-based, geographic vs. projected CRS,
external weather datasets.

One site/grid cell in the simulation domain is set up to correspond
to the reference run (which, by default, is equivalent to `tests/example`);
the output of that site/grid cell is compared against the reference output.
Runs with inputs of type `NC_FLOAT` are compared against the reference
for structure only, and their values against a copy of the same run
with inputs converted to `NC_DOUBLE`.
A run fails if it lacks any of the output files of its reference run.

```{.sh}
    tools/check_ncTestRuns.sh --help                    # Display a help page
    tools/check_ncTestRuns.sh                           # Do all tests in nc-mode
    tools/check_ncTestRuns.sh --jobs=4                  # Check 4 test runs in parallel
    tools/check_ncTestRuns.sh --testRun=1-10,51,74      # Do a subset of the tests
    tools/check_ncTestRuns.sh --mode=mpi --ntasks=2     # Do all tests in mpi-mode
```

The checks require the R packages `CFtime`, `ncdf4`, `RNetCDF`, `rSW2utils`, `sf`, and
`units`; the creation of the test runs additionally requires
`rSOILWAT2` and `rSW2st`.


#### Output from different modes

SOILWAT2 is can be used in text-based, nc-based or mpi-based mode and
via rSOILWAT2, this script checks whether output between the different
versions is the same

```{.sh}
    tools/check_outputModes.sh
```

Environmental variables that `make` needs to see when running the script
should be exported. For instance,

```{.sh}
    export UD_LIBS="-L/path/to/libudunits2"
    tools/check_outputModes.sh
```


#### Output comparison between two nc-based simulation runs

The R script `"Rscript__SW2_compareOutputNC.R"` compares nc-output from
two different single-site simulations:
  * equality check (that can be skipped)
  * visualizing differences at each time step (day, week, month, year) as plots
    stored to `PDF` files

For instance
```{.sh}
Rscript \
    tools/rscripts/Rscript__SW2_compareOutputNC.R \
    --pathToOut1=tests/example/Output \
    --pathToOut2=tests/ncTestRuns/results/referenceRuns/example/Output
```

See `"Rscript__SW2_compareOutputNC.R"` for a complete list of arguments.


#### Output comparison to another version

Another use case is to compare output of a new (development) branch to output
from a previous (reference) release.

Depending on the purpose of the development branch
the new output should be exactly the same as reference output or
differ in specific ways in specific variables.

The following steps provide a starting point for such comparisons
(see also [example use cases](#output_use_cases)):

```{.sh}
    # Simulate on reference branch and copy output to "Output_ref-txt"
    git checkout master
    make clean clean_example
    make bin_run
    cp -r tests/example/Output tests/example/Output_ref-txt

    # Switch to development branch <branch_xxx> and run the same simulation
    git checkout <branch_xxx>
    make clean clean_example
    make bin_run

    # Compare the two sets of outputs
    #   * Determine if values are the same (exactly or within tolerance)
    tools/check_functionality.sh compare_output_against_reference "txt" "tests/example/Output_ref-txt" "false"

    #   * List all output files and determine if they are exactly the same
    #     (netCDFs always differ because they contain their creation date)
    diff -qs tests/example/Output/ tests/example/Output_ref-txt/
```

<br>


<a name="extra_tests"></a>
### Extra checks

Additional output can be generated by passing appropriate flags when running
unit tests. Scripts are available to analyze such output and
figures are stored at `tools/figures/`.

All of these extra checks are run by
```{.sh}
    tools/check_extras.sh
```

Currently, the following are implemented:

  - Sun hour angles plots for horizontal and tilted surfaces

    1. Numbers of daylight hours and of sunrise(s)/sunset(s)
       for each latitude and day of year for some slope/aspect combinations
    2. Sunrise(s)/sunset(s) hour angles for each latitude
       and some slope/aspect/day of year combinations

  - PET plots as function of radiation, relative humidity, wind speed, and cover

  - Spinup evaluation plots for spinup duration and initialization of
    soil moisture and soil temperature

  - Soil temperature vs depth and soil moisture



<br>


<a name="ci_tests"></a>
### Continuous integration checks

Development/feature branches can only be merged into the main branch and
released if they pass all checks on the continuous integration servers
(see `.github/workflows/`).

Please run the "severe", "sanitizer", and "leak" targets locally
(see also `check_SOILWAT2` of `tools/check_functionality.sh`)
```{.sh}
      make clean_build bin_debug_severe
      make clean_test test_severe
```

<br>


<a name="leaks_tests"></a>
### Sanitizers & leaks

Run the simulation and tests with the `leaks` program, For instance,
```{.sh}
      make clean_build bin_leaks
      make clean_test test_leaks
```

Run the simulation and tests with sanitizers. For instance,
```{.sh}
      make clean_build bin_sanitizer
      make clean_test test_sanitizer
```

The address sanitizer may not work correctly and/or fail when used with the
`Apple-clang` version that is shipped with macOS X
(see [Sanitizer issue #1026](https://github.com/google/sanitizers/issues/1026)).
A separate installation of `clang` may be required,
e.g., via `homebrew` or `macports`.

Programs with the address sanitizer may also hang before they start if the
sanitizer runtime library of the compiler does not support the version of the
operating system. This is a known problem on recent versions of macOS
(since about v26.4) with `clang` older than v22.1.3
(see [LLVM issue #200447](https://github.com/llvm/llvm-project/issues/200447);
version numbers of `Apple-clang` differ);
we also observed it with `gcc` v15 from `macports`.
This affects the "severe" targets, too, because they use sanitizers.
Check if sanitizers work with a compiler, e.g., for `gcc`, by
```{.sh}
      tools/check_functionality.sh has_working_sanitizer gcc && echo "ok"
```
This check incorrectly reports that sanitizers do not work if
  * the compiler is specified with arguments or a wrapper,
    e.g., `"gcc -m64"` or `"ccache gcc"`
    (use a single command, e.g., `gcc`), or
  * the temporary directory does not allow execution of programs, e.g.,
    on some HPC systems (set the environment variable `TMPDIR` to an existing
    directory that does, e.g., `TMPDIR="${HOME}/tmp"`).

The output checks consider this automatically:
`check_SOILWAT2` runs "severe" targets without sanitizers and
skips the sanitizer targets if sanitizers do not work with the compiler;
`tools/allOutputChecks.sh` uses (also for `mpicc`) an installed version of
`clang` with working sanitizers, if there is any.
To run a "severe" target without sanitizers, e.g.,
```{.sh}
      make clean_test
      SW2_SANITIZER=sanitizer-no make CC=gcc CXX=g++ test_severe
```


If `clang` is installed in a non-default location and
if shared dynamic libraries are not picked up correctly, then
the test executable may throw an error `... dyld: Library not loaded ...`.
This can be fixed, for instance, with the following steps
(details depend on the specific setup, below is for `macports` and `clang-8.0`):

```{.sh}
      # build test executable with clang and leak detection
      CXX=clang++ ASAN_OPTIONS=detect_leaks=1:suppressions=../.ASAN_suppr.txt LSAN_OPTIONS=suppressions=.LSAN_suppr.txt make clean test_severe

      # check faulty library path
      otool -L sw_test

      # figure out correct library path and insert with: e.g.,
      install_name_tool -change /opt/local/libexec/llvm-8.0/lib/libclang_rt.asan_osx_dynamic.dylib /opt/local/libexec/llvm-8.0/lib/clang/8.0.0/lib/darwin/libclang_rt.asan_osx_dynamic.dylib sw_test

      # run tests
      make test_run
```

<br>


<a name="code_debugging"></a>
## Debugging
  Debugging is controlled at two levels:
  * at the preprocessor (pass `-DSWDEBUG`):
    all debug code is wrapped by this flag so that it does not end up in
    production code; unit testing is compiled in debugging mode.

  * in functions with local debug variable flags (`int debug = 1;`):
    debug code can be conditional on such a variable, e.g.,

```{.c}
    void foo() {
      #ifdef SWDEBUG
      int debug = 1;
      #endif
      ...
      #ifdef SWDEBUG
      if (debug) sw_printf("hello, this is debugging code\n");
      ...
      #endif
      ...
    }
```

  * Clean, compile and run optimized `SOILWAT2`-standalone in debugging mode
    with, e.g.,

```{.sh}
    make bin_run CPPFLAGS=-DSWDEBUG
```

  * Alternatively, use the pre-configured debugging targets
    `bin_debug` and `bin_debug_severe`, for instance, with

```{.sh}
    make bin_debug_severe
```

<br>



<a name="code_versioning"></a>
## Releases and version numbering

We attempt to follow guidelines of [semantic versioning][] with version
numbers of `MAJOR.MINOR.PATCH`;
however, our version number updates are focusing
on simulated output (e.g., identical output -> increase patch number) and
on dependencies `STEPWAT2` and `rSOILWAT2`
(e.g., no updates required -> increase patch number).

We create a new release for each update to the main branch.
The main branch is updated via pull requests from development branches
after they are reviewed and pass required checks.


<br>


<a name="revdep"></a>
## Reverse dependencies

`STEPWAT2` and `rSOILWAT2` depend on `SOILWAT2`;
they utilize the master branch of `SOILWAT2` as a submodule.
Thus, changes in `SOILWAT2` need to be propagated to `STEPWAT2` and `rSOILWAT2`.

The following steps can serve as starting point to resolve
the cross-repository reverse dependencies:

  1. Create development branch `branch_*` in `SOILWAT2`
  1. Create respective development branches in `STEPWAT2` and `rSOILWAT2`
  1. Update the `SOILWAT2` submodule of `STEPWAT2` and `rSOILWAT2` as first
     commit on these new development branches:
      * Have `.gitmodules` point to the new `SOILWAT2` branch `branch_*`
      * Update the submodule `git submodule update --remote`
  1. Develop and test code and follow guidelines of `STEPWAT2` and `rSOILWAT2`
  1. Create pull requests for each development branch
  1. Merge pull request `SOILWAT2` once development is finalized, reviewed, and
     sufficiently tested across all three repositories;
     create new `SOILWAT2` [release](#code_versioning)
  1. Finalize development branches in `STEPWAT2` and `rSOILWAT2`
      * Have `.gitmodules` point to the new `SOILWAT2` release on `master`
      * Update the submodule `git submodule update --remote`
  1. Handle pull requests for `STEPWAT2` and `rSOILWAT2` according to
     their guidelines

<br>


<a name="more_notes"></a>
## Notes

__Organization renamed from Burke-Lauenroth-Lab to DrylandEcology on Dec 22, 2017__

All existing information should
[automatically be redirected](https://help.github.com/articles/renaming-a-repository/)
to the new name.
Contributors are encouraged, however, to update local clones to
[point to the new URL](https://help.github.com/articles/changing-a-remote-s-url/),
i.e.,

```{.sh}
git remote set-url origin https://github.com/DrylandEcology/SOILWAT2.git
```


__Repository renamed from SOILWAT to SOILWAT2 on Feb 23, 2017__

All existing information should
[automatically be redirected](https://help.github.com/articles/renaming-a-repository/)
to the new name.
Contributors are encouraged, however, to update local clones to
[point to the new URL](https://help.github.com/articles/changing-a-remote-s-url/),
i.e.,

```{.sh}
git remote set-url origin https://github.com/DrylandEcology/SOILWAT2.git
```
