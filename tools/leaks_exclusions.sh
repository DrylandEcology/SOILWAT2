#!/bin/bash

# Sourced by `run_bin_leaks.sh` and `run_test_leaks.sh`
# Sets `SW2_LEAKS_EXCLUDE`: arguments `--exclude=SYMBOL` for macOS `leaks`
# (`-exclude SYMBOL` and `--exclude SYMBOL` fail); `leaks` excludes leaks
# whose allocation stack contains the symbol.
#
#   * NC_infermodel: netCDF-C (seen with v4.10.1) does not free a small
#     allocation made during `nc_open()`
#   * Open MPI runtime (seen with v5.0.11 on macOS) does not free allocations
#     made in `MPI_Init()`, even after `MPI_Finalize()`; only occur in mpi
#     mode:
#       - PMIx: PMIx_Value_create, pmix_rte_init, pmix_bfrop_tma_kval_new,
#         pmix_pointer_array_init, get_data
#       - interfaces: if_bsdx_open, getifaddrs
#       - tcp transport (two or more tasks): mca_btl_tcp_proc_create,
#         opal_reachable_allocate
#       - component names (two or more tasks): mca_base_component_to_string
#       - MPI-IO (OMPIO; parallel netCDF output with two or more compute
#         tasks): mca_common_ompio_set_aggregator_props,
#         mca_common_ompio_base_file_read_all

SW2_LEAKS_EXCLUDE=""
for sym in \
    NC_infermodel \
    PMIx_Value_create pmix_rte_init pmix_bfrop_tma_kval_new \
    pmix_pointer_array_init get_data \
    if_bsdx_open getifaddrs \
    mca_btl_tcp_proc_create opal_reachable_allocate \
    mca_base_component_to_string \
    mca_common_ompio_set_aggregator_props \
    mca_common_ompio_base_file_read_all
do
    SW2_LEAKS_EXCLUDE="${SW2_LEAKS_EXCLUDE} --exclude=${sym}"
done
