#!/bin/bash
# Runs the I/O benchmarks and writes one line per test to a results file:
#     name | input | checked output | seconds | peak memory (MB)
#
#   run.sh <label> [compiler options...]
#
#   run.sh plain            Sharp, compiled as is
#   run.sh O -O             Sharp, compiled with the bytecode optimizer
#   run.sh c                the C programs next to the Sharp ones: what the same work costs without a runtime
#
# The tests:
#     fileio    writes a large text file whole and reads it back whole, again and again
#
# Each program writes its file in the folder it runs in (its build folder), so the disk is the one OUT is on.
#
# Environment:
#   SHARPC, SHARP    the compiler and the runtime          (default: sharpc, sharp)
#   LIB, LIB_FLAG    a standard library to build with instead of the installed one (default: none, -stdlib)
#   OUT              where executables and results go      (default: ./out)
#   SHARPC_FLAGS     compiler options for every Sharp build (default -j 1)
#   SHARP_FLAGS      runtime options for every Sharp run    (default -mem 2800mb)
#   SOURCES          a folder of Sharp programs, <name>.sharp, to build instead of the ones here
#                    (an older version of Sharp, written in its own dialect)
#   C_BUILD          how the C programs are built           (default gcc -O3 -march=native)
#   FILEIO_MEGABYTES, FILEIO_ROUNDS   the fileio test       (default 16 and 10)
#   RUNS             runs of each test; the best counts      (default 1)
#   TIMEOUT          seconds one run may take              (default 3600)
#
# "seconds" is the time the program measures around the work itself.
HERE=$(cd "$(dirname "$0")" && pwd)
LABEL=${1:-plain}; shift
FLAGS="$*"
SHARPC=${SHARPC:-sharpc}
SHARP=${SHARP:-sharp}
LIB=${LIB:-}
LIB_FLAG=${LIB_FLAG:--stdlib}
OUT=${OUT:-$HERE/out}
SHARPC_FLAGS=${SHARPC_FLAGS--j 1}
SHARP_FLAGS=${SHARP_FLAGS--mem 2800mb}
C_BUILD=${C_BUILD:-gcc -O3 -march=native}
FILEIO_MEGABYTES=${FILEIO_MEGABYTES:-16}
FILEIO_ROUNDS=${FILEIO_ROUNDS:-10}
RUNS=${RUNS:-1}
TIMEOUT=${TIMEOUT:-3600}
RESULTS=$OUT/results_$LABEL.txt
mkdir -p "$OUT/$LABEL"
: > "$RESULTS"

build() {   # $1 = name
    rm -f "$OUT/$LABEL/$1"
    if [ "$LABEL" = c ]; then
        $C_BUILD "$HERE/$1.c" -o "$OUT/$LABEL/$1" -lm > "$OUT/$LABEL/$1.compile.txt" 2>&1
    else
        local src="$HERE/$1.sharp"
        [ -n "$SOURCES" ] && src="$SOURCES/$1.sharp"
        [ -f "$src" ] || { echo "$1: none in $SOURCES"; return 1; }
        $SHARPC "$src" $SHARPC_FLAGS -o "$OUT/$LABEL/$1" ${LIB:+$LIB_FLAG "$LIB"} $FLAGS > "$OUT/$LABEL/$1.compile.txt" 2>&1
    fi
    [ -f "$OUT/$LABEL/$1" ] || { echo "$1 did not compile, see $OUT/$LABEL/$1.compile.txt"; return 1; }
}

run() {     # $1 = test name, $2 = input description, rest = arguments
    local name=$1 input=$2; shift 2
    local log="$OUT/$LABEL/$name.out.txt" best="" peak="" output=""
    for i in $(seq "$RUNS"); do
        if [ "$LABEL" = c ]; then
            ( cd "$OUT/$LABEL" && timeout -s KILL "$TIMEOUT" /usr/bin/time -f "peak_kb %M" "$OUT/$LABEL/$name" "$@" ) > "$log" 2>&1
        else
            ( cd "$OUT/$LABEL" && timeout -s KILL "$TIMEOUT" /usr/bin/time -f "peak_kb %M" $SHARP $SHARP_FLAGS "$OUT/$LABEL/$name" "$@" ) > "$log" 2>&1
        fi
        local seconds=$(grep '^time: ' "$log" | tail -1 | cut -d' ' -f2)
        [ -n "$seconds" ] || { best=""; break; }
        if [ -z "$best" ] || awk "BEGIN { exit !($seconds < $best) }"; then
            best=$seconds
            peak=$(grep '^peak_kb ' "$log" | tail -1 | cut -d' ' -f2)
            output=$(grep -v '^time: \|^peak_kb \|^$' "$log" | head -2 | tr '\n' ' ' | cut -c1-110)
        fi
    done
    echo "$name | $input | $output| ${best:-FAILED} | $(( ${peak:-0} / 1024 ))" | tee -a "$RESULTS"
}

if build fileio; then run fileio "$FILEIO_MEGABYTES MB x $FILEIO_ROUNDS" "$FILEIO_MEGABYTES" "$FILEIO_ROUNDS"
else echo "fileio | did not build | | FAILED | 0" >> "$RESULTS"; fi
echo "done" >> "$RESULTS"
