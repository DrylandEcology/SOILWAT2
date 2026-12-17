#!/bin/bash

#------ . ------
# Find clang-tidy, preferably the version that the code is checked against
#
# Different versions of clang-tidy report different issues (newer versions add
# checks). We use the version of the github action workflow
# `.github/workflows/clang-tidy-check.yml`, i.e., v18 of `ubuntu-24.04`.
#
# Run this script with `tools/findClangTidy.sh`
# It prints the name (or path) of clang-tidy and returns 0;
# it prints nothing on standard output and returns 1 if none is available.
#
# Search order
#   1) environment variable `CLANG_TIDY` (name or path), if set
#   2) the preferred version
#   3) the closest newer version
#   4) the oldest supported version
#
# Each version is looked for under the names and locations used by
#   * `clang-tidy` on the `PATH`, e.g., cygwin, conda, environment modules of
#     HPC systems, default version of a linux distribution
#   * linux distributions, e.g., `clang-tidy-18` or `/usr/lib/llvm-18/bin/`
#     (debian, ubuntu), `/usr/lib64/llvm18/bin/` (fedora)
#   * macOS: macports (`clang-tidy-mp-18`), homebrew (`opt/llvm@18/bin/`)
#------ . ------

preferredVersion=18
oldestVersion=17
newestVersion=40


# Print the major version of clang-tidy; nothing if it does not work
# The output differs among systems, e.g., "LLVM version 18.1.8",
# "Ubuntu LLVM version 18.1.3", "Homebrew LLVM version 18.1.8"
# $1 Name or path of clang-tidy
clang_tidy_version() {
    command -v "$1" > /dev/null 2>&1 || return 1
    "$1" --version 2> /dev/null | \
        sed -n 's/.*version \([0-9][0-9]*\).*/\1/p' | head -n 1
}


# Print name or path of clang-tidy with a specific major version
# $1 Major version
# $2 Major version of `clang-tidy` on the PATH (may be empty)
find_clang_tidy_version() {
    local version="$1"
    local name=""

    if [ "$2" = "${version}" ]; then
        echo "clang-tidy"
        return 0
    fi

    for name in \
        "clang-tidy-${version}" \
        "clang-tidy-mp-${version}" \
        "clang-tidy${version}" \
        "/usr/lib/llvm-${version}/bin/clang-tidy" \
        "/usr/lib64/llvm${version}/bin/clang-tidy" \
        "${HOMEBREW_PREFIX:-/opt/homebrew}/opt/llvm@${version}/bin/clang-tidy" \
        "/usr/local/opt/llvm@${version}/bin/clang-tidy" \
        "/home/linuxbrew/.linuxbrew/opt/llvm@${version}/bin/clang-tidy"
    do
        if [ "$(clang_tidy_version "${name}")" = "${version}" ]; then
            echo "${name}"
            return 0
        fi
    done

    return 1
}


#--- Selected by user
if [ -n "${CLANG_TIDY}" ]; then
    if [ -z "$(clang_tidy_version "${CLANG_TIDY}")" ]; then
        echo "CLANG_TIDY='${CLANG_TIDY}' is not a working clang-tidy." >&2
        exit 1
    fi

    echo "${CLANG_TIDY}"
    exit 0
fi


#--- Search
defaultVersion=$(clang_tidy_version "clang-tidy")

version="${preferredVersion}"
while [ "${version}" -le "${newestVersion}" ]; do
    find_clang_tidy_version "${version}" "${defaultVersion}" && exit 0
    version=$((version + 1))
done

version=$((preferredVersion - 1))
while [ "${version}" -ge "${oldestVersion}" ]; do
    find_clang_tidy_version "${version}" "${defaultVersion}" && exit 0
    version=$((version - 1))
done

echo "No clang-tidy version ${oldestVersion} or later found." >&2
exit 1
