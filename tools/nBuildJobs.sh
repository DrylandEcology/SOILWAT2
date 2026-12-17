#!/bin/bash

# Determine the number of parallel jobs to compile SOILWAT2, i.e., `make -j`
#
# Prints the first available of
#   1. environment variable `SW2_BUILD_JOBS` (explicit choice, not capped)
#   2. `SLURM_CPUS_ON_NODE`: processors allocated on the current node by slurm
#      (not `SLURM_NTASKS`, which counts mpi tasks, possibly on several nodes)
#   3. number of processors that are online
#   4. 1
# Values of 2. and 3. are capped because more jobs hardly reduce build time
n_build_jobs() {
    local maxJobs=8
    local n="${SW2_BUILD_JOBS}"

    if [ -n "${n}" ]; then
        echo "${n}"
        return 0
    fi

    n="${SLURM_CPUS_ON_NODE:-$(getconf _NPROCESSORS_ONLN 2> /dev/null)}"

    # not a positive integer, e.g., `getconf` is not available
    [[ "${n}" =~ ^[1-9][0-9]*$ ]] || n=1

    echo "$((n > maxJobs ? maxJobs : n))"
}
