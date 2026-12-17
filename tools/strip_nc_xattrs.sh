#!/bin/bash

# Remove macOS extended attributes from netCDF files
#
# run as `./tools/strip_nc_xattrs.sh [PATH ...]`
#   PATH: files or directories (searched recursively for `*.nc`);
#         default: `tests/example/`
#
# Why: a netCDF-c bug reads past the end of a heap buffer if a netCDF-4/HDF5
# file carries an extended attribute whose value is not NUL-terminated,
# e.g., `com.apple.quarantine` (written by Git GUIs such as Sourcetree or by
# downloads). AddressSanitizer builds (`bin_debug_severe`, `bin_sanitizer`,
# `test_severe`, `test_sanitizer`) then abort with a heap-buffer-overflow
# (`strstr` called from `NC_infermodel`) when SOILWAT2 opens the file.
# SOILWAT2 code is not involved; builds without sanitizers usually run.
#
# The bug (netCDF-c 4.9.3, 4.10.x; `libdispatch/dinfermodel.c`):
# `nc_open()` -> `NC_infermodel()` -> `isdaoscontainer()` lists all
# extended attributes of an HDF5 file and, for each, allocates exactly the
# length of its value, `calloc(1, xlen)`, reads the value with `getxattr()`,
# and searches it with `strstr(xvalue, ".daos")`. Attribute values are byte
# strings without a terminating NUL, so `strstr()` reads beyond the buffer.
# (The loop also leaks `xvalue` for every attribute but the last.)
#
# Note: `com.apple.macl` is protected by macOS and cannot be removed here;
# this is reported but does not stop the script.
#
# Future adaptation for Linux
# The netCDF bug also exists on Linux (any system with `sys/xattr.h`; not
# Windows). Downloads can carry text attributes such as `user.xdg.origin.url`
# (written by Chrome/Chromium, `curl --xattr`, `wget`), which would trigger the
# same overflow. Files checked out by git carry no such attributes. If needed,
# a Linux branch should remove only `user.*` attributes (`getfattr`/`setfattr`
# from the `attr` package, which is not always installed) and never `security.*`
# (e.g., SELinux contexts), `system.*` (ACLs), or `trusted.*`, because removing
# them requires root and can break file access.

if [ "$(uname -s)" != "Darwin" ]; then
    echo "Nothing to do: extended attributes are removed only on macOS."
    exit 0
fi

if [ $# -eq 0 ]; then
    set -- "tests/example"
fi

nFiles=0
nStripped=0
nRemaining=0

while IFS= read -r -d '' ncFile; do
    nFiles=$((nFiles + 1))

    if [ -z "$(xattr "$ncFile")" ]; then
        continue
    fi

    # Delete attributes one by one: `xattr -c` stops at a protected attribute
    while IFS= read -r xname; do
        xattr -d "$xname" "$ncFile" 2>/dev/null
    done < <(xattr "$ncFile")

    xleft="$(xattr "$ncFile" | tr '\n' ' ')"
    if [ -z "$xleft" ]; then
        nStripped=$((nStripped + 1))
    else
        nRemaining=$((nRemaining + 1))
        echo "Could not remove from '${ncFile}': ${xleft}"
    fi
done < <(find "$@" -type f -name '*.nc' -print0)

echo "netCDF files: ${nFiles}; stripped: ${nStripped};" \
    "with protected attributes left: ${nRemaining}"
