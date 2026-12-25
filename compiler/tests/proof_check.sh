#!/bin/bash
# The suite's -O program, run with the machine code of the x64 VM CHECKING every element the optimizer proved (SHARP_X64_UNCHECKED=check,
# runtime/jit/x64, PROVEN_ELEMENT): the null test and the length test stay in the code, and a proof that was ever wrong makes the program
# stop with a crash (SIGILL, with the stack) instead of reading or writing outside an array. Without this a wrong proof shows only as
# memory that is read or written where it should not be. The numbers are the same as in a plain run: the program must pass.
# Test 24 of test.py.   (Linux / WSL; a machine that is not x64 has nothing to check: the run is the plain one)
#
#     bash compiler/tests/proof_check.sh <folder> ...
#         the folders test 8 built the suite into: out/suite_runner/O (each holds the program, `suite`)
#
#     DEBUG_VM=<the debug VM>  SUITE=<the suite's project folder, where its program runs>
#                     (defaults ~/sharp_work/sharp_debug_dev/sharp, ~/sharp_work/suite)
#
# IT RUNS ON THE DEBUG VM (debug_vm.sh builds it when the sources are newer): SHARP_X64_UNCHECKED is a setting of the
# debug VM's, and the VM people run never reads it. The two compile the same machine code but for that.
#
# What each run printed: <folder>/proof_check.txt.
HERE="$(cd "$(dirname "$0")" && pwd)"
source "$HERE/debug_vm.sh"
SHARP=$DEBUG_VM
SUITE=${SUITE:-${SHARP_WORK:-$HOME/sharp_work}/suite}
source "$HERE/suite_program.sh"
[ -n "$1" ] || { echo "proof_check.sh <folder> ..."; exit 1; }

ok=1
for folder in "$@"; do
    [ -f "$folder/suite" ] || { echo "proof check, $(basename "$folder"): no program at $folder/suite - run test 8 first"; ok=0; continue; }
    log="$folder/proof_check.txt"; rm -f "${log%.txt}".*
    suite_way "proof check, $(basename "$folder") (every proved element keeps its tests, a wrong proof is a crash)" "$SUITE" "$log" 3600 \
        env SHARP_X64_UNCHECKED=check prlimit --core=0 "$SHARP" "$folder/suite" || ok=0
done
[ $ok = 1 ]
