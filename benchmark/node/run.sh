#!/bin/bash
# Sharp in Node's world: the things Node does best, asked of both.
#
#      bash benchmark/node/run.sh [test ...]         (no test named: all of them)
#
#      SHARPC="..."   the compiler to build with (default: sharpc)       SHARP="..."  the VM (default: sharp)
#      SECONDS_EACH   seconds of load for each row (default 3)           WORKERS  Sharp's workers (default 4)
#      SERVER_CORES / LOAD_CORES   the processors of the server and of the load (default: the first
#                     half and the second half of the machine's)
#
# THE SERVER AND THE LOAD NEVER SHARE A PROCESSOR. Left free, the system likes to run a server of
# one thread on the processor of the load that woke it - and that server then does half of what it
# can (Node alone: 27,000 requests a second free, 63,000 on a processor of its own).
#
# The server tests use the servers of benchmark/http and the load of this folder (load.js), which
# counts a reply only when it was read whole.
HERE="$(cd "$(dirname "$0")" && pwd)"; HTTP="$HERE/../http"; PORT=${PORT:-18491}
OUT="${OUT:-$HOME/.cache/sharp_benchmark_node}"; mkdir -p "$OUT"
SHARPC="${SHARPC:-sharpc}"; SHARP="${SHARP:-sharp}"; EACH=${SECONDS_EACH:-3}; WORKERS=${WORKERS:-4}
ulimit -n 65536 2>/dev/null
CORES=$(nproc); HALF=$((CORES / 2))
if [ $CORES -ge 2 ]; then
    ON_SERVER="taskset -c ${SERVER_CORES:-0-$((HALF - 1))}"; ON_LOAD="taskset -c ${LOAD_CORES:-$HALF-$((CORES - 1))}"
fi
load() { $ON_LOAD node "$HERE/load.js" "$@"; }

built=""
sharp_server() {        # starts Sharp's server; its pid in $pid
    if [ -z "$built" ]; then
        rm -f "$OUT/server"; (cd "$OUT" && $SHARPC "$HTTP/server.sharp" -o server -O > build.txt 2>&1)
        [ -f "$OUT/server" ] || { cat "$OUT/build.txt"; exit 1; }
        built=yes
    fi
    $ON_SERVER $SHARP "$OUT/server" $PORT $1 > "$OUT/sharp.txt" 2>&1 & pid=$!
    for try in $(seq 1 50); do grep -q listening "$OUT/sharp.txt" 2>/dev/null && break; sleep 0.1; done
}
node_server() { $ON_SERVER node "$@" > "$OUT/node.txt" 2>&1 & pid=$!; sleep 0.6; }
stop() { kill $pid 2>/dev/null; wait $pid 2>/dev/null; }
row() {                 # row <label> <connections> <path> [load options]
    label="$1"; connections=$2; path=$3; shift 3
    sharp_server $WORKERS;            s=$(load $PORT $connections $EACH $path "$@"); stop
    node_server "$HTTP/server.js" $PORT; n=$(load $PORT $connections $EACH $path "$@"); stop
    printf "%-44s  Sharp %-62s\n%-44s  Node  %-62s\n" "$label" "$s" "" "$n"
}

plain() {
    echo "== 0. one request, its answer, the next (Sharp $WORKERS workers, Node one thread)"
    for c in 1 16 64 256 1024; do row "$c connections, /items/7" $c /items/7; done
}
pipelined() {
    echo "== 1. pipelined: 16 requests in one write (Sharp $WORKERS workers, Node one thread)"
    for c in 1 64 256; do row "$c connections, /items/7" $c /items/7 pipeline=16; done
}
idle() {
    echo "== 2. 10,000 open connections that say nothing, 100 that ask"
    row "100 active + 10000 quiet, /items/7" 100 /items/7 idle=10000
}
headers() {
    echo "== 3. a browser's headers (about 800 bytes a request)"
    for c in 1 64 256; do row "$c connections, /items/7" $c /items/7 headers=browser; done
}
machine() {
    echo "== 5. the whole machine: Sharp with a worker, Node with a process, for every processor of the server's"
    for c in 64 256 1024; do
        sharp_server $HALF;               s=$(load $PORT $c $EACH /items/7); stop
        node_server "$HERE/cluster.js" $PORT $HALF; n=$(load $PORT $c $EACH /items/7); stop
        printf "%-44s  Sharp %-62s\n%-44s  Node  %-62s\n" "$c connections, /items/7" "$s" "" "$n"
    done
}

work() {
    echo "== the work without a server (work.sharp, work.js): milliseconds for one round, Sharp built with -O"
    rm -f "$OUT/work"; (cd "$OUT" && $SHARPC "$HERE/work.sharp" -o work -O > build_work.txt 2>&1)
    [ -f "$OUT/work" ] || { grep -A8 "^error" "$OUT/build_work.txt" | head -40; return; }
    $SHARP "$OUT/work" > "$OUT/work_sharp.txt" 2>&1; node "$HERE/work.js" > "$OUT/work_node.txt" 2>&1
    printf "%-12s %12s %12s %10s   %s\n" "" "Sharp ms" "Node ms" "Sharp is" "same result?"
    while read name ms rounds result; do
        other=$(grep "^$name " "$OUT/work_sharp.txt")
        [ -z "$other" ] && { printf "%-12s %12s %12.2f\n" $name "-" $ms; continue; }
        set -- $other
        awk -v n=$name -v s=$2 -v j=$ms -v rs=$4 -v rj=$result 'BEGIN {
            how = s <= j ? sprintf("%.1fx faster", j / s) : sprintf("%.1fx slower", s / j);
            printf "%-12s %12.2f %12.2f %14s   %s\n", n, s, j, how, (rs + 0 == rj + 0 ? "yes" : "NO: " rs " / " rj) }'
    done < "$OUT/work_node.txt"
    grep -v "^[a-z_0-9]* [0-9.e+-]* [0-9]* [0-9.e+-]*$" "$OUT/work_sharp.txt" | head -12
}

for test in ${@:-plain pipelined idle headers machine work}; do $test; done
