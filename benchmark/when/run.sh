#!/bin/bash
# CHOICES BETWEEN MANY WAYS against C: `when` over numbers - 40 values in a row, 8 in a
# row, 32 far apart, groups, an enum, words, classes, an `if` chain (make_sources.py lists
# them) - each run 25 million times, once on numbers the
# processor cannot guess ("mixed") and once on numbers that stay the same for a while
# ("steady"). The time of ONE `when` is printed, in hundredths of a nanosecond, with a check
# number that must be the same for a line in Sharp and in C.
#
#   bash benchmark/when/run.sh              Sharp as it is installed (sharp, sharpc on the PATH)
#   SHARP=<vm> SHARPC="<vm> <compiler>" bash benchmark/when/run.sh      the ones named
#
# Sharp is run built plain and built with -O; C is built with gcc -O2. The two sources are
# written by make_sources.py.
HERE="$(cd "$(dirname "$0")" && pwd)"
WORK="${WORK:-$HOME/sharp_work/when_bench}"
SHARP="${SHARP:-sharp}"
SHARPC="${SHARPC:-sharpc}"
mkdir -p "$WORK" && cd "$WORK" || exit 1

echo "$($SHARP -V 2>&1 | head -1)"
$SHARPC "$HERE/when_numbers.sharp" -o "$WORK/plain" $SHARPC_OPTIONS > "$WORK/build_plain.txt" 2>&1 || { echo "when: did not compile"; grep -A8 "^error" "$WORK/build_plain.txt" | head -40; exit 1; }
$SHARPC "$HERE/when_numbers.sharp" -O -o "$WORK/fast" $SHARPC_OPTIONS > "$WORK/build_O.txt" 2>&1 || { echo "when: did not compile with -O"; grep -A8 "^error" "$WORK/build_O.txt" | head -40; exit 1; }

echo "---- Sharp";    $SHARP "$WORK/plain" || exit 1
echo "---- Sharp -O"; $SHARP "$WORK/fast" || exit 1
if command -v gcc > /dev/null 2>&1; then
    gcc -O2 -o "$WORK/when_c" "$HERE/when_numbers.c" || exit 1
    echo "---- C (gcc -O2)"; "$WORK/when_c"
else
    echo "(gcc is not installed: no C numbers)"
fi
