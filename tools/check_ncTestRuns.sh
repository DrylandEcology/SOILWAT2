#!/bin/bash

#------ . ------
usage="
Create, execute, and check a set of nc-based SOILWAT2 test runs

    * Comprehensive set of spatial configurations of simulation domains and
      input netCDFs (see 'tests/ncTestRuns/data-raw/metadata_testRuns.csv')
    * (if available) Runs with daily inputs from external data sources
      including Daymet, gridMET, and MACAv2METDATA
    * One site/grid cell in the simulation domain is set up to correspond
      to the reference run (which, by default, is equivalent to tests/example);
      the output of that site/grid cell is compared against the reference output

Usage: tools/check_ncTestRuns.sh [ACTIONS] [OPTIONS]

Actions:
    all                 Combine options 'create' and 'check';
                        'all' is the default if no actions are specified.
    create              Create template for selected test run(s).
    check               Execute SOILWAT2 and check selected test run(s).
    clean               Remove selected test setup and run(s).
    cleanTestRuns       Remove selected test run(s).
    cleanReference      Remove the default reference runs.
    downloadExternalWeatherData Runs 'wget' scripts to download daily inputs
                        from external data sources including
                        Daymet, gridMET, and MACAv2METDATA

Options:
    -ref, --reference <path/to/referenceRuns>
    --reference=<path/to/referenceRuns>
                        Path to folder with the reference run(s). If the default
                        is selected as reference, then SOILWAT2 will be run
                        to create missing or incomplete reference runs;
                        existing reference runs are kept
                        (use 'cleanReference' to re-create all of them).
                        Default is 'tests/ncTestRuns/results/referenceRuns' with
                        one folder per reference run (e.g., 'example/Output/'
                        and 'example-wGen/Output/')

    -t, --testRun <test numbers>
    --testRun=<test numbers>
                        Perform action(s) on selected test run(s):
                        comma-separated numbers and ranges (without spaces),
                        e.g., '3' or '1-10,51,74';
                        default is '-1', i.e., all test runs.
                        Note: 'create' for a subset may require files from a
                        previous 'create' of all test runs.

    -j, --jobs <number> Number of test runs that are executed and checked in
    --jobs=<number>     parallel (default is 1). In mpi-mode, option --ntasks
                        is required and the number of jobs is reduced if jobs x
                        ntasks exceeds the number of cores.

    -m, --mode <nc|mpi> Compile and execute <mpi>-mode or <nc>-mode SOILWAT2
    --mode=<nc|mpi>     (default is <nc>-mode).

    -n,-np <number>     Number of parallel processes in mpi-mode SOILWAT2
    --ntasks=<number>   (never more than sites in a simulation domain).
                        If not provided, the MPI executor chooses the number
                        (e.g., 'mpirun' uses all available slots).

    -h, --help          Display this help page.

Examples:
    * do all tests:
        tools/check_ncTestRuns.sh
    * do all tests and clean first:
        tools/check_ncTestRuns.sh clean all
    * check all tests and clean reference:
        tools/check_ncTestRuns.sh cleanReference check
    * do first test:
        tools/check_ncTestRuns.sh -t 1
    * check second test:
        tools/check_ncTestRuns.sh check -t 2
    * do a subset of tests with 4 parallel jobs:
        tools/check_ncTestRuns.sh -t 1-10,51,74 -j 4
    * delete third test and reference:
        tools/check_ncTestRuns.sh clean -t 3 cleanReference
"
#------ . ------


#------ SETTINGS ----------------------------------------------------------


#--- Path to ncTestRuns/
dir_ncTestRuns="tests/ncTestRuns"

#--- Name of SOILWAT2 executable
sw2="bin/SOILWAT2"


#--- Command line arguments
doCleanTestRuns=false
doCleanTests=false
doCleanReference=false
doCreate=false
doCheck=false
doExternalDownload=false
dirRefDefaults="${dir_ncTestRuns}""/results/referenceRuns"
dirReferences="${dirRefDefaults}"
testRun=-1
withMode="nc"
nTasks=""
nJobs=1


while [ $# -gt 0 ]; do
    case $1 in
        cleanTestRuns) doCleanTestRuns=true ;;

        clean) doCleanTests=true ;;

        cleanReference|cleanReferences) doCleanReference=true ;;

        create) doCreate=true ;;

        check) doCheck=true ;;

        all) doCreate=true; doCheck=true ;;

        downloadExternalWeatherData) doExternalDownload=true ;;

        --reference=*) dirReferences="${1#*=}" ;;
        -ref|--reference) dirReferences="$2"; shift ;;

        --testRun=*) testRun="${1#*=}" ;;
        -t|--testRun) testRun="$2"; shift ;;

        --mode=*) withMode="${1#*=}" ;;
        -m|--mode) withMode="$2"; shift ;;

        --ntasks=*) nTasks="${1#*=}" ;;
        -n|-np) nTasks="$2"; shift ;;

        --jobs=*) nJobs="${1#*=}" ;;
        -j|--jobs) nJobs="$2"; shift ;;

        -h|--help) echo "$usage"; exit 0 ;;

        *) echo "Option \"$1\" is not implemented."; exit 1 ;;
    esac
    shift
done


# no action is equivalent to "all"
if [ "${doCleanTestRuns}" = "false" ] && \
    [ "${doCleanTests}" = "false" ] && \
    [ "${doCleanReference}" = "false" ] && \
    [ "${doCreate}" = "false" ] && \
    [ "${doCheck}" = "false" ] && \
    [ "${doExternalDownload}" = "false" ]; then

    doCreate=true
    doCheck=true
fi


#--- Expand a selection of test runs
# $1 Comma-separated positive numbers and ranges, e.g., "1-3,10";
#    or a negative number
#
# Print sorted, unique, comma-separated numbers, e.g., "1,2,3,10";
# or print "-1" (all test runs) for a negative number
# Return 1 if the selection is not valid
expandTestRuns() {
    local number='0*[1-9][0-9]*'
    local item=""
    local res=""

    if [[ "$1" =~ ^-[0-9]+$ ]]; then
        echo "-1"
        return 0
    fi

    if ! [[ "$1" =~ ^${number}(-${number})?(,${number}(-${number})?)*$ ]]; then
        return 1
    fi

    for item in ${1//,/ }; do
        # "10#": leading zeros do not indicate octal numbers
        if [ $((10#${item%-*})) -gt $((10#${item#*-})) ]; then
            return 1
        fi
        res+="$(seq $((10#${item%-*})) $((10#${item#*-})))"$'\n'
    done

    printf '%s' "${res}" | sort -n -u | paste -s -d , -
}

# sanity checks on inputs for "testRun" and "jobs"
if ! testRuns=$(expandTestRuns "${testRun}"); then
    echo "Provided option -t '""${testRun}""' is not a list of positive integers or ranges."
    exit 1
fi

if ! [[ "${nJobs}" =~ ^[1-9][0-9]*$ ]]; then
    echo "Provided option -j '""${nJobs}""' is not a positive integer."
    exit 1
fi


#------ CLEAN ------------------------------------------------------------------
if [ "${doCleanTestRuns}" = "true" ] || [ "${doCleanTests}" = "true" ]; then
    if [ "${testRuns}" != "-1" ]; then
        for k in ${testRuns//,/ }; do
            testRunTag=$(printf 'testRun-%02d__' "${k}")

            if [ "${doCleanTestRuns}" = "true" ]; then
                find "${dir_ncTestRuns}"/results/testRuns \
                    -iname "${testRunTag}*" -type d \
                    -exec rm -rf {} +
            fi

            if [ "${doCleanTests}" = "true" ]; then
                find "${dir_ncTestRuns}"/results/testRunsTemplates \
                    -iname "${testRunTag}*" -type d \
                    -exec rm -rf {} +
                find "${dir_ncTestRuns}"/results/testRuns \
                    -iname "${testRunTag}*" -type d \
                    -exec rm -rf {} +
            fi
        done
    else
        if [ "${doCleanTestRuns}" = "true" ]; then
            rm -rf "${dir_ncTestRuns}"/results/testRuns > /dev/null 2>&1
        fi

        if [ "${doCleanTests}" = "true" ]; then
            rm -rf "${dir_ncTestRuns}"/results/domainTemplates > /dev/null 2>&1
            rm -rf "${dir_ncTestRuns}"/results/testRuns > /dev/null 2>&1
            rm -rf "${dir_ncTestRuns}"/results/testRunsTemplates > /dev/null 2>&1
        fi
    fi
fi

if [ "${doCleanReference}" = "true" ]; then
    rm -rf "${dirRefDefaults}" > /dev/null 2>&1
fi


#------ DOWNLOAD EXTERNAL DATA -------------------------------------------------
if [ "${doExternalDownload}" = "true" ]; then
    echo $'\n'"Download data from external datasets ..."

    Rscript \
        "${dir_ncTestRuns}"/scripts/Rscript__ncTestRuns_00_downloadExternalWeatherData.R \
        --path-to-inWeather="${dir_ncTestRuns}"/data-raw/inWeather
fi

if [ ! "${doCreate}" = "true" ] && [ ! "${doCheck}" = "true" ]; then
    exit 0
fi


#------ FUNCTIONALITY ----------------------------------------------------------
#--- Check that Rscript is available
if ! command -v Rscript > /dev/null 2>&1 ; then
    echo "Error: R is not installed."
    exit 1
fi


#--- Check that existing SOILWAT2 has the required capabilities
# $1 SOILWAT2 (including path)
# $2 mode (nc|mpi)
#
# Return 0 if SOILWAT2 exists and if it has requested capabilities for the mode
# Return 1 otherwise
hasSW2() {
    local res=""
    local sw2="$1"
    local mode="$2"
    local status=1

    if [ -f "${sw2}" ]; then
        res=$(eval '"$sw2" -v' 2>&1)

        case "${mode}" in
            nc)
                if echo "$res" | grep -qE 'Capabilities:.*netCDF-c' && ! echo "$res" | grep -qE 'Capabilities:.*MPI' ; then
                    status=0
                fi
                ;;

            mpi)
                if echo "$res" | grep -qE 'Capabilities:.*MPI' ; then
                    status=0
                fi
                ;;

        esac
    fi

    return $status
}


#------ MAIN -------------------------------------------------------------------
echo $'\n'\
==================================================$'\n'\
"ncTestRuns"$'\n'\
==================================================

pCC="default"

if [ "${withMode}" = "mpi" ]; then
    myDir=$(dirname ${BASH_SOURCE[0]}) # directory of this script
    source "${myDir}/hasMPICC.sh"

    if has_mpicc ; then
        pCC="mpicc"
    fi
fi

if ! hasSW2 "${sw2}" "${withMode}"; then
    case "${withMode}" in
        nc)
            echo $'\n'"Compile nc-based SOILWAT2 ..."
            res=$(make CPPFLAGS=-DSWNC clean all)
            ;;

        mpi)
            echo $'\n'"Compile mpi-based SOILWAT2 ..."
            if [ "${pCC}" = "mpicc" ] ; then
                res=$(make CC=mpicc CPPFLAGS=-DSWMPI clean all)
            else
                res=$(make CPPFLAGS=-DSWMPI clean all)
            fi
            ;;

        *)
            echo "Error: SOILWAT2 with mode '""${withMode}""' is not implemented."
            exit 1
            ;;

    esac
fi

if ! hasSW2 "${sw2}" "${withMode}"; then
    echo "Error: SOILWAT2 lacks required capabilities."
    exit 1
fi


if [ "${dirReferences}" = "${dirRefDefaults}" ]; then
    argsReferences=(
        "${dir_ncTestRuns}"/scripts/Rscript__ncTestRuns_00_createReferenceRun.R
        --path-to-ncTestRuns="${dir_ncTestRuns}"
        --path-to-sw2="${sw2}"
        --swMode="${withMode}"
        --ntasks=1
        --path-to-references="${dirReferences}"
    )

    if ! missingReferences=$(Rscript "${argsReferences[@]}" --listMissing); then
        echo $'\n'"Failed to identify missing default reference runs ..."
        exit 1
    fi

    if [ -n "${missingReferences}" ]; then
        echo $'\n'"Run SOILWAT2 to create missing default reference runs:"
        echo "${missingReferences}"
        echo "Any other existing reference runs are kept" \
            "(use 'cleanReference' to re-create all)."
        make clean_example

        if ! Rscript "${argsReferences[@]}"; then
            echo $'\n'"Failed to create default reference runs ..."
            exit 1
        fi
    fi
fi

if [ -d "${dirReferences}" ]; then
    echo $'\n'"Values from '""${dirReferences}""' will be used as reference."
else
    echo $'\n'"Failed to locate reference output ..."
    exit 1
fi


if [ "${doCreate}" = "true" ]; then
    echo $'\n'"Create ncTestRuns ..."

    make clean_example

    if ! command -v ncks > /dev/null 2>&1 ; then
        echo "Error: cannot locate required tool ncks (NCO)."
        exit 1
    fi

    if ! command -v nccopy > /dev/null 2>&1 ; then
        echo "Error: cannot locate required tool nccopy (netCDF-C)."
        exit 1
    fi

    if ! Rscript \
        "${dir_ncTestRuns}"/scripts/Rscript__ncTestRuns_01_createTestRuns.R \
        --path-to-ncTestRuns="${dir_ncTestRuns}" \
        --path-to-sw2="${sw2}" \
        --swMode="${withMode}" \
        --testRuns="${testRuns}"; then

        echo $'\n'"Failed to create ncTestRuns ..."
        exit 1
    fi
fi


if [ "${doCheck}" = "true" ]; then
    Rscript \
        "${dir_ncTestRuns}"/scripts/Rscript__ncTestRuns_02_checkTestRuns.R \
        --path-to-ncTestRuns="${dir_ncTestRuns}" \
        --path-to-sw2="${sw2}" \
        --swMode="${withMode}" \
        --ntasks="${nTasks}" \
        --path-to-references="${dirReferences}" \
        --testRuns="${testRuns}" \
        --jobs="${nJobs}"
fi


echo $'\n'$'\n'\
--------------------------------------------------$'\n'\
"Complete!"$'\n'\
--------------------------------------------------$'\n'
