#!/bin/bash


#------ . ------
# Collection of functions that are useful for various checks of SOILWAT2
#
# These functions are used by other scripts and they can be called directly.
# For instance,
#     bash tools/check_functionality.sh check_SOILWAT2 "CC=" "CXX=" "txt" "tests/example/Output_ref" "false"
#     bash tools/check_functionality.sh run_fresh_sw2 "CC=" noflags[@] "txt" "bin_run"
#     bash tools/check_functionality.sh run_fresh_sw2_timed 600 "CC=" noflags[@] "txt" "bin_run"
#------ . ------



#------ SETTINGS ---------------------------------------------------------------

# Maximum wall-clock seconds allowed for a single run_fresh_sw2 call before it
# is killed and reported as a failure. Override via the environment if needed.
_SW2_TIMEOUT="${SW2_TIMEOUT:-600}"


#------ FUNCTIONS --------------------------------------------------------------


#--- Function to check if a command exists
# $1 name of command
exists() {
  command -v "$1" > /dev/null 2>&1
}


#--- Function to run example SOILWAT2 simulation with fresh inputs
# $1 Compiler, e.g., CC=clang, CXX=g++, or (if not specify a compiler) CC=
# $2 Array of compiler flags, e.g., CPPFLAGS='-DDEBUG'
# $3 SOILWAT2 mode: txt, nc, or mpi
# $4 Make target to run
run_fresh_sw2() {
  local res="" status=""

  local compiler="$1"
  local -a mflags=("${!2}") # copy content of array
  local mode="$3"
  local target="$4"

  if [ "${compiler}" != "CC=" ] && [ "${compiler}" != "CXX=" ]; then
    if [ ${#mflags[@]} -eq 0 ] || [ -z "${mflags[0]}" ]; then
      # array is either empty or its first value is an empty string
      mflags=("${compiler}")
    else
      mflags+=("${compiler}")
    fi
  fi

  local modeflag="" i="" hasCPPFLAGS=false
  if [ "${mode}" = "nc" ]; then
    modeflag="-DSWNC"
  elif [ "${mode}" = "mpi" ]; then
    modeflag="-DSWMPI"
  fi

  if [ -n "${modeflag}" ]; then
    # Append to existing CPPFLAGS because make uses only the last
    # assignment of a variable on the command line
    for i in "${!mflags[@]}"; do
      if [[ "${mflags[i]}" == CPPFLAGS=* ]]; then
        mflags[i]="${mflags[i]} ${modeflag}"
        hasCPPFLAGS=true
      fi
    done
    if [ "${hasCPPFLAGS}" = false ]; then
      mflags+=("CPPFLAGS=${modeflag}")
    fi
  fi

  res=$(make clean_example)

  res=$(make "${mflags[@]}" clean "${target}" 2>&1)
  status=$?

  if [[ "$res" == *"Domain netCDF template has been created"* ]]; then
    # Re-run after copying domain template as domain
    mv tests/example/Input_nc/domain_template.nc tests/example/Input_nc/domain.nc > /dev/null 2>&1
    res=$(make "${mflags[@]}" "${target}" 2>&1)
    status=$?
  fi

  if [ $status -eq 0 ]; then
    echo "${res}"
  else
    echo "make failed: ${res}"
  fi
}


#--- Kill a process and all its descendants (depth-first)
# $1 PID to kill
_kill_tree() {
  local pid="$1"
  local child
  for child in $(pgrep -P "${pid}" 2>/dev/null); do
    _kill_tree "${child}"
  done
  kill -TERM "${pid}" 2>/dev/null || true
}

#--- Run run_fresh_sw2 with a wall-clock timeout
# Captures output, reports an error string, and returns non-zero on timeout.
# $1 Timeout in seconds (e.g. 600)
# $2..N Forwarded verbatim to run_fresh_sw2
run_fresh_sw2_timed() {
  local timeout_secs="$1"
  shift

  local tmpfile
  tmpfile=$(mktemp)

  run_fresh_sw2 "$@" >"${tmpfile}" 2>&1 &
  local run_pid=$!

  local elapsed=0
  local poll_interval=10
  while kill -0 "${run_pid}" 2>/dev/null; do
    sleep "${poll_interval}"
    elapsed=$((elapsed + poll_interval))
    if [ "${elapsed}" -ge "${timeout_secs}" ]; then
      _kill_tree "${run_pid}"
      wait "${run_pid}" 2>/dev/null
      rm -f "${tmpfile}"
      echo "make failed: timed out after ${timeout_secs}s"
      return 1
    fi
  done

  wait "${run_pid}"
  local status=$?
  cat "${tmpfile}"
  rm -f "${tmpfile}"
  return "${status}"
}


#--- Function to compare output against reference
compare_output_with_R () {
  if exists Rscript ; then
    local mode="$1"
    local dirOut="$2" # "tests/example/Output"
    local dirOutRef="$3"
    local excl="$4" # exclude output files whose names contain this text

    if [ "${mode}" = "txt" ]; then
      Rscript \
        -e 'dor <- as.character(commandArgs(TRUE)[[1L]])' \
        -e 'dout <- as.character(commandArgs(TRUE)[[2L]])' \
        -e 'excl <- as.character(commandArgs(TRUE)[[3L]])' \
        -e 'fnames <- list.files(path = dor, pattern = ".csv$")' \
        -e 'if (nzchar(excl)) fnames <- fnames[!grepl(excl, fnames, fixed = TRUE)]' \
        -e 'fnames2 <- list.files(path = dout, pattern = ".csv$")' \
        -e 'if (length(fnames) == 0L && length(fnames2) > 0L) cat("No output files located.\n")' \
        -e 'compareOut <- function(filename, path1, path2) {' \
        -e '    f1 <- file.path(path1, filename)' \
        -e '    f2 <- file.path(path2, filename)' \
        -e '    all.equal(utils::read.csv(f1), utils::read.csv(f2))' \
        -e '}' \
        -e 'res <- vapply(' \
        -e '    fnames, ' \
        -e '    function(fn) isTRUE(try(compareOut(fn, dor, dout), silent = TRUE)),' \
        -e '    FUN.VALUE = NA' \
        -e ')' \
        -e 'if (!all(res)) for (k in which(!res)) cat(shQuote(fnames[[k]]), "and reference differ beyond tolerance.\n")' \
        "${dirOutRef}" "${dirOut}" "${excl}"

    else
      Rscript \
        -e 'dor <- as.character(commandArgs(TRUE)[[1L]])' \
        -e 'dout <- as.character(commandArgs(TRUE)[[2L]])' \
        -e 'excl <- as.character(commandArgs(TRUE)[[3L]])' \
        -e 'fnames <- list.files(path = dor, pattern = ".nc$")' \
        -e 'if (nzchar(excl)) fnames <- fnames[!grepl(excl, fnames, fixed = TRUE)]' \
        -e 'fnames2 <- list.files(path = dout, pattern = ".nc$")' \
        -e 'if (length(fnames) == 0L && length(fnames2) > 0L) cat("No output files located.\n")' \
        -e 'compareOut <- function(filename, path1, path2) {' \
        -e '    nc1 <- RNetCDF::open.nc(file.path(path1, filename))' \
        -e '    on.exit(RNetCDF::close.nc(nc1), add = TRUE)' \
        -e '    nc2 <- RNetCDF::open.nc(file.path(path2, filename))' \
        -e '    on.exit(RNetCDF::close.nc(nc2), add = TRUE)' \
        -e '    all.equal(RNetCDF::read.nc(nc1), RNetCDF::read.nc(nc2))' \
        -e '}' \
        -e 'res <- vapply(' \
        -e '    fnames, ' \
        -e '    function(fn) isTRUE(try(compareOut(fn, dor, dout), silent = TRUE)),' \
        -e '    FUN.VALUE = NA' \
        -e ')' \
        -e 'if (!all(res)) for (k in which(!res)) cat(shQuote(fnames[[k]]), "and reference differ beyond tolerance.\n")' \
        "${dirOutRef}" "${dirOut}" "${excl}"
    fi

  else
    echo "R is not installed: cannot compare output against reference with tolerance."
  fi
}

compare_output_against_reference () {
  local mode="$1"
  local dirOutRef="$2"
  local verbosity="$3"
  local excl="$4" # (optional) exclude output files whose names contain this text
  local dirOut="tests/example/Output/"

  local -a dflags=(-x "\.DS_Store" -x "\.gitignore")
  if [ -n "${excl}" ]; then
    dflags+=(-x "*${excl}*")
  fi

  if diff  -q "${dflags[@]}" "${dirOut}" "${dirOutRef}"/ > /dev/null 2>&1; then
    echo "Simulation: success: output reproduces reference exactly."

  else
    local res=$(compare_output_with_R "${mode}" "${dirOut}" "${dirOutRef}" "${excl}")
    if [ "${res}" ]; then
      echo "Simulation: failure: output deviates beyond tolerance from reference:"
      echo "${res}"
    else
      echo "Simulation: success: output reproduces reference within tolerance but not exactly"
    fi

    if [ "${verbosity}" = true ]; then
      local res=$(diff  -qs "${dflags[@]}" tests/example/Output/ "${dirOutRef}"/)
      echo "${res}" | awk '{ if($NF == "differ") print }'
    fi
  fi
}

compare_ncTestRunSets () {
    local pathSet1="$1"
    local pathSet2="$2"
    local verbosity="$3"

    local mode="nc"

    local nameSet1="${pathSet1##*/}"
    local nameSet2="${pathSet2##*/}"

    if [ ! -d "${pathSet1}" ]; then
        echo "Could not locate ${nameSet1}."
        return 0
    fi
    if [ ! -d "${pathSet2}" ]; then
        echo "Could not locate ${nameSet2}."
        return 0
    fi

    local testRuns=("${pathSet1}/"*"/")   # Array with full paths to all subdirs
    testRuns=("${testRuns[@]%/}")         # Remove trailing slash on each item
    testRuns=("${testRuns[@]##*/}")       # Get base names

    local countDifferentTestRuns=0;

    for testRun in "${testRuns[@]}"; do
        local res=$(compare_output_with_R "${mode}" \
            "${pathSet1}/${testRun}/Output" "${pathSet2}/${testRun}/Output")

        if [ "${res}" ]; then
            ((countDifferentTestRuns++))
            if [ "${verbosity}" = true ]; then
                echo "${testRun} differs between ${nameSet1} and ${nameSet2}"
            fi
        fi
    done

    if [ "${countDifferentTestRuns}" -gt 0 ]; then
        echo "${nameSet1} and ${nameSet2} differ in ${countDifferentTestRuns} out of ${#testRuns[@]} testRun(s)"
    else
        echo "${nameSet1} and ${nameSet2} are equal based on ${#testRuns[@]} testRun(s)"
    fi
}



#--- Function to check if sanitizers are supported
# $1 Text string
check_has_sanitizer() {
  if [[ "$1" == *"detect_leaks is not supported"* ]] || [[ "$1" == *"library 'asan' not found"* ]]; then
    echo "Sanitizers are not supported."
    return 1
  else
    return 0
  fi
}


#--- Function to check for errors (but avoid false hits)
# $1 Text string
# Returns lines that contain "failed", "abort", "trap", "fault", " not ", or "error"
# Exclusions
#   * flags: "Werror", "Wno-error", "default",
#   * unit test names: "*Test.Errors", "RNGBetaErrorsDeathTest",
#     "LimitOfSimulationErrors",
#   * program message: "Domain netCDF template has been created" (skip entire check)
check_error() {
  if [[ "$1" != *"Domain netCDF template has been created"* ]]; then
    echo "$1" | awk 'tolower($0) ~ /[^-.w]error|failed|abort|trap|[^e]fault|( not )/ && !/RNGBetaErrorsDeathTest/ && !/WarningsAndErrors/ && !/FailOnErrorDeath/ && !/LimitOfSimulationErrors/'
  fi
}

#--- Function to report on errors and return whether any were found
# $1 Text string to check for errors
# $2 Verbosity (true, false)
# Returns 0 if no errors found; returns 1 if any errors were found;
# returns -1 if sanitizers are not available
report_if_error() {
  local x="$1"
  local verbosity="$2"

  check_has_sanitizer "${x}"
  local has_sanitizer=$?

  if [ $has_sanitizer -eq 0 ]; then
    local res=$(check_error "${x}")

    if [ "${res}" ]; then
      echo "Target: failure:"
      if [ "${verbosity}" = true ]; then
        echo "${x}"
      else
        echo "${res}"
      fi
      return 1 # return non-zero if errors were found
    else
      echo "Target: success."
      return 0 # return zero if no errors were found
    fi

  else
    return -1 # return -1 if sanitizer is not available
  fi
}


#--- Function to extract leak reports of `leaks`
# $1 Text string
# Returns summary lines and root leaks reported by `leaks`
check_leaks() {
  echo "$1" | awk '/ leaks? for / || /ROOT LEAK/ || /leaks excluded/'
}

#--- Function to report on leaks and return whether any were found
# $1 Text string (output of `make bin_leaks` or `make test_leaks`)
# $2 Exit status of `make bin_leaks` or `make test_leaks`
# $3 Verbosity (true, false)
# Returns 0 if no leak found; returns 1 if leaks were found
#
# Note: Leaks are identified by the exit status of `leaks` (0 if no leaks
# remain after exclusions, see `tools/run_*_leaks.sh`) and not by
# the text output that includes notices, e.g., "MallocStackLogging",
# and counts that include excluded leaks
report_if_leak() {
  local x="$1"
  local status="$2"
  local verbosity="$3"

  if [ "${status}" -ne 0 ]; then
    echo "Target: failure: leaks detected:"
    if [ "${verbosity}" = true ]; then
      echo "${x}"
    else
      check_leaks "${x}"
    fi
    return 1 # return non-zero if leaks were found

  else
    echo "Target: success: no leaks detected"
    check_leaks "${x}" | awk '/leaks excluded/'
    return 0 # return zero if no leak found
  fi
}


#--- Function that compile, run, and check several SOILWAT2 targets
# $1 CC compiler, e.g., CC=clang
# $2 CXX compiler, e.g., CXX=clang++
# $3 SOILWAT2 output mode, i.e., "txt", "nc", or "mpi"
# $4 Number of parallel processes in mpi-mode SOILWAT2.
# $5 Path to the reference output
# $6 Should error messages be verbose, i.e., "true" or "false"
# Also checks SOILWAT2 with pentad weeks (`SW_WEEKDAYS` = 'P')
check_SOILWAT2() {
  local ccomp="$1"
  local cxxcomp="$2"
  local mode="$3"
  local nTasks="$4"
  local dirOutRefBase="$5"
  local verbosity="$6"

  local res="" status="" has_sanitizers=""
  local -a aflags=()

  local dirOutRef=""

  if [ "${mode}" = "txt" ]; then
    dirOutRef="${dirOutRefBase}-${mode}"
  else
    # nc-based and mpi-based SOILWAT2 both produce netCDF output
    dirOutRef="${dirOutRefBase}-nc"
  fi

  if [ "${mode}" = "mpi" ]; then
    aflags[0]="SW_NTASKS=${nTasks}"
  fi

  echo $'\n'\
--------------------------------------------------$'\n'\
"Compile ""${mode}""-based library"$'\n'\
--------------------------------------------------

  echo $'\n'"Target 'lib' for SOILWAT2 ..."
  res=$(run_fresh_sw2_timed "${_SW2_TIMEOUT}" "${ccomp}" aflags[@] "${mode}" lib)
  report_if_error "${res}" "${verbosity}"

  if [ "${mode}" = "txt" ]; then
    echo $'\n'"Target 'lib' for rSOILWAT2 ..."
    aflags=("CPPFLAGS=-DRSOILWAT" "CFLAGS=-Iexternal/Rmock")
    res=$(run_fresh_sw2_timed "${_SW2_TIMEOUT}" "${ccomp}" aflags[@] "${mode}" libr)
    aflags=()
    report_if_error "${res}" "${verbosity}"

    echo $'\n'"Target 'lib' for STEPWAT2 ..."
    aflags=("CPPFLAGS=-DSTEPWAT")
    res=$(run_fresh_sw2_timed "${_SW2_TIMEOUT}" "${ccomp}" aflags[@] "${mode}" lib)
    aflags=()
    report_if_error "${res}" "${verbosity}"
  fi


  echo $'\n'\
--------------------------------------------------$'\n'\
"Run ""${mode}""-based example simulation"$'\n'\
--------------------------------------------------

  echo $'\n'"Target 'bin_run' ..."
  res=$(run_fresh_sw2_timed "${_SW2_TIMEOUT}" "${ccomp}" aflags[@] "${mode}" bin_run)

  report_if_error "${res}" "${verbosity}"
  status=$?

  if [ $status -eq 0 ]; then
    if [ ! -d "${dirOutRef}" ]; then
      echo $'\n'"Save output from example simulation as reference for future comparisons at '${dirOutRef}'"
      cp -r tests/example/Output "${dirOutRef}"
    fi

    compare_output_against_reference "${mode}" "${dirOutRef}" "${verbosity}"
  fi

  echo $'\n'"Target 'bin_debug_severe' ..."
  res=$(run_fresh_sw2_timed "${_SW2_TIMEOUT}" "${ccomp}" aflags[@] "${mode}" bin_debug_severe)

  report_if_error "${res}" "${verbosity}"
  status=$?
  if [ $status -eq 0 ]; then
    compare_output_against_reference "${mode}" "${dirOutRef}" "${verbosity}"
  fi


  echo $'\n'"Target 'bin_sanitizer' ..."
  res=$(run_fresh_sw2_timed "${_SW2_TIMEOUT}" "${ccomp}" aflags[@] "${mode}" bin_sanitizer)
  report_if_error "${res}" "${verbosity}"
  has_sanitizers=$?


  echo $'\n'"Target: 'bin_leaks' ..."
  if exists leaks ; then
    res=$(run_fresh_sw2_timed "${_SW2_TIMEOUT}" "${ccomp}" aflags[@] "${mode}" all)

    report_if_error "${res}" "${verbosity}"
    status=$?
    if [ $status -eq 0 ]; then

      res=$(make bin_leaks 2>&1)
      status=$?
      report_if_leak "${res}" "${status}" "${verbosity}"
    fi

  else
    echo "Target: skipped: 'leaks' command not available."
  fi



  echo $'\n'$'\n'\
--------------------------------------------------$'\n'\
"Run ""${mode}""-based tests"$'\n'\
--------------------------------------------------

  echo $'\n'"Target 'test_run' ..."
  res=$(run_fresh_sw2_timed "${_SW2_TIMEOUT}" "${cxxcomp}" aflags[@] "${mode}" test_run)
  report_if_error "${res}" "${verbosity}"


  echo $'\n'"Target 'test_rep3rnd' ..."
  res=$(run_fresh_sw2_timed "${_SW2_TIMEOUT}" "${cxxcomp}" aflags[@] "${mode}" test_rep3rnd)
  report_if_error "${res}" "${verbosity}"


  echo $'\n'"Target 'test_severe' ..."
  res=$(run_fresh_sw2_timed "${_SW2_TIMEOUT}" "${cxxcomp}" aflags[@] "${mode}" test_severe)
  report_if_error "${res}" "${verbosity}"


  echo $'\n'"Target 'test_sanitizer' ..."
  if [ $has_sanitizers -eq 0 ]; then
    # CXX=clang++ ASAN_OPTIONS=detect_leaks=1:suppressions=../.ASAN_suppr.txt LSAN_OPTIONS=suppressions=.LSAN_suppr.txt make clean test_severe
    # https://github.com/google/sanitizers/wiki/AddressSanitizer
    res=$(run_fresh_sw2_timed "${_SW2_TIMEOUT}" "${cxxcomp}" aflags[@] "${mode}" test_sanitizer)
    report_if_error "${res}" "${verbosity}"
  else
    echo "Target: skipped: 'test_sanitizer' not operational for current compiler."
  fi


  echo $'\n'"Target: 'test_leaks' ..."
  if exists leaks ; then
    res=$(run_fresh_sw2_timed "${_SW2_TIMEOUT}" "${cxxcomp}" aflags[@] "${mode}" test)

    report_if_error "${res}" "${verbosity}"
    status=$?
    if [ $status -eq 0 ]; then
      res=$(make test_leaks 2>&1)
      status=$?
      report_if_leak "${res}" "${status}" "${verbosity}"
    fi

  else
    echo "Target: skipped: 'leaks' command not available."
  fi


  echo $'\n'$'\n'\
--------------------------------------------------$'\n'\
"Run ""${mode}""-based SOILWAT2 with pentad weeks"$'\n'\
--------------------------------------------------

  # Within double quotes, \' remains literal; the shell of make's recipe
  # turns it into ' so that the compiler receives -DSW_WEEKDAYS='P'
  local -a pflags=("${aflags[@]}" "CPPFLAGS=-DSW_WEEKDAYS=\'P\'")

  echo $'\n'"Target 'bin_debug_severe' (pentads) ..."
  res=$(run_fresh_sw2_timed "${_SW2_TIMEOUT}" "${ccomp}" pflags[@] "${mode}" bin_debug_severe)

  report_if_error "${res}" "${verbosity}"
  status=$?
  if [ $status -eq 0 ]; then
    # Check that the pentad flag reached the compiler
    if bin/SOILWAT2 -v 2>&1 | grep -q "cycle of 5 days"; then
      # Weekly output differs by design; output of all other time steps
      # must reproduce the reference
      compare_output_against_reference "${mode}" "${dirOutRef}" "${verbosity}" "week"
    else
      echo "Target: failure: SOILWAT2 was not compiled with pentad weeks."
    fi
  fi


  echo $'\n'"Target 'test_severe' (pentads) ..."
  res=$(run_fresh_sw2_timed "${_SW2_TIMEOUT}" "${cxxcomp}" pflags[@] "${mode}" test_severe)
  report_if_error "${res}" "${verbosity}"
}



#---- In case we want to execute a function directly from this script
# Check if there was an argument and if it is an existing function
if [ ! -z "$1" ]; then
  if declare -f "$1"> /dev/null ; then
    # call arguments verbatim
    "$@"
  else
    echo "'$1' is not an implemented function." >&2
    exit 1
  fi
fi
