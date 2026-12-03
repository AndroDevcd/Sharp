#!/bin/bash
# Runs the whole benchmark set once and writes one line per test to a results
# file:   name | input | checked output | seconds | peak memory (MB)
#
#   run.sh <label> [compiler options...]
#
#   run.sh plain            Sharp, compiled as is
#   run.sh O -O             Sharp, compiled with the bytecode optimizer
#   run.sh c                the C programs next to the Sharp ones (gcc -O3): what the same work
#                           costs without a runtime. The json input must be there already
#                           (a Sharp run makes it).
#
# Environment:
#   SHARPC, SHARP    the compiler and the runtime          (default: sharpc, sharp)
#   LIB              a standard library to build with instead of the installed one (-stdlib; default: none)
#   OUT              where executables and results go      (default: ./out)
#   SHARPC_FLAGS     compiler options for every Sharp build (default -j 1)
#   SHARP_FLAGS      runtime options for every Sharp run    (default -mem 2800mb)
#   RUNTIME_FLAGS    extra runtime options, e.g. -nojit
#   LIB_FLAG         how LIB is given to the compiler       (default -stdlib)
#   SOURCES          a folder of Sharp programs, <name>.sharp (bf, base64, json, matmul, primes), to build
#                    instead of the ones here (an older version of Sharp, written in its own dialect)
#   C_BUILD          how the C programs are built           (default gcc -O3 -march=native)
#   JSON_ENTRIES     entries in the json input             (default 131072, a quarter of the original
#                    524288: a Sharp string took 16 bytes per character when this was written, and
#                    the full 115 MB file needed more memory than the 3 GB it was measured with)
#   BASE64_BYTES, BASE64_TIMES   the base64 test: string size and tries (default 131072 and 8192)
#   MATMUL_SIZE      the size of the matrices                (default 1500)
#   PRIMES_UP_TO, PRIMES_PREFIX  the primes test        (default 5000000 and 32338, as in the original)
#   TIMEOUT          seconds one run may take              (default 3600)
#   ONLY             run just one test (bench.b, mandel.b, base64, json, matmul, primes)
#
# "seconds" is the time the program measures around the work itself, as in the
# original benchmark: reading input and the self test are not counted.
HERE=$(cd "$(dirname "$0")" && pwd)
LABEL=${1:-plain}; shift
FLAGS="$*"
SHARPC=${SHARPC:-sharpc}
SHARP=${SHARP:-sharp}
LIB=${LIB:-}
OUT=${OUT:-$HERE/out}
JSON_ENTRIES=${JSON_ENTRIES:-131072}
JSON_FILE=${JSON_FILE:-/tmp/sharp_bench_$JSON_ENTRIES.json}
PRIMES_UP_TO=${PRIMES_UP_TO:-5000000}
PRIMES_PREFIX=${PRIMES_PREFIX:-32338}
BASE64_BYTES=${BASE64_BYTES:-131072}
BASE64_TIMES=${BASE64_TIMES:-8192}
MATMUL_SIZE=${MATMUL_SIZE:-1500}
SHARPC_FLAGS=${SHARPC_FLAGS--j 1}
SHARP_FLAGS=${SHARP_FLAGS--mem 2800mb}
LIB_FLAG=${LIB_FLAG:--stdlib}
C_BUILD=${C_BUILD:-gcc -O3 -march=native}
TIMEOUT=${TIMEOUT:-3600}
RESULTS=$OUT/results_$LABEL.txt
mkdir -p "$OUT/$LABEL"
: > "$RESULTS"

build() {   # $1 = source (without its ending), $2 = name
    rm -f "$OUT/$LABEL/$2"
    if [ "$LABEL" = c ]; then
        [ -f "$HERE/$1.c" ] || return 0         # (a helper that only Sharp has: generate_json)
        $C_BUILD "$HERE/$1.c" -o "$OUT/$LABEL/$2" -lm > "$OUT/$LABEL/$2.compile.txt" 2>&1
    else
        local src="$HERE/$1.sharp"
        if [ -n "$SOURCES" ]; then
            src="$SOURCES/$2.sharp"
            [ -f "$src" ] || { echo "$2: none in $SOURCES"; return 1; }
        fi
        $SHARPC "$src" $SHARPC_FLAGS -o "$OUT/$LABEL/$2" ${LIB:+$LIB_FLAG "$LIB"} $FLAGS > "$OUT/$LABEL/$2.compile.txt" 2>&1
    fi
    [ -f "$OUT/$LABEL/$2" ] || { echo "$2 did not compile, see $OUT/$LABEL/$2.compile.txt"; return 1; }
}

run() {     # $1 = test name, $2 = input description, $3 = executable, rest = arguments
    local name=$1 input=$2 exe=$3; shift 3
    [ -n "$ONLY" ] && [ "$ONLY" != "$name" ] && return
    local log="$OUT/$LABEL/$name.out.txt"
    # (a program may read its input as `test.json` in the folder it runs in, as json.sharp does now:
    #  it runs inside its build folder, where that name is the input)
    [ "$name" = json ] && ln -sf "$JSON_FILE" "$OUT/$LABEL/test.json"
    if [ "$LABEL" = c ]; then
        ( cd "$OUT/$LABEL" && timeout -s KILL "$TIMEOUT" /usr/bin/time -f "peak_kb %M" "$OUT/$LABEL/$exe" "$@" ) > "$log" 2>&1
    else
        ( cd "$OUT/$LABEL" && timeout -s KILL "$TIMEOUT" /usr/bin/time -f "peak_kb %M" $SHARP $SHARP_FLAGS $RUNTIME_FLAGS "$OUT/$LABEL/$exe" "$@" ) > "$log" 2>&1
    fi
    local seconds=$(grep '^time: ' "$log" | tail -1 | cut -d' ' -f2)
    local peak=$(grep '^peak_kb ' "$log" | tail -1 | cut -d' ' -f2)
    local output=$(grep -v '^time: \|^peak_kb \|^$\|^Executed in\|^vm exiting' "$log" | head -2 | tr '\n' ' ' | cut -c1-110)
    echo "$name | $input | $output| ${seconds:-FAILED} | $(( ${peak:-0} / 1024 ))" | tee -a "$RESULTS"
}

build brainfuck/bf bf
build base64/base64 base64
build json/json json
build json/generate_json generate_json
build matmul/matmul matmul
build primes/primes primes

if [ ! -f "$JSON_FILE" ] && { [ -z "$ONLY" ] || [ "$ONLY" = "json" ]; }; then
    if [ "$LABEL" = c ]; then echo "the json input $JSON_FILE is not there: run the Sharp set first (it makes it)"
    else $SHARP -mem 1gb "$OUT/$LABEL/generate_json" "$JSON_FILE" "$JSON_ENTRIES" > /dev/null 2>&1; fi
fi

run bench.b  "bench.b"                       bf "$HERE/brainfuck/bench.b"
run mandel.b "mandel.b"                      bf "$HERE/brainfuck/mandel.b"
run base64   "$BASE64_BYTES bytes x $BASE64_TIMES"   base64 "$BASE64_BYTES" "$BASE64_TIMES"
run json     "$JSON_ENTRIES entries"         json "$JSON_FILE"
run matmul   "$MATMUL_SIZE x $MATMUL_SIZE"          matmul "$MATMUL_SIZE"
run primes   "up to $PRIMES_UP_TO, prefix $PRIMES_PREFIX"   primes "$PRIMES_UP_TO" "$PRIMES_PREFIX"
echo "done" >> "$RESULTS"
