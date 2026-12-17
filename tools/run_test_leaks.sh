#!/bin/bash

# run as `./tools/run_test_leaks.sh`
# note: consider cleaning previous build artifacts, e.g., `make clean_build`

# or via makefile
# run as `CC=clang make clean test_leaks`

# Exclusions: see `leaks_exclusions.sh`
# Exit status of `leaks` is 0 if no leaks remain after exclusions

myDir=$(dirname "${BASH_SOURCE[0]}") # directory of this script
source "${myDir}/leaks_exclusions.sh"

SW2_RUN_PREFIX="leaks -quiet ${SW2_LEAKS_EXCLUDE} -atExit --" \
MallocStackLogging=1 MallocStackLoggingNoCompact=1 MallocScribble=1 MallocPreScribble=1 MallocCheckHeapStart=0 MallocCheckHeapEach=0 \
    "${myDir}/run_test.sh" "$@"
