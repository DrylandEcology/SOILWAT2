#!/bin/bash

# Evaluate if a compiler produces working programs with sanitizers
#
# The runtime library of AddressSanitizer may be incompatible with the
# operating system, e.g., programs hang before `main()` on recent versions of
# macOS (since about 26.4) if compiled by clang < 22.1.3 (version numbers of
# Apple clang differ) or by gcc 15 from macports; see
# https://github.com/llvm/llvm-project/issues/200447
#
# Sanitizers may also be unavailable, e.g., on cygwin or if their runtime
# libraries are not installed; then, the test program does not compile.

# Compile a minimal program with sanitizers and run it
# $1 Compiler, e.g., clang, g++, or mpicc; a single command without arguments,
#    i.e., "ccache gcc" or "gcc -m64" are reported as not working
# $2 (optional) Maximum number of seconds that the program may run
# Return 0 if the program succeeds; 1 if compilation or execution fails
# (including if the program hangs)
#
# The program is created in a temporary directory. If that directory does not
# allow execution (mount option `noexec`, e.g., on some HPC systems), then
# sanitizers are reported as not working; set `TMPDIR` to another directory.
has_working_sanitizer() {
    local compiler="$1"
    local maxSeconds="${2:-10}"
    local dir="" pid="" i="" status=1

    command -v "${compiler}" > /dev/null 2>&1 || return 1

    dir=$(mktemp -d) || return 1
    echo 'int main(void) { return 0; }' > "${dir}/test.c"

    # `-Wno-deprecated`: C++ compilers may warn about C code
    if "${compiler}" -Wno-deprecated -fsanitize=undefined -fsanitize=address \
        "${dir}/test.c" -o "${dir}/test" > /dev/null 2>&1
    then
        "${dir}/test" > /dev/null 2>&1 &
        pid=$!

        for ((i = 0; i < 10 * maxSeconds; i++)); do
            kill -0 "${pid}" 2> /dev/null || break
            sleep 0.1
        done

        # no effect if the program has finished
        kill -KILL "${pid}" 2> /dev/null
        wait "${pid}" 2> /dev/null
        status=$?
    fi

    rm -f "${dir}/test.c" "${dir}/test"
    rmdir "${dir}" 2> /dev/null

    [ "${status}" -eq 0 ]
}


# Find a C compiler of type clang with working sanitizers
# Considers `clang` and then versioned names used by macports and linux
# distributions (newest first)
# Prints the name of the first one with working sanitizers and returns 0;
# otherwise, returns 1 and prints the name of the first one that is installed
# (nothing if clang is not installed)
find_clang() {
    local version="" name="" installed=""
    local -a names=("clang")

    for ((version = 40; version >= 15; version--)); do
        names+=("clang-mp-${version}" "clang-${version}")
    done

    for name in "${names[@]}"; do
        command -v "${name}" > /dev/null 2>&1 || continue

        if has_working_sanitizer "${name}" ; then
            echo "${name}"
            return 0
        fi

        installed="${installed:-${name}}"
    done

    echo "${installed}"
    return 1
}
