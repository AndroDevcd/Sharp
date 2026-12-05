#!/bin/bash
# The tests of sdb, the Sharp debugger (debugger). Run on Linux / WSL:
#
#     bash debugger/tests/run.sh
#
# It needs the VM and the compiler that build-scripts/build.py makes, then
#   1. builds sdb (build-scripts/build.py sdb, from the work folder's copy of the sources)
#   2. builds the small programs of tests/programs - with -dbg, and `values` twice more:
#      without -dbg (values_plain) and with -obf (values_obf)
#   3. builds tests/sdb_tests.sharp (a tests build: -tests) and runs it with `sharp`: the tests are
#      a Sharp program that starts sdb on those programs and reads what it says
#   4. runs `sdb -coverage` on tests/programs/coverage (tests builds) and reads the report; then
#      starts sdb on a tests build (its first stop is the compiler's entry, test_run@entry)
#   5. runs `sdb -profile` on tests/programs/profile and reads the report
#
# Its last line is  sdb tests: PASS  or  sdb tests: FAIL.
#     SDB=<an sdb that is already built>      skips step 1
REPO="$(cd "$(dirname "$0")/../.." && pwd)"
WORK=${SHARP_WORK:-$HOME/sharp_work}
VM=${SHARP:-$WORK/sharp_dev/sharp}
COMPILER=${COMPILER:-$WORK/out/boot/sharpc_boot}
STDLIB=${LIBRARY:-$WORK/stdlib}
fail() { echo "$*"; exit 1; }
[ -x "$VM" ] && [ -f "$COMPILER" ] || fail "no VM or compiler yet: run  python3 build-scripts/build.py  first"
HERE="$REPO/debugger/tests"
OUT="$WORK/out/sdb_tests"; rm -rf "$OUT"; mkdir -p "$OUT"

# ---- 1. sdb
if [ -z "$SDB" ]; then
    python3 "$REPO/build-scripts/build.py" sdb > "$OUT/build.txt" 2>&1 || { tail -20 "$OUT/build.txt"; fail "sdb did not build"; }
    SDB="$WORK/sdb_dev/sdb"
fi
[ -x "$SDB" ] || fail "no sdb at $SDB"
echo "sdb: $("$SDB" -V)"

# ---- 2. the programs
compile() {     # compile <output> <options...> -- <files...>
    local output=$1; shift
    "$VM" "$COMPILER" "$@" -j 1 -o "$OUT/$output" -L "$STDLIB" > "$OUT/$output.compile.txt" 2>&1
    [ -f "$OUT/$output" ] || { grep -E "error" -A4 "$OUT/$output.compile.txt" | head -20; fail "tests/programs: $output did not compile"; }
}
P="$HERE/programs"
for name in notebook values lambdas workers two_threads locks long_run fiber_values main_ends_first; do compile $name.dbg "$P/$name.sharp" -dbg; done
compile twins.dbg "$P/twins/twins.sharp" "$P/twins/shop/notes.sharp" "$P/twins/school/notes.sharp" -dbg
compile values_plain "$P/values.sharp"
compile values_obf "$P/values.sharp" -dbg -obf
compile till_mixed.dbg "$P/coverage/till_mixed.sharp" -tests -dbg     # a program and its tests in one file

# ---- 3. the tests
compile sdb_tests "$HERE/sdb_tests.sharp" -tests
"$VM" "$OUT/sdb_tests" "$SDB" "$OUT" -only-failures 2>&1 | tee "$OUT/result.txt" | tail -40
grep -q "RESULT PASS" "$OUT/result.txt" || { echo "sdb tests: FAIL   (everything it printed: $OUT/result.txt)"; exit 1; }

# ---- 4. coverage: `sdb -coverage` on programs/coverage (till.sharp says which of its lines the tests run)
C="$P/coverage"
wrong() { echo "coverage: $1"; echo "sdb tests: FAIL   (the coverage run printed: $OUT/coverage.txt)"; exit 1; }
has()   { grep -qF -- "$2" "$1" || wrong "expected in $(basename "$1"): $2"; }
lacks() { grep -qF -- "$2" "$1" && wrong "must not be in $(basename "$1"): $2"; true; }

# built for coverage: the two functions nothing calls are in the program, and count as not run. The
# tests' own helper class (till_tests.sharp) is not the program's: not forced in, and not listed
compile till_cov "$C/till.sharp" "$C/till_tests.sharp" -tests -coverage-build
(cd "$C" && "$SDB" -coverage -coverage-out "$OUT/cov" "$OUT/till_cov") > "$OUT/coverage.txt" 2>&1 || wrong "the run failed"
has "$OUT/coverage.txt" "all 2 tests passed"
has "$OUT/coverage.txt" "coverage: 56.2% of lines (9 of 16) in 1 file"
has "$OUT/coverage.txt" "not run: 19, 27, 30, 36-43"
lacks "$OUT/coverage.txt" "built without -coverage"
# only the program's own file: no test file, nothing of the library
has "$OUT/cov/lcov.info" "SF:till.sharp"
[ "$(grep -c '^SF:' "$OUT/cov/lcov.info")" = 1 ] || wrong "lcov.info lists more than the program's own file"
has "$OUT/cov/lcov.info" "DA:18,3"          # add()'s first line ran three times
has "$OUT/cov/lcov.info" "DA:19,0"          # its throw never
has "$OUT/cov/lcov.info" "FNDA:0,shop#tax_of"
has "$OUT/cov/lcov.info" "LF:16"
has "$OUT/cov/lcov.info" "LH:9"
has "$OUT/cov/cobertura.xml" 'lines-covered="9" lines-valid="16"'
has "$OUT/cov/cobertura.xml" 'filename="till.sharp"'
has "$OUT/cov/cobertura.xml" '<line number="19" hits="0" branch="false"/>'
has "$OUT/cov/index.html" "56.2% of lines"
has "$OUT/cov/files/0.html" 'class="missed"'

# a minimum: under it the run fails with exit code 1, at or over it it does not; the percent sign is optional
(cd "$C" && "$SDB" -coverage -coverage-out "$OUT/cov" -coverage-min 80% "$OUT/till_cov") > "$OUT/coverage_min.txt" 2>&1
[ $? = 1 ] || wrong "under the minimum of 80% the exit code must be 1"
has "$OUT/coverage_min.txt" "coverage: 56.2% is under the minimum of 80%"
(cd "$C" && "$SDB" -coverage -coverage-out "$OUT/cov" -coverage-min 50 "$OUT/till_cov") > "$OUT/coverage_min.txt" 2>&1 || wrong "over the minimum of 50 the run must not fail"
lacks "$OUT/coverage_min.txt" "under the minimum"

# a tests build without -coverage-build: the functions nothing calls are not in it, and the run says the
# number may be too high
compile till_plain "$C/till.sharp" "$C/till_tests.sharp" -tests
(cd "$C" && "$SDB" -coverage -coverage-out "$OUT/cov_plain" "$OUT/till_plain") > "$OUT/coverage_plain.txt" 2>&1 || wrong "the run of the ordinary build failed"
has "$OUT/coverage_plain.txt" "coverage: 75% of lines (9 of 12) in 1 file"
has "$OUT/coverage_plain.txt" "built without -coverage"

# a folder the program is built with (-L, "extern_lib") is the programmer's own code: it counts, the
# standard library does not. Named from the root on - with ../ when it lies beside the root
compile till_beside "$C/till.sharp" "$C/till_tests.sharp" -tests -coverage-build -L "$C/beside"
(cd "$C" && "$SDB" -coverage -coverage-out "$OUT/cov_beside" "$OUT/till_beside") > "$OUT/coverage_beside.txt" 2>&1 || wrong "the run with a folder beside the program failed"
has "$OUT/coverage_beside.txt" "coverage: 47.3% of lines (9 of 19) in 2 files"
has "$OUT/cov_beside/lcov.info" "SF:beside/rates.sharp"
has "$OUT/cov_beside/lcov.info" "DA:10,0"
# a class nobody makes: its written constructor counts as not run; the line `class rate {` (the
# constructor the compiler adds) is no line of code at all
has "$OUT/cov_beside/lcov.info" "FNDA:0,rates#rate.rate"
has "$OUT/cov_beside/lcov.info" "DA:22,0"
awk '/^SF:/ { on = ($0 == "SF:beside/rates.sharp") } on' "$OUT/cov_beside/lcov.info" > "$OUT/cov_beside/rates.txt"
lacks "$OUT/cov_beside/rates.txt" "DA:18,"
has "$OUT/cov_beside/rates.txt" "LF:3"
[ "$(grep -c '^SF:' "$OUT/cov_beside/lcov.info")" = 2 ] || wrong "lcov.info must list the program's file and the one beside it, nothing else"
(cd "$C" && "$SDB" -coverage -coverage-out "$OUT/cov_beside" -coverage-root "$C/beside" "$OUT/till_beside") > "$OUT/coverage_beside.txt" 2>&1
has "$OUT/cov_beside/lcov.info" "SF:../till.sharp"
has "$OUT/cov_beside/lcov.info" "SF:rates.sharp"
# in a file that holds a program AND its tests, only the program's lines count
compile till_mixed "$C/till_mixed.sharp" -tests -coverage-build
(cd "$C" && "$SDB" -coverage -coverage-out "$OUT/cov_mixed" "$OUT/till_mixed") > "$OUT/coverage_mixed.txt" 2>&1 || wrong "the run of a file that holds a program and its tests failed"
has "$OUT/coverage_mixed.txt" "all 2 tests passed"
has "$OUT/cov_mixed/lcov.info" "SF:till_mixed.sharp"
has "$OUT/cov_mixed/lcov.info" "DA:11,2"          # with_tax ran twice, from the tests
has "$OUT/cov_mixed/lcov.info" "DA:15,0"          # never_called: a program line that never ran
has "$OUT/cov_mixed/lcov.info" "DA:18,0"          # main: not called in a tests build
[ -z "$(awk -F'[:,]' '/^DA:/ && $2 >= 20' "$OUT/cov_mixed/lcov.info")" ] || wrong "lcov.info of a file with a program and its tests lists lines of the tests"
# two such files, one using the other (file mode): calc.sharp is the program's although every file that uses
# it imports std.testing too - app.sharp holds the program's main
compile two_mixed "$C/two_mixed/app.sharp" "$C/two_mixed/calc.sharp" -tests -coverage-build
(cd "$C/two_mixed" && "$SDB" -coverage -coverage-out "$OUT/cov_two_mixed" "$OUT/two_mixed") > "$OUT/coverage_two_mixed.txt" 2>&1 || wrong "the run of two files with a program and its tests failed"
has "$OUT/coverage_two_mixed.txt" "all 2 tests passed"
has "$OUT/coverage_two_mixed.txt" "in 2 files"
has "$OUT/cov_two_mixed/lcov.info" "SF:calc.sharp"
has "$OUT/cov_two_mixed/lcov.info" "SF:app.sharp"
has "$OUT/cov_two_mixed/lcov.info" "DA:11,2"     # twice ran twice, from the tests
has "$OUT/cov_two_mixed/lcov.info" "DA:15,0"     # never_called: a program line that never ran
[ -z "$(awk -F'[:,]' '/^SF:calc/ { on = 1 } /^SF:app/ { on = 0 } on && /^DA:/ && $2 >= 18' "$OUT/cov_two_mixed/lcov.info")" ] || wrong "lcov.info lists lines of calc.sharp's tests"
echo "coverage: ok"

# ---- 4b. a tests build starts at the entry the compiler writes: sdb's first stop is
#      there (not "no function main was found"), and not at a `main` that is in the build but not called
compile two_mixed.dbg "$C/two_mixed/app.sharp" "$C/two_mixed/calc.sharp" -tests -dbg
printf 'quit\n' | "$SDB" "$OUT/two_mixed.dbg" > "$OUT/tests_entry.txt" 2>&1
grep -q "test_run@entry" "$OUT/tests_entry.txt" && ! grep -q "no function .main. was found" "$OUT/tests_entry.txt" \
    || { echo "sdb on a tests build did not stop first at test_run@entry:"; head -8 "$OUT/tests_entry.txt"; echo "sdb tests: FAIL"; exit 1; }
echo "tests entry: ok"

# ---- 5. where the time goes: `sdb -profile` on programs/profile (bakery.sharp says how often each function is called)
B="$P/profile"
wrong() { echo "profile: $1"; echo "sdb tests: FAIL   (the profile run printed: $OUT/profile.txt)"; exit 1; }
# the call of <caller> to <callee> in callgrind.out: its `calls=` line and the line of costs after it
call_of() { awk -v caller="fn=$1" -v callee="cfn=$2" '/^fn=/ { on = ($0 == caller) } on && $0 == callee { take = 2; next } take > 0 { print; take-- }' "$OUT/prof/callgrind.out"; }
calls() { [ "$(call_of "$1" "$2" | head -1 | cut -d' ' -f1)" = "calls=$3" ] || wrong "$1 must call $2 $3 times: $(call_of "$1" "$2" | head -1)"; }

compile bakery "$B/bakery.sharp"
# checked: every instruction is counted the slow way too, and the two counts must be the same
(cd "$B" && "$SDB" -profile-check -profile-out "$OUT/prof" "$OUT/bakery") > "$OUT/profile.txt" 2>&1 || wrong "the run failed, or its instruction counts are not exact"
has "$OUT/profile.txt" "baked 90045, odd 5, rested 60"
has "$OUT/profile.txt" "profile check: exact"
has "$OUT/profile.txt" "bakery#knead"
has "$OUT/profile.txt" "report: $OUT/prof/index.html"
# who called whom, how often: a loop, a function that calls itself, an exception through two functions, coroutines
calls bakery#main bakery#bake 3
calls bakery#bake bakery#knead 300
calls bakery#main bakery#count_down 1
calls bakery#count_down bakery#count_down 20
calls bakery#sift bakery#weigh 10
calls bakery#@anonymous_fun_4 bakery#rest 3
# three coroutines each waited 30 ms in delay: waiting is kept apart from running, and is the larger by far
waited=$(call_of bakery#rest "std.io.coroutines#delay" | tail -1)
[ "$(echo "$waited" | cut -d' ' -f4)" -ge 80000000 ] || wrong "rest waited 3 x 30 ms in delay: $waited"
[ "$(echo "$waited" | cut -d' ' -f3)" -lt 40000000 ] || wrong "the delays must count as waiting, not as running: $waited"
# crumbs makes 400,000 objects, so the collector runs while it does: what crumbs does after a
# collection is time it RAN (a thread that stopped for the collector once was taken for waiting from then on)
crumbs=$(call_of bakery#main bakery#crumbs | tail -1)
[ "$(( $(echo "$crumbs" | cut -d' ' -f4) * 4 ))" -lt "$(echo "$crumbs" | cut -d' ' -f3)" ] || wrong "crumbs runs, it does not wait: $crumbs"
# the files
has "$OUT/prof/callgrind.out" "# callgrind format"
has "$OUT/prof/callgrind.out" "events: Instructions Nanoseconds Waiting"
has "$OUT/prof/callgrind.out" "fl=bakery.sharp"
has "$OUT/prof/stacks.folded" "bakery#main;bakery#bake;bakery#knead "
# a function that calls itself is one frame of a stack (a line for every level made a deep recursion gigabytes)
has "$OUT/prof/stacks.folded" "bakery#main;bakery#count_down "
lacks "$OUT/prof/stacks.folded" "bakery#count_down;bakery#count_down"
has "$OUT/prof/index.html" "Profile of"
has "$OUT/prof/index.html" '"n":"bakery#knead"'
has "$OUT/prof/index.html" "def knead(turns: _int64)"
# an ordinary profile run (not checked) ends with the program's exit code
(cd "$B" && "$SDB" -profile -profile-out "$OUT/prof2" "$OUT/bakery") > "$OUT/profile2.txt" 2>&1 || wrong "the plain run failed"
lacks "$OUT/profile2.txt" "profile check"
# the measuring runs are sharpc's to list: sdb's own help is about debugging
"$SDB" -h > "$OUT/help.txt" 2>&1
lacks "$OUT/help.txt" "-coverage"
lacks "$OUT/help.txt" "-profile"
echo "profile: ok"

echo "sdb tests: PASS"
