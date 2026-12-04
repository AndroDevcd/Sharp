#!/bin/bash
# THE SUITE, ONCE: its one program (tests/suite, a tests build) and the isolated programs beside it,
# built with the VM, the compiler and the library of the repository as they are now, and run.
# A PART OF test.sh (the one at the top of the repository:  bash test.sh suite [groups] [O]).   (Linux / WSL)
#
#     internal/suite_once.sh [-O] [<group>...]
#         -O        build with -O
#         <group>   run only that group and the groups inside it (-test-only; several may be named)
#
# It builds the way every other script does - suite_build of compiler/tests/suite_program.sh - in the
# suite's own folder (tests/suite/build), keeps the programs in ~/sharp_work/out/suite_once, and runs
# the suite with tests/suite as the current folder. Its last line is `exit <the program's exit code>`.
source "$(dirname "$0")/common.sh"
options=(); picked=()
for word in "$@"; do
    case "$word" in
        -O) options+=(-O) ;;
        *)  picked+=(-test-only "$word") ;;
    esac
done
# (the VM too: a run that tries a change to the VM must not run on the VM of before it)
bash "$REPO/build-scripts/build.sh" > "$WORK/out/try_build.txt" 2>&1 || { tail -20 "$WORK/out/try_build.txt"; echo "the VM or the compiler does not build"; exit 1; }
source "$REPO/compiler/tests/suite_program.sh"
PROJECT="$REPO/tests/suite"; OUT="$WORK/out/suite_once"; mkdir -p "$OUT"
suite_build "$PROJECT" "$OUT/suite" "$OUT/compile.txt" "$VM" "$COMPILER" -P "$PROJECT" -j 1 -stdlib "$STDLIB" "${options[@]}" \
    || { echo "DID NOT COMPILE"; exit 1; }
echo "built: $OUT/suite, $(grep -a -c '^warning' "$OUT/compile.txt") warning(s) (what the compiler printed: $OUT/compile.txt), and beside it: $(cd "$OUT" && ls isolated_* | tr '\n' ' ')"
( cd "$PROJECT" && timeout -s KILL 600 "$VM" "$OUT/suite" "${picked[@]}" ); code=$?
echo "exit $code"
