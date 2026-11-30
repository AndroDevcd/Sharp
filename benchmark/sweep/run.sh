#!/bin/bash
# SWEEP: fifteen small benchmarks, Sharp against JavaScript (Node), each run for at least five
# seconds. Prints one table: the time of one round in each, and how many times slower or faster
# Sharp is.
#
#   bash benchmark/sweep/run.sh             Sharp as it is installed (sharp, sharpc on the PATH)
#   SHARP=<vm> SHARPC="<vm> <compiler>" bash benchmark/sweep/run.sh     the ones named
#
# Sharp is run twice: built plain, and built with -O. Needs `node`.
HERE="$(cd "$(dirname "$0")" && pwd)"
WORK="${WORK:-$HOME/sharp_work/sweep}"
SHARP="${SHARP:-sharp}"
SHARPC="${SHARPC:-sharpc}"
mkdir -p "$WORK" && cd "$WORK" || exit 1

command -v node > /dev/null 2>&1 || { echo "sweep: node is not installed"; exit 1; }
echo "node $(node -v), $($SHARP -V 2>&1 | head -1)"

$SHARPC "$HERE/sweep.sharp" -o "$WORK/sweep_plain" > "$WORK/build_plain.txt" 2>&1 || { echo "sweep: sweep.sharp did not compile"; grep -A6 "^error" "$WORK/build_plain.txt" | head -30; exit 1; }
$SHARPC "$HERE/sweep.sharp" -O -o "$WORK/sweep_O" > "$WORK/build_O.txt" 2>&1 || { echo "sweep: sweep.sharp did not compile with -O"; grep -A6 "^error" "$WORK/build_O.txt" | head -30; exit 1; }

echo "running JavaScript ..."; node "$HERE/sweep.js" > "$WORK/js.txt" || exit 1
echo "running Sharp ...";      $SHARP "$WORK/sweep_plain" > "$WORK/plain.txt" || { echo "sweep: the Sharp run failed"; tail -5 "$WORK/plain.txt"; exit 1; }
echo "running Sharp -O ...";   $SHARP "$WORK/sweep_O" > "$WORK/O.txt" || { echo "sweep: the Sharp -O run failed"; tail -5 "$WORK/O.txt"; exit 1; }

awk '
    FNR == 1 { file++ }
    file == 1 { order[++count] = $1; js[$1] = $2; js_result[$1] = $4 }
    file == 2 { plain[$1] = $2; plain_result[$1] = $4 }
    file == 3 { fast[$1] = $2 }
    END {
        printf "\n%-14s %12s %12s %12s %10s %10s   %s\n", "benchmark", "node ms", "sharp ms", "sharp -O ms", "x node", "-O x node", "same result"
        for(i = 1; i <= count; i++) {
            name = order[i]
            same = "yes"
            difference = js_result[name] - plain_result[name]; if(difference < 0) difference = -difference
            scale = js_result[name]; if(scale < 0) scale = -scale; if(scale < 1) scale = 1
            if(difference / scale > 0.000001) same = "NO  (" js_result[name] " / " plain_result[name] ")"
            printf "%-14s %12.1f %12.1f %12.1f %10.2f %10.2f   %s\n", name, js[name], plain[name], fast[name], plain[name] / js[name], fast[name] / js[name], same
        }
    }' "$WORK/js.txt" "$WORK/plain.txt" "$WORK/O.txt"
