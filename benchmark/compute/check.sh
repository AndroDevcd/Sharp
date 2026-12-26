#!/bin/bash
# usage (Linux / WSL): check.sh <program> [rounds]
# ONE PROGRAM OF THE SUITE, BUILT IN ALL FOUR LANGUAGES AND RUN (default 2 rounds): says what each printed last, and
# whether the four results are the same number. For writing a program; run.py is what times them.
#
#   SHARP="<the VM>"  SHARPC="<the VM> <the compiler> [-stdlib <folder>]"     (default: sharp and sharpc on the PATH)
#   OUT=<folder>      where the programs are built (default ~/sharp_compute)
HERE="$(cd "$(dirname "$0")" && pwd)"
NAME=$1; ROUNDS=${2:-2}
[ -d "$HERE/$NAME" ] || { echo "check.sh <program> [rounds]   (no folder $HERE/$NAME)"; exit 2; }
OUT=${OUT:-$HOME/sharp_compute}/$NAME; mkdir -p "$OUT"
SHARP=${SHARP:-sharp}; SHARPC=${SHARPC:-sharpc}
S="$HERE/$NAME/$NAME"
rm -f "$OUT/$NAME.c.out" "$OUT/$NAME.class" "$OUT/$NAME.sharp.out"
gcc -O2 -std=gnu17 "$S.c" -o "$OUT/$NAME.c.out" -lm 2>&1 | head -20
javac -d "$OUT" "$S.java" 2>&1 | head -20
$SHARPC "$S.sharp" -O -j 1 -o "$OUT/$NAME.sharp.out" 2>&1 | grep -E "^(error|warning)" -A 6 | head -40
ok=1; first=""
run_one() {     # run_one <language> <command ...>
    lang=$1; shift
    began=$(date +%s.%N)
    said=$(timeout 300 "$@" 2>&1); code=$?
    took=$(python3 -c "import sys; print('%.2f' % (float(sys.argv[1]) - float(sys.argv[2])))" "$(date +%s.%N)" "$began")
    result=$(printf '%s\n' "$said" | grep '^result: ' | tail -1)
    rounds=$(printf '%s\n' "$said" | grep -c '^round ')
    last=$(printf '%s\n' "$said" | grep '^round ' | tail -1)
    printf "   %-6s exit %s, %s s, %s rounds printed, last: %-22s %s\n" "$lang" "$code" "$took" "$rounds" "$last" "$result"
    [ "$code" = 0 ] && [ -n "$result" ] && [ "$rounds" = "$ROUNDS" ] || { ok=0; printf '%s\n' "$said" | tail -8 | sed 's/^/        /'; }
    [ -z "$first" ] && first=$result
    [ "$result" = "$first" ] || ok=0
}
[ -x "$OUT/$NAME.c.out" ] && run_one c "$OUT/$NAME.c.out" $ROUNDS || { echo "   c: NOT BUILT"; ok=0; }
[ -f "$OUT/$NAME.class" ] && run_one java java -cp "$OUT" $NAME $ROUNDS || { echo "   java: NOT BUILT"; ok=0; }
run_one node node "$S.js" $ROUNDS
[ -f "$OUT/$NAME.sharp.out" ] && run_one sharp $SHARP "$OUT/$NAME.sharp.out" $ROUNDS || { echo "   sharp: NOT BUILT"; ok=0; }
[ $ok = 1 ] && echo "$NAME: THE FOUR AGREE ($first)" || { echo "$NAME: NOT YET (a build failed, a run failed, or the results differ)"; exit 1; }
