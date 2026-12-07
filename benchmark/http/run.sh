#!/bin/bash
# THE HTTP SERVER UNDER LOAD: std.net's http_server with its usual 16 workers, and connections that
# stay open - 16, 64, 256 and 1024 of them - each sending one request after the other for a few
# seconds (load.js, Node). For each: requests a second, the middle and the 99th-of-100 time of a
# request, the connections that never got an answer, and the errors.
#
#   bash benchmark/http/run.sh              Sharp as it is installed (sharp, sharpc on the PATH)
#   SHARP=<vm> SHARPC="<vm> <compiler>" bash benchmark/http/run.sh      the ones named
#   SECONDS_EACH=4 WORKERS=16 CONNECTIONS="16 64 256 1024" ROUTES="/hello /items/7"   to change the run
#
# Needs `node`.
HERE="$(cd "$(dirname "$0")" && pwd)"
WORK="${WORK:-$HOME/sharp_work/http_bench}"
SHARP="${SHARP:-sharp}"
SHARPC="${SHARPC:-sharpc}"
PORT="${PORT:-18471}"
mkdir -p "$WORK" && cd "$WORK" || exit 1
command -v node > /dev/null 2>&1 || { echo "node is not installed: nothing to send the load"; exit 1; }

echo "$($SHARP -V 2>&1 | head -1)"
$SHARPC "$HERE/server.sharp" -O -o "$WORK/server" $SHARPC_OPTIONS > "$WORK/build.txt" 2>&1 || { echo "the server did not compile"; grep -A8 "^error" "$WORK/build.txt" | head -40; exit 1; }
$SHARP "$WORK/server" "$PORT" "${WORKERS:-16}" > "$WORK/server.txt" 2>&1 &
server=$!
trap 'kill $server 2>/dev/null' EXIT
for try in $(seq 1 50); do grep -q "listening" "$WORK/server.txt" 2>/dev/null && break; sleep 0.1; done
sleep 0.3
for route in ${ROUTES:-/hello /items/7}; do
    for connections in ${CONNECTIONS:-16 64 256 1024}; do
        node "$HERE/load.js" "$PORT" "$connections" "${SECONDS_EACH:-4}" "$route"
    done
done
