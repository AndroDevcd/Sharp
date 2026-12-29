#!/bin/bash
# The suite's -O program with EVERY FUNCTION IN THE OPTIMIZING COMPILER'S CODE (SHARP_OPTIMIZE=all, runtime/jit/optimizing/
# hot_functions.h): each function is handed to the optimizing compiler the moment the first compiler made it, so its optimized code
# runs from the function's next call on - and falls back into the first compiler's code wherever the optimizing compiler builds
# nothing. In a plain run only the functions the program spends its time in get that code, and which ones those are changes with
# the machine and the moment: a fault in the optimized code of a function shows in one run and not in the next. Here it shows
# every time. The numbers are the same as in a plain run: the program must pass.
# Test 26 of test.py.   (Linux / WSL)
#
#     bash compiler/tests/optimized_all.sh <folder> ...
#         the folders test 8 built the suite into: out/suite_runner/O (each holds the program, `suite`)
#
#     DEBUG_VM=<the debug VM>  SUITE=<the suite's project folder, where its program runs>
#                     (defaults ~/sharp_work/sharp_debug_dev/sharp, ~/sharp_work/suite)
#
# IT RUNS ON THE DEBUG VM (debug_vm.sh builds it when the sources are newer): SHARP_OPTIMIZE is a setting of the debug
# VM's, and the VM people run never reads it. The two compile the same machine code but for that.
#
# What each run printed: <folder>/optimized_all.txt.
HERE="$(cd "$(dirname "$0")" && pwd)"
source "$HERE/debug_vm.sh"
SHARP=$DEBUG_VM
SUITE=${SUITE:-${SHARP_WORK:-$HOME/sharp_work}/suite}
source "$HERE/suite_program.sh"
[ -n "$1" ] || { echo "optimized_all.sh <folder> ..."; exit 1; }

ok=1
for folder in "$@"; do
    [ -f "$folder/suite" ] || { echo "every function optimized, $(basename "$folder"): no program at $folder/suite - run test 8 first"; ok=0; continue; }
    log="$folder/optimized_all.txt"; rm -f "${log%.txt}".*
    suite_way "every function optimized, $(basename "$folder") (the optimizing compiler's code from each function's second call on)" "$SUITE" "$log" 3600 \
        env SHARP_OPTIMIZE=all prlimit --core=0 "$SHARP" "$folder/suite" || ok=0
done
[ $ok = 1 ]
