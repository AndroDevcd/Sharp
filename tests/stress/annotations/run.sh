#!/bin/bash
# ANNOTATION STRESS: thousands of classes, every one with annotated fields and functions.
#
#   tests/stress/annotations/run.sh
#       SHARP=<the runtime>  COMPILER=<the compiled compiler>  LIBRARY=<the standard library folder>
#       OUT=<a folder for what is generated and built>   CLASSES=<how many classes>
#       (defaults: ~/sharp_work/sharp_dev/sharp, ~/sharp_work/out/boot/sharpc_boot,
#        ~/sharp_work/stdlib, ~/sharp_work/out/annotation_stress, 5000)
#
# generate.sharp (a Sharp program) writes two programs with the same classes: one with seven
# annotations on each class - text, numbers, bool, a decimal and an enum for values, by position
# and by name, defaults used and not - and one without any. Both are built with -eager.
#
# WHAT MUST HOLD: the annotated program compiles, and when it runs it reads every annotation of
# every class back through std.reflect and finds each one as it was written ("wrong 0").
#
# WHAT IS MEASURED, and printed for a reader (no number fails the test): how long each program
# takes to compile, how long each takes to start (the best of five runs that return at the top of
# `main`: the difference is what putting the annotations on costs before `main`), and the most
# memory each uses doing that.
HERE="$(cd "$(dirname "$0")" && pwd)"
SHARP=${SHARP:-${SHARP_WORK:-$HOME/sharp_work}/sharp_dev/sharp}
COMPILER=${COMPILER:-${SHARP_WORK:-$HOME/sharp_work}/out/boot/sharpc_boot}
LIBRARY=${LIBRARY:-${SHARP_WORK:-$HOME/sharp_work}/stdlib}
OUT=${OUT:-${SHARP_WORK:-$HOME/sharp_work}/out/annotation_stress}
CLASSES=${CLASSES:-5000}
rm -rf "$OUT"; mkdir -p "$OUT"

failed=0
fail() { failed=1; echo "FAIL  $1"; shift; for line in "$@"; do echo "        $line"; done; }
now_ms() { date +%s%3N; }

# ---- the generator
if ! timeout -s KILL 300 "$SHARP" "$COMPILER" -L "$LIBRARY" "$HERE/generate.sharp" -o "$OUT/generate" > "$OUT/generate.txt" 2>&1 \
        || [ ! -f "$OUT/generate" ]; then
    fail "the generator does not compile" "$(grep -A4 "^error" "$OUT/generate.txt" | head -12)"
    echo "annotation stress: FAILED"; exit 1
fi
"$SHARP" "$OUT/generate" "$CLASSES" "$OUT/annotated.sharp" > /dev/null 2>&1
"$SHARP" "$OUT/generate" "$CLASSES" "$OUT/plain.sharp" plain > /dev/null 2>&1
if [ ! -s "$OUT/annotated.sharp" ] || [ ! -s "$OUT/plain.sharp" ]; then
    fail "the generator wrote no program"
    echo "annotation stress: FAILED"; exit 1
fi

# ---- compile both
compile() {     # name -> its milliseconds in $compile_ms; fails the test when no executable comes out
    started=$(now_ms)
    timeout -s KILL 1800 "$SHARP" "$COMPILER" -eager -L "$LIBRARY" "$OUT/$1.sharp" -o "$OUT/$1" > "$OUT/$1.compile.txt" 2>&1
    compile_ms=$(( $(now_ms) - started ))
    if [ ! -f "$OUT/$1" ]; then
        fail "the $1 program does not compile" "$(grep -A6 "^error" "$OUT/$1.compile.txt" | head -16)" "$(tail -2 "$OUT/$1.compile.txt")"
    fi
}
compile plain;     plain_compile=$compile_ms
compile annotated; annotated_compile=$compile_ms
[ $failed = 1 ] && { echo "annotation stress: FAILED"; exit 1; }

# ---- every annotation reads back
out=$(timeout -s KILL 900 "$SHARP" "$OUT/annotated" 2>&1 | grep -v "^Executed in\|^vm exiting\|^$")
if ! echo "$out" | grep -q "^classes $CLASSES wrong 0$"; then
    fail "the annotations do not read back as written" "$(echo "$out" | tail -6)"
fi

# ---- start-up: the best of five, and the most memory
startup() {     # name -> $start_ms, $memory_kb
    start_ms=999999; memory_kb=0
    for round in 1 2 3 4 5; do
        started=$(now_ms)
        kb=$( { /usr/bin/time -f "%M" "$SHARP" "$OUT/$1" start > /dev/null 2>"$OUT/time.txt"; tail -1 "$OUT/time.txt"; } 2>/dev/null )
        took=$(( $(now_ms) - started ))
        [ "$took" -lt "$start_ms" ] && start_ms=$took
        case "$kb" in ''|*[!0-9]*) ;; *) [ "$kb" -gt "$memory_kb" ] && memory_kb=$kb ;; esac
    done
}
startup plain;     plain_start=$start_ms;     plain_memory=$memory_kb
startup annotated; annotated_start=$start_ms; annotated_memory=$memory_kb

annotations=$(( CLASSES * 6 + CLASSES / 2 ))
echo "                     without annotations    with annotations ($annotations on $CLASSES classes)"
echo "  compile            $(printf '%8s' $plain_compile) ms            $(printf '%8s' $annotated_compile) ms"
echo "  start-up           $(printf '%8s' $plain_start) ms            $(printf '%8s' $annotated_start) ms"
echo "  memory at start    $(printf '%8s' $plain_memory) KB            $(printf '%8s' $annotated_memory) KB"
if [ $failed = 1 ]; then echo "annotation stress: FAILED"; exit 1; fi
echo "annotation stress: OK ($CLASSES classes, every annotation read back as written)"
