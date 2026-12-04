#!/bin/bash
# The tests of the self-hosted compiler's frontend (tokenizer and parser).
#
#   tests/run.sh
#       SHARP=<the runtime>  COMPILER=<the compiled bootstrap compiler>
#       (defaults: ~/sharp_work/sharp_dev/sharp and ~/sharp_work/out/boot/sharpc_boot)
#
# Three kinds of test, one file each:
#
#   parse/pass/*.sharp      must parse with NO syntax error. Each file gathers
#                           one area of the language: every form it can take.
#
#   parse/fail/*.sharp      must be REJECTED, with exactly the errors its first
#                           line names, in order:
#                               // expect: E0101 E0100 E0102
#                           (the code in the brackets of "error[E0101]: ...").
#                           A file that reports a different number of errors,
#                           or other ones, fails: a mistake that goes unnoticed
#                           and a mistake that sets off extra messages are both
#                           wrong.
#                           Lines after it may also hold the words a message
#                           must (or must never) show - a label, a help:
#                               // says: inside `def string.shout()`
#                               // never: write `tests "x.y"`
#                           (for a message whose code is right but whose
#                           words would send the reader the wrong way).
#
#   parse/trees/*.sharp     must produce exactly the syntax tree in the file
#                           with the same name ending in .tree (the output of
#                           `sharpc -parsetree`). For what "parses" cannot
#                           show: how an expression is grouped.
#                           To accept a new tree after looking at it:
#                               tests/run.sh --accept-trees
#
# Prints one line per failing test and a summary; exits 1 when anything failed.

HERE="$(cd "$(dirname "$0")" && pwd)"
SHARP=${SHARP:-${SHARP_WORK:-$HOME/sharp_work}/sharp_dev/sharp}
COMPILER=${COMPILER:-${SHARP_WORK:-$HOME/sharp_work}/out/boot/sharpc_boot}
ACCEPT=0
[ "$1" = "--accept-trees" ] && ACCEPT=1

run() { timeout -s KILL 60 "$SHARP" "$COMPILER" "$@" 2>&1 | grep -v "^Executed in\|^vm exiting\|^$"; }

passed=0
failed=0
fail() { failed=$((failed+1)); echo "FAIL  $1"; shift; for line in "$@"; do echo "        $line"; done; }

# ---- must parse
for file in "$HERE"/parse/pass/*.sharp; do
    name="pass/$(basename "$file")"
    out=$(run -parsestats "$file")
    if echo "$out" | grep -q "syntax errors 0 in 0 files"; then
        passed=$((passed+1))
    else
        fail "$name" "expected no syntax errors, got:" "$(echo "$out" | grep "^error" | head -5)"
    fi
done

# ---- must be rejected, with these errors
for file in "$HERE"/parse/fail/*.sharp; do
    name="fail/$(basename "$file")"
    expected=$(head -1 "$file" | sed -n 's|^// expect: *||p' | tr -s ' ' | sed 's/ *$//')
    out=$(run "$file")
    actual=$(echo "$out" | grep -o "^error\[E[0-9]*\]" | sed 's/error\[\(.*\)\]/\1/' | tr '\n' ' ' | sed 's/ *$//')
    wording=""
    while IFS= read -r words; do
        [ -n "$words" ] && ! echo "$out" | grep -qF -- "$words" && wording="$wording|missing: $words"
    done < <(sed -n 's|^// says: *||p' "$file" | tr -d '\r')
    while IFS= read -r words; do
        [ -n "$words" ] && echo "$out" | grep -qF -- "$words" && wording="$wording|shown:   $words"
    done < <(sed -n 's|^// never: *||p' "$file" | tr -d '\r')
    if [ -z "$expected" ]; then
        fail "$name" "the first line must be:  // expect: E.... E...."
    elif [ "$expected" != "$actual" ]; then
        fail "$name" "expected: $expected" "got:      $actual"
    elif [ -n "$wording" ]; then
        IFS='|' read -ra lines <<< "${wording#|}"
        fail "$name" "${lines[@]}"
    else
        passed=$((passed+1))
    fi
done

# ---- must give this tree
for file in "$HERE"/parse/trees/*.sharp; do
    name="trees/$(basename "$file")"
    want="${file%.sharp}.tree"
    got=$(run -parsetree "$file")
    if [ $ACCEPT = 1 ]; then
        echo "$got" > "$want"
        echo "accepted $name"
        passed=$((passed+1))
    elif [ ! -f "$want" ]; then
        fail "$name" "no expected tree yet: look at the output of -parsetree, then run tests/run.sh --accept-trees"
    elif [ "$got" = "$(cat "$want")" ]; then
        passed=$((passed+1))
    else
        fail "$name" "the tree changed:" "$(diff <(echo "$got") "$want" | head -8)"
    fi
done

# ---- the standard library and the suite must still parse with no syntax error. `test`, `tests`
# and `before_each` & co became declaration words in some places (parse_tests.sharp) without
# being keywords: every use of them as a name in real code has to keep its meaning.
REPO="$(cd "$HERE/../.." && pwd)"
name="parsestats over stdlib/ and tests/suite/"
out=$(cd "$REPO" && find stdlib tests/suite -name '*.sharp' | sort | xargs "$SHARP" "$COMPILER" -parsestats 2>&1)
summaries=$(echo "$out" | grep "syntax errors [0-9]* in [0-9]* files")
if [ -n "$summaries" ] && ! echo "$summaries" | grep -qv "syntax errors 0 in 0 files"; then
    passed=$((passed+1))
else
    fail "$name" "expected no syntax errors, got:" "$(echo "$out" | grep "^error\|^ *-->\|syntax errors" | head -8)"
fi

echo "frontend tests: $passed passed, $failed failed"
[ $failed = 0 ]
