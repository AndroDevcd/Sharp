#!/bin/bash
# BACKWARDS COMPATIBILITY, the light form: programs written for an earlier RELEASE must still
# compile with today's compiler and library, and print what they printed then.
#
#   tests/compatibility.sh
#       SHARP=<the runtime>  COMPILER=<the compiled compiler>  LIBRARY=<the standard library folder>
#       OUT=<a folder for the executables>   TEST_JOBS=<programs at once>
#       (defaults: ~/sharp_work/sharp_dev/sharp, ~/sharp_work/out/boot/sharpc_boot,
#        ~/sharp_work/stdlib, ~/sharp_work/out/boot/compatibility, 4)
#
#   tests/compatibility/<version>/*.sharp      programs as they were when that version was released:
#                                              each a whole program, compiled alone with the library
#   tests/compatibility/<version>/*.expected   what the program of the same name printed then
#
# The programs of a version are FROZEN (tests/compatibility/README.md): a failure here means a
# program somebody wrote for that release no longer works. Either that is a mistake - fix the
# compiler or the library - or it is meant: then the change list says so, and the program (or its
# .expected) is changed to what works now, in the same commit.
#
# Only the program's own output is compared (the VM's "Executed in ..." lines are cut off).
# Prints one line per failing program and a summary; exits 1 when anything failed.
HERE="$(cd "$(dirname "$0")" && pwd)"
SHARP=${SHARP:-${SHARP_WORK:-$HOME/sharp_work}/sharp_dev/sharp}
COMPILER=${COMPILER:-${SHARP_WORK:-$HOME/sharp_work}/out/boot/sharpc_boot}
LIBRARY=${LIBRARY:-${SHARP_WORK:-$HOME/sharp_work}/stdlib}
OUT=${OUT:-${SHARP_WORK:-$HOME/sharp_work}/out/boot/compatibility}
PROGRAMS="$HERE/../../tests/compatibility"
rm -rf "$OUT"; mkdir -p "$OUT"

# one program: compiled, run, compared. Writes <name>.result: "ok", or what went wrong.
one() {     # one <version> <file>
    local version=$1 file=$2 base; base=$(basename "$file" .sharp)
    local work="$OUT/$version/$base"; mkdir -p "$work"
    (cd "$work" && timeout -s KILL 300 "$SHARP" "$COMPILER" "$file" -o program -L "$LIBRARY" > compile.txt 2>&1)
    if [ ! -f "$work/program" ]; then
        { echo "it no longer compiles:"; grep -a -A4 "^error" "$work/compile.txt" | cut -c1-190 | head -10; } > "$work/result"; return
    fi
    (cd "$work" && timeout -s KILL 60 "$SHARP" program < /dev/null 2>&1 | sed '/^Executed in [0-9]*us/,$d' > printed.txt)
    if cmp -s "$work/printed.txt" "${file%.sharp}.expected"; then echo ok > "$work/result"
    else { echo "it prints something else now (first lines that differ; < then, > now):"; diff "${file%.sharp}.expected" "$work/printed.txt" | head -8 | cut -c1-190; } > "$work/result"; fi
}

for file in "$PROGRAMS"/*/*.sharp; do
    [ -f "$file" ] || continue
    while [ "$(jobs -rp | wc -l)" -ge "${TEST_JOBS:-4}" ]; do wait -n; done
    one "$(basename "$(dirname "$file")")" "$file" &
done
wait

passed=0; failed=0
for file in "$PROGRAMS"/*/*.sharp; do
    [ -f "$file" ] || continue
    version=$(basename "$(dirname "$file")"); base=$(basename "$file" .sharp)
    result="$OUT/$version/$base/result"
    if [ "$(cat "$result" 2>/dev/null)" = ok ]; then passed=$((passed+1))
    else failed=$((failed+1)); echo "FAIL  $version/$base.sharp"; sed 's/^/        /' "$result" 2>/dev/null; fi
done
echo "compatibility: $passed passed, $failed failed   (programs of: $(ls "$PROGRAMS" | grep -v README | tr '\n' ' '))"
[ $failed = 0 ] && [ $passed -gt 0 ]
