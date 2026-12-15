#!/bin/bash

#-------------------------------------------------------------------------------
# Find clang-tidy (set environment variable `CLANG_TIDY` to use a specific one);
# the makefile uses the exported variable
myDir=$(dirname "${BASH_SOURCE[0]}") # directory of this script

if ! CLANG_TIDY=$("${myDir}/findClangTidy.sh"); then
    exit 1
fi
export CLANG_TIDY

ctv=$("${CLANG_TIDY}" --version | sed -n 's/.*version \([0-9][0-9.]*\).*/\1/p' | head -n 1)
echo "Use '${CLANG_TIDY}' (version ${ctv})"

if [ "${ctv%%.*}" != "18" ]; then
    echo "Note: the github action workflow uses version 18;" \
        "other versions may report different issues."
fi


#-------------------------------------------------------------------------------
process_clangtidy_results() {
    local status="$1"
    local res="$2"

    if [ $status -eq 0 ]; then
        # success: clang-tidy found no check failures
        return 0
    else
        # failure: clang-tidy produced check output
        echo "$res"
        exit 1
    fi
}


#-------------------------------------------------------------------------------

echo $'\n'\
--------------------------------------------------$'\n'\
"Tidy text-based SOILWAT2"$'\n'\
--------------------------------------------------

res=$(make CPPFLAGS='-DSWTXT -DSWDEBUG' tidy-bin 2>/dev/null)
status=$?
process_clangtidy_results $status "$res"


echo $'\n'\
--------------------------------------------------$'\n'\
"Tidy nc-based SOILWAT2"$'\n'\
--------------------------------------------------

res=$(make CPPFLAGS='-DSWNC -DSWDEBUG' tidy-bin 2>/dev/null)
status=$?
process_clangtidy_results $status "$res"


echo $'\n'\
--------------------------------------------------$'\n'\
"Tidy mpi-based SOILWAT2"$'\n'\
--------------------------------------------------

if command -v mpicc > /dev/null 2>&1 ; then
    # `-show` is understood by Open MPI, MPICH, and Intel MPI
    mpiFlags=$(mpicc -show 2>/dev/null | tr ' ' '\n' | grep '^-[ID]' | tr '\n' ' ')
    res=$(make CPPFLAGS='-DSWMPI -DSWDEBUG' CFLAGS="${mpiFlags}" tidy-mpi 2>/dev/null)
    status=$?
    process_clangtidy_results $status "$res"
else
    echo "Skip clang-tidy with mpicc."
fi


echo $'\n'\
--------------------------------------------------$'\n'\
"Tidy SOILWAT2 library for rSOILWAT2"$'\n'\
--------------------------------------------------

res=$(make CPPFLAGS='-DRSOILWAT' CFLAGS='-Iexternal/Rmock' tidy-bin 2>/dev/null)
status=$?
process_clangtidy_results $status "$res"


echo $'\n'\
--------------------------------------------------$'\n'\
"Tidy SOILWAT2 library for STEPWAT2"$'\n'\
--------------------------------------------------

res=$(make CPPFLAGS='-DSTEPWAT' tidy-bin 2>/dev/null)
status=$?
process_clangtidy_results $status "$res"


# Flags that enable optional test code
test_extra_flags='-DSW2_SpinupEvaluation -DSW2_PET_Test__petfunc_by_temps -DSW2_SolarPosition_Test__hourangles_by_lat_and_doy -DSW2_SolarPosition_Test__hourangles_by_lats'

echo $'\n'\
--------------------------------------------------$'\n'\
"Tidy text-based SOILWAT2 tests with all extra flags"$'\n'\
--------------------------------------------------

res=$(make CPPFLAGS="${test_extra_flags}" tidy-test 2>/dev/null)
status=$?
process_clangtidy_results $status "$res"


# nc mode without the extra flags:
# running clang-tidy in nc-mode with the extra flags is currently not worth
# the time because the optional test code that is enabled by the extra flags
# has currently no nc-specific code that is not already checked without
# the extra flags
echo $'\n'\
--------------------------------------------------$'\n'\
"Tidy nc-based SOILWAT2 tests"$'\n'\
--------------------------------------------------

res=$(make CPPFLAGS='-DSWNC' tidy-test 2>/dev/null)
status=$?
process_clangtidy_results $status "$res"


#-------------------------------------------------------------------------------
