#!/bin/bash

#------ . ------
# All SOILWAT2 output tests
#
# Run this script with `tools/allOutputChecks.sh [OPTIONS]`
# supported options
#   -t,--outTag <outputTag>     `check_SOILWAT2` compares output against "Output_<outputTag>"
#   --outTag=<outputTag>
#
#   -n,-np <number>             Number of parallel processes in mpi-mode SOILWAT2.
#   --ntasks=<number>
#
#   -j,--jobs <number>          Number of ncTestRuns that are executed and checked in parallel
#   --jobs=<number>             (default is 1; see `tools/check_ncTestRuns.sh --help`).
#
#   -w,-wt <number>             Maximum walltime per SOILWAT2 run.
#   --walltime=<number>
#
# Optional environment variable `SW2_BUILD_JOBS`: number of parallel jobs to
# compile SOILWAT2 (see `tools/nBuildJobs.sh` for the default)
#
#------ . ------


#--- Command line arguments
outTag="ref"
nTasks="1"
nJobs="1"
walltime="600" # seconds

myDir=$(dirname "${BASH_SOURCE[0]}") # directory of this script

# Number of parallel jobs to compile SOILWAT2
source "${myDir}/nBuildJobs.sh"
nBuildJobs=$(n_build_jobs)

while [ $# -gt 0 ]; do
    case "$1" in
        --outTag=*) outTag="${1#*=}" ;;
        -t|--outTag) outTag="$2"; shift ;;

        --ntasks=*) nTasks="${1#*=}" ;;
        -n|-np) nTasks="$2"; shift ;;

        --jobs=*) nJobs="${1#*=}" ;;
        -j|--jobs) nJobs="$2"; shift ;;

        --walltime=*) walltime="${1#*=}" ;;
        -w|-wt) walltime="$2"; shift ;;

        *) echo "Option ""$1"" is not implemented."; exit 1 ;;
    esac
    shift
done

# check here because check_ncTestRuns.sh is called only after lengthy checks
if ! [[ "${nJobs}" =~ ^[1-9][0-9]*$ ]]; then
    echo "Provided option -j '""${nJobs}""' is not a positive integer."
    exit 1
fi

pathReferenceOutput="tests/example/Output_""${outTag}"

if [ ! -d "${pathReferenceOutput}""-txt" ]; then
    echo "Note: Reference output does not yet exist: ""${pathReferenceOutput}"
fi


#--- Check if we have a parallel setup
doParallelSOILWAT2=false
pCC=""
pCXX=""

source "${myDir}/hasMPICC.sh"
useMPICC=$(has_mpicc && echo "yes" || echo "no")

if [ $(nc-config --has-parallel4) = "yes" ] || [ "${useMPICC}" = "yes" ]; then
    doParallelSOILWAT2=true

    if [ "${useMPICC}" = "yes" ] ; then
        pCC="mpicc"
        if command -v mpic++ > /dev/null 2>&1 ; then
            pCXX="mpic++"
        elif command -v mpicxx > /dev/null 2>&1 ; then
            pCXX="mpicxx"
        else
            pCXX=""
        fi
    fi
fi


#--- Find clang with working sanitizers
# Programs with sanitizers may hang, e.g., clang < 22.1.3 on recent macOS
source "${myDir}/hasSanitizer.sh"
# Name of clang, possibly with version, e.g., clang-18; empty if not available
cCC=$(find_clang)
cCXX="${cCC/clang/clang++}"
if [ -n "${cCC}" ] && ! command -v "${cCXX}" > /dev/null 2>&1 ; then
    # no matching C++ compiler: use unversioned clang if complete
    if command -v clang > /dev/null 2>&1 && \
        command -v clang++ > /dev/null 2>&1 ; then
        cCC="clang"
        cCXX="clang++"
    else
        cCC=""
        cCXX=""
    fi
fi

# Let mpicc use that clang if sanitizers do not work with its default clang
# (unless the user already selected a compiler)
mpiEnv=()
if [ "${pCC}" = "mpicc" ] && [ -n "${cCC}" ] && \
    [ -z "${OMPI_CC}""${MPICH_CC}" ] && \
    mpicc --version 2> /dev/null | grep -q "clang" && \
    ! has_working_sanitizer mpicc ; then
    mpiEnv=(
        "OMPI_CC=${cCC}" "OMPI_CXX=${cCXX}"
        "MPICH_CC=${cCC}" "MPICH_CXX=${cCXX}"
    )
fi


#--- Checks and tests
echo $'\n'\
==================================================$'\n'\
"All output tests ..."$'\n'\
==================================================

echo $'\n'\
==================================================$'\n'\
"SOILWAT2 (txt, nc): tests and example output with default compiler ..."$'\n'\
--------------------------------------------------
SW2_TIMEOUT="${walltime}" tools/check_functionality.sh check_SOILWAT2 "CC=" "CXX=" "txt" "" "${pathReferenceOutput}" "false"
SW2_TIMEOUT="${walltime}" tools/check_functionality.sh check_SOILWAT2 "CC=" "CXX=" "nc" "" "${pathReferenceOutput}" "false"


echo $'\n'\
==================================================$'\n'\
"SOILWAT2 (txt, nc): tests and example output with ""${cCC:-clang}"" ..."$'\n'\
--------------------------------------------------
if [ -n "${cCC}" ] ; then
    SW2_TIMEOUT="${walltime}" tools/check_functionality.sh check_SOILWAT2 "CC=${cCC}" "CXX=${cCXX}" "txt" "" "${pathReferenceOutput}" "false"
    SW2_TIMEOUT="${walltime}" tools/check_functionality.sh check_SOILWAT2 "CC=${cCC}" "CXX=${cCXX}" "nc" "" "${pathReferenceOutput}" "false"
else
    echo "Skip checks with clang."
fi

echo $'\n'\
==================================================$'\n'\
"SOILWAT2 (txt, nc): tests and example output with gcc ..."$'\n'\
--------------------------------------------------
if command -v gcc > /dev/null 2>&1 ; then
    SW2_TIMEOUT="${walltime}" tools/check_functionality.sh check_SOILWAT2 "CC=gcc" "CXX=g++" "txt" "" "${pathReferenceOutput}" "false"
    SW2_TIMEOUT="${walltime}" tools/check_functionality.sh check_SOILWAT2 "CC=gcc" "CXX=g++" "nc" "" "${pathReferenceOutput}" "false"
else
    echo "Skip checks with gcc."
fi


echo $'\n'\
==================================================$'\n'\
"SOILWAT2 (mpi): tests and example output with ""${pCC}"" ..."$'\n'\
--------------------------------------------------
if $doParallelSOILWAT2 ; then
    env "${mpiEnv[@]}" SW2_TIMEOUT="${walltime}" \
        tools/check_functionality.sh check_SOILWAT2 "CC=${pCC}" "CXX=${pCXX}" "mpi" "1" "${pathReferenceOutput}" "false"
else
    echo "Skip checks with mpi."
fi


echo $'\n'\
==================================================$'\n'\
"ncTestRuns with nc-based SOILWAT2 ..."$'\n'\
--------------------------------------------------
tools/check_ncTestRuns.sh clean all --mode=nc --jobs="${nJobs}"

if $doParallelSOILWAT2 ; then
    rm -r tests/ncTestRuns/results/testRuns-NC
    mv tests/ncTestRuns/results/testRuns tests/ncTestRuns/results/testRuns-NC
fi


echo $'\n'\
==================================================$'\n'\
"ncTestRuns with mpi-based SOILWAT2 ..."$'\n'\
--------------------------------------------------
if $doParallelSOILWAT2 ; then
    echo $'\n'"MPI-enabled SOILWAT2 ......"
    make clean > /dev/null 2>&1
    make -j "${nBuildJobs}" CC="${pCC}" CPPFLAGS=-DSWMPI all > /dev/null 2>&1
    tools/check_ncTestRuns.sh clean all --mode=mpi --ntasks="${nTasks}" --jobs="${nJobs}"
    rm -r tests/ncTestRuns/results/testRuns-MPI
    mv tests/ncTestRuns/results/testRuns tests/ncTestRuns/results/testRuns-MPI
else
    echo "Skip ncTestRuns with mpi-enabled SOILWAT2."
fi


echo $'\n'\
==================================================$'\n'\
"Compare ncTestRuns between nc-based an mpi-based SOILWAT2 ..."$'\n'\
--------------------------------------------------
if $doParallelSOILWAT2 ; then
    echo $'\n'"Compare ncTestRuns: nc vs. mpi ..."
    tools/check_functionality.sh compare_ncTestRunSets \
        "tests/ncTestRuns/results/testRuns-NC" \
        "tests/ncTestRuns/results/testRuns-MPI" \
        "false" \
        "${nJobs}"
fi


echo $'\n'\
==================================================$'\n'\
"ncTestRuns with nc-based SOILWAT2 and pentad weeks ..."$'\n'\
--------------------------------------------------
# check_ncTestRuns.sh uses an existing nc-based SOILWAT2 and existing
# reference runs; thus, compile SOILWAT2 with pentad weeks and
# re-create reference runs (with pentad weeks) before the test runs, and
# remove reference runs and SOILWAT2 with pentad weeks afterwards
# Note: test runs with the weather generator are expected to fail
make clean > /dev/null 2>&1
make -j "${nBuildJobs}" CPPFLAGS="-DSWNC -DSW_WEEKDAYS=\'P\'" all > /dev/null 2>&1

if bin/SOILWAT2 -v 2>&1 | grep -q "cycle of 5 days"; then
    tools/check_ncTestRuns.sh cleanReference clean all --mode=nc --jobs="${nJobs}"
    tools/check_ncTestRuns.sh cleanReference
else
    echo "Error: failed to compile nc-based SOILWAT2 with pentad weeks."
fi

make clean > /dev/null 2>&1


echo $'\n'\
==================================================$'\n'\
"Consistency of output across all modes ..."$'\n'\
--------------------------------------------------
SW2_TIMEOUT="${walltime}" tools/check_outputModes.sh


echo $'\n'\
==================================================$'\n'\
"Extra checks ..."$'\n'\
--------------------------------------------------
tools/check_extras.sh

echo $'\n'\
==================================================$'\n'\
"Completed all output checks!"$'\n'\
==================================================
