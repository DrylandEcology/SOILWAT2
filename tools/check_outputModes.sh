#!/bin/bash

#------ . ------
# Compare SOILWAT2 output among text-based, nc-based, mpi-based, and rSOILWAT2 runs
#
# Run this script with `tools/check_outputModes.sh`
#------ . ------

#------ SETTTINGS --------------------------------------------------------------
# Maximum wall-clock seconds allowed for a single run_fresh_sw2 call before it
# is killed and reported as a failure. Override via the environment if needed.
_SW2_TIMEOUT="${SW2_TIMEOUT:-600}"


#------ FUNCTIONS --------------------------------------------------------------
# Import functions
myDir=$(dirname ${BASH_SOURCE[0]}) # directory of this script

source "${myDir}/check_functionality.sh"


#--- Check if we have a parallel setup
doParallelSOILWAT2=false
pCC=""

source "${myDir}/hasMPICC.sh"
useMPICC=$(has_mpicc && echo "yes" || echo "no")

if [ $(nc-config --has-parallel4) = "yes" ] || [ "${useMPICC}" = "yes" ]; then
    doParallelSOILWAT2=true

    if [ "${useMPICC}" = "yes" ] ; then
        pCC="mpicc"
    fi
fi


#------ MAIN -------------------------------------------------------------------
declare -a noflags=()
failedModes="" # modes whose simulation run failed

echo "Run text-based SOILWAT2 on example simulation ..."
rm -r tests/example/Output_comps-txt > /dev/null 2>&1
res=$(run_fresh_sw2_timed "${_SW2_TIMEOUT}" "CC=" noflags[@] "txt" "bin_run" 2>&1)
if [[ "${res}" == *"make failed"* ]]; then
    echo "${res}"
    failedModes="${failedModes} txt"
elif ! cp -R tests/example/Output tests/example/Output_comps-txt > /dev/null 2>&1; then
    echo "No output produced."
    failedModes="${failedModes} txt"
fi

echo "Run nc-based SOILWAT2 on example simulation ..."
rm -r tests/example/Output_comps-nc > /dev/null 2>&1
res=$(run_fresh_sw2_timed "${_SW2_TIMEOUT}" "CC=" noflags[@] "nc" "bin_run" 2>&1)
if [[ "${res}" == *"make failed"* ]]; then
    echo "${res}"
    failedModes="${failedModes} nc"
elif ! cp -R tests/example/Output tests/example/Output_comps-nc > /dev/null 2>&1; then
    echo "No output produced."
    failedModes="${failedModes} nc"
fi
res=$(make clean_example)


rm -r tests/example/Output_comps-mpi > /dev/null 2>&1
if $doParallelSOILWAT2 ; then
    echo "Run mpi-based SOILWAT2 on example simulation ..."
    noflags[0]="SW_NTASKS=1"
    res=$(run_fresh_sw2_timed "${_SW2_TIMEOUT}" "CC=${pCC}" noflags[@] "mpi" "bin_run" 2>&1)
    if [[ "${res}" == *"make failed"* ]]; then
        echo "${res}"
        failedModes="${failedModes} mpi"
    elif ! cp -R tests/example/Output tests/example/Output_comps-mpi > /dev/null 2>&1; then
        echo "No output produced."
        failedModes="${failedModes} mpi"
    fi
    res=$(make clean_example)

else
    echo "Skip mpi-based SOILWAT2."
fi

unset noflags

echo "Compare output among txt/nc/mpi-based SOILWAT2 and rSOILWAT2 ..."
res=$(Rscript tools/rscripts/Rscript__SW2_output_txt_vs_r_vs_nc.R 2>&1)

echo "${res}"

if [ -n "${failedModes}" ]; then
  echo "* Failure: SOILWAT2 run(s) failed for mode(s):${failedModes}"
fi

# Fail if not success or if any run failed (comparisons ignore missing modes)
if [[ "${res}" != *"Success"* ]] || [ -n "${failedModes}" ]; then
  exit 1
fi
