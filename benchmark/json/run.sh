#!/bin/bash
# JSON FOR CLASSES: std.json (`@json`) against JavaScript (Node). One order - a customer, an
# address, five lines - is written to text and read back into objects 200 000 times; the time of
# one round is printed for each direction.
#
#   bash benchmark/json/run.sh              Sharp as it is installed (sharp, sharpc on the PATH)
#   SHARP=<vm> SHARPC="<vm> <compiler>" bash benchmark/json/run.sh      the ones named
#
# Sharp is run twice: built plain, and built with -O. Needs `node`.
HERE="$(cd "$(dirname "$0")" && pwd)"
WORK="${WORK:-$HOME/sharp_work/json_bench}"
SHARP="${SHARP:-sharp}"
SHARPC="${SHARPC:-sharpc}"
mkdir -p "$WORK" && cd "$WORK" || exit 1

echo "$($SHARP -V 2>&1 | head -1)"
$SHARPC "$HERE/json_classes.sharp" -o "$WORK/plain" $SHARPC_OPTIONS > "$WORK/build_plain.txt" 2>&1 || { echo "json: did not compile"; grep -A8 "^error" "$WORK/build_plain.txt" | head -40; exit 1; }
$SHARPC "$HERE/json_classes.sharp" -O -o "$WORK/fast" $SHARPC_OPTIONS > "$WORK/build_O.txt" 2>&1 || { echo "json: did not compile with -O"; grep -A8 "^error" "$WORK/build_O.txt" | head -40; exit 1; }

echo "---- Sharp";    $SHARP "$WORK/plain" || exit 1
echo "---- Sharp -O"; $SHARP "$WORK/fast" || exit 1
if command -v node > /dev/null 2>&1; then
    echo "---- JavaScript (node $(node -v))"; node "$HERE/json_classes.js"
else
    echo "(node is not installed: no JavaScript numbers)"
fi
