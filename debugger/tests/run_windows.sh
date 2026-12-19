#!/bin/bash
# The tests of sdb, the Sharp debugger, on WINDOWS.   (Git Bash)
#
#     bash debugger/tests/run_windows.sh
#
# test.py runs them in WSL, on Linux (its test 16: debugger/tests/run.sh). This is the same
# check for the Windows sdb: the small programs of debugger/tests/programs are built, then
# debugger/tests/sdb_tests.sharp - a tests build (-tests) - starts sdb.exe on them and reads what it says.
#
# It needs  sdb.exe  (python build-scripts/build.py sdb), the Windows VM (build.py vm) and a compiler:
#     COMPILER=<file>   the compiler to build the programs with      (default: the installed one)
#                       After a change to what the compiler writes for the debugger, that is the one
#                       just built in WSL:  COMPILER=<a copy of ~/sharp_work/out/boot/sharpc_boot>
#
# The last line is  WINDOWS SDB TESTS: PASS  or  WINDOWS SDB TESTS: FAIL.
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
VM=${VM:-$ROOT/cmake-build-windows-vm/sharp.exe}
SDB=${SDB:-$ROOT/cmake-build-windows-sdb/sdb.exe}
INSTALLED="$LOCALAPPDATA/Sharp"
# (versions side by side, as hone keeps them: the one in use)
IN_USE="$INSTALLED/versions/$(tr -d '\r\n' < "$INSTALLED/current" 2>/dev/null)"
[ -d "$IN_USE/compiler" ] && INSTALLED="$IN_USE"
COMPILER=${COMPILER:-$(ls "$INSTALLED"/compiler/sharpc-v* 2>/dev/null | grep -v debug | sort -V | tail -1)}
LIBRARY="$ROOT/stdlib"
OUT=${OUT:-$ROOT/build/windows-sdb-tests}
[ -f "$VM" ] || { echo "no VM at $VM: run  python build-scripts/build.py vm  first"; exit 1; }
[ -f "$SDB" ] || { echo "no sdb at $SDB: run  python build-scripts/build.py sdb  first"; exit 1; }
[ -f "$COMPILER" ] || { echo "no compiler: install a release, or give one with COMPILER=<file>"; exit 1; }
rm -rf "$OUT"; mkdir -p "$OUT"
echo "sdb: $("$SDB" -V), the programs compiled by $(basename "$COMPILER")"

compile() {     # compile <output> <files and options...>
    local output=$1; shift
    "$VM" "$COMPILER" "$@" -j 1 -o "$OUT/$output" -L "$LIBRARY" > "$OUT/$output.compile.txt" 2>&1
    [ -f "$OUT/$output" ] || { grep -E "error" -A4 "$OUT/$output.compile.txt" | head -20; echo "$output did not compile"; echo "WINDOWS SDB TESTS: FAIL"; exit 1; }
}
P="$ROOT/debugger/tests/programs"
for name in notebook values lambdas workers two_threads locks long_run fiber_values main_ends_first; do compile $name.dbg "$P/$name.sharp" -dbg; done
compile twins.dbg "$P/twins/twins.sharp" "$P/twins/shop/notes.sharp" "$P/twins/school/notes.sharp" -dbg
compile values_plain "$P/values.sharp"
compile values_obf "$P/values.sharp" -dbg -obf
compile till_mixed.dbg "$P/coverage/till_mixed.sharp" -tests -dbg
compile sdb_tests "$ROOT/debugger/tests/sdb_tests.sharp" -tests

"$VM" "$OUT/sdb_tests" "$(cygpath -m "$SDB")" "$(cygpath -m "$OUT")" -only-failures 2>&1 | tee "$OUT/result.txt" | tail -40
if grep -q "RESULT PASS" "$OUT/result.txt"; then echo "WINDOWS SDB TESTS: PASS"; else echo "WINDOWS SDB TESTS: FAIL   (everything it printed: $OUT/result.txt)"; exit 1; fi
