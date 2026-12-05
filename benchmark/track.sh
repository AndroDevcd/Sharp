#!/bin/bash
# TRACK: every benchmark of this folder, run for one published version of Sharp, and kept in benchmark/history.
# (Linux / WSL)
#
#   bash benchmark/track.sh 0.6.1        a published version named in track_settings.json, from its release zip
#   bash benchmark/track.sh new          every version in track_settings.json that history/data does not have yet
#   bash benchmark/track.sh dev          the build of this repository, to look at a change: never kept
#
# EVERYTHING it does comes from track_settings.json: the versions and where their releases are, how a
# release is laid out, how programs are built, and the work each program does. That file is the record of
# how every kept number was measured; read it first.
#
# A version is measured once, when it is released, and kept: a version history/data already has is not
# measured again (AGAIN=1 does, for a run that went wrong). Only published versions are kept.
#
# It runs, for that version:
#     kostya    brainfuck, base64, json, matmul, primes - Sharp built with -O, and the C next to them
#     game      the six Benchmarks Game programs - Sharp -O, and C
#     io        file I/O - Sharp -O, and C
#     sweep     the small benchmarks against JavaScript - Sharp plain, -O, and Node   (left out without node)
# and writes
#     history/data/<version>.tsv     every number of the run, with the machine it ran on
#     history/<version>.md           the same as tables
#     history/README.md              one table per machine: each test, each version side by side
# Numbers are compared only on one machine. Keep the machine quiet while it runs (about 10 minutes a version).
#
# Environment:
#   SET         kostya | game | io | sweep: run one set, keep the other numbers the version has (implies AGAIN)
#   AGAIN       1: measure a version that history/data already has
#   WORK        where programs are built           (default ~/sharp_track)
HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(dirname "$HERE")
SETTINGS="$HERE/track_settings.json"
WORK=${WORK:-$HOME/sharp_track}
mkdir -p "$WORK" "$HERE/history/data"

# setting <key> <key> ...: one value of track_settings.json (a list comes out as words; nothing when it is not there)
setting() {
    python3 -c '
import json, sys
value = json.load(open(sys.argv[1]))
for key in sys.argv[2:]:
    value = value.get(key) if isinstance(value, dict) else None
if isinstance(value, list): value = " ".join(str(v) for v in value)
print("" if value is None else value)' "$SETTINGS" "$@"
}
versions() { python3 -c 'import json, sys; print(" ".join(k for k in json.load(open(sys.argv[1]))["versions"] if k != "about"))' "$SETTINGS"; }

case "$1" in
    "") echo "track.sh: say a version ($(versions)), new, or dev"; exit 2 ;;
    new)
        for v in $(versions); do
            [ -f "$HERE/history/data/$v.tsv" ] && continue
            bash "$0" "$v" || exit 1
        done
        exit 0 ;;
esac

# ---- which Sharp
VERSION=$1
LIB=""; LIB_FLAG=""; SOURCES=""
if [ "$VERSION" = dev ]; then
    SHARP="$HOME/sharp_work/sharp_dev/sharp"
    SHARPC="$SHARP $HOME/sharp_work/out/boot/sharpc_boot"
    # (the library goes to the runners on its own, which quote it: the repository's path may have spaces)
    LIB="$REPO/stdlib"; LIB_FLAG="-stdlib"; LIBRARY=$LIB
    SHARPC_FLAGS=$(setting release_layout compiler_flags); SHARP_FLAGS=$(setting release_layout runtime_flags)
else
    zip=$(setting versions "$VERSION" zip)
    [ -n "$zip" ] || { echo "track.sh: $VERSION is not in track_settings.json (versions: $(versions))"; exit 2; }
    if [ -f "$HERE/history/data/$VERSION.tsv" ] && [ -z "$SET" ] && [ "$AGAIN" != 1 ]; then
        echo "track.sh: $VERSION was measured already (history/data/$VERSION.tsv): a version is measured once."
        echo "          AGAIN=1 measures it again, SET=<set> one set of it."
        exit 1
    fi
    [ -f "$REPO/$zip" ] || { echo "track.sh: no release at $zip"; exit 1; }
    name=$(basename "$zip" .zip)
    place="$WORK/releases/$name"
    if [ -n "$(setting versions "$VERSION" compiler)" ]; then
        # a version with a layout of its own: unpacked as it is, the paths come from its entry
        [ -d "$place" ] || { mkdir -p "$place" && python3 -c "import zipfile,sys; zipfile.ZipFile(sys.argv[1]).extractall(sys.argv[2])" "$REPO/$zip" "$place" || exit 1; }
        SHARPC="$place/$(setting versions "$VERSION" compiler)"
        SHARP="$place/$(setting versions "$VERSION" runtime)"
        chmod +x "$SHARPC" "$SHARP"
        LIB="$place/$(setting versions "$VERSION" library)"
        LIB_FLAG=$(setting versions "$VERSION" library_flag)
        SHARPC_FLAGS=$(setting versions "$VERSION" compiler_flags)
        SHARP_FLAGS=$(setting versions "$VERSION" runtime_flags)
        programs=$(setting versions "$VERSION" programs)
        [ -n "$programs" ] && SOURCES="$REPO/$programs"
        LIBRARY=$LIB
        [ -d "$LIBRARY" ] || { echo "track.sh: no library at $LIBRARY"; exit 1; }
    else
        # a release laid out as release_layout says: put together as an installer does
        if [ ! -x "$place/bin/sharpc" ]; then
            rm -rf "$place" "$WORK/unpack" && mkdir -p "$WORK/unpack" "$place/bin"
            python3 -c "import zipfile,sys; zipfile.ZipFile(sys.argv[1]).extractall(sys.argv[2])" "$REPO/$zip" "$WORK/unpack" || exit 1
            cp -r "$WORK/unpack/$name/$(setting release_layout shared)/"* "$place/"
            cp "$WORK/unpack/$name/$(setting release_layout bin)/"* "$place/bin/"
            chmod +x "$place/bin/"*
            rm -rf "$WORK/unpack"
        fi
        SHARP="$place/bin/sharp"; SHARPC="$place/bin/sharpc"
        SHARPC_FLAGS=$(setting release_layout compiler_flags); SHARP_FLAGS=$(setting release_layout runtime_flags)
        # the library the compiler really uses: an error in a small program names the library file
        mkdir -p "$WORK/probe"
        printf 'mod main;\nimport ( std.io );\ndef main() { f := new file("x"); f.no_such_member(); }\n' > "$WORK/probe/probe.sharp"
        LIBRARY=$( (cd "$WORK/probe" && "$SHARPC" probe.sharp -o probe 2>&1) | grep -o "/[^:]*/std/io/file.sharp" | head -1)
        LIBRARY=${LIBRARY%/std/io/file.sharp}
        case "$LIBRARY" in
            "$place"/*) ;;
            *) echo "track.sh: $VERSION's compiler does not use its own library (it uses '${LIBRARY:-?}', not one in $place)"; exit 1 ;;
        esac
    fi
    said=$("$SHARPC" -V 2>&1 | head -1)
    echo "$said" | grep -q "$VERSION" || { echo "track.sh: the compiler of $zip says '$said', not $VERSION"; exit 1; }
fi
[ -x "${SHARP%% *}" ] || { echo "track.sh: no Sharp at $SHARP"; exit 1; }
VM=$($SHARP -V 2>&1 | head -1)
MACHINE="$(grep -m1 'model name' /proc/cpuinfo | cut -d: -f2 | sed 's/^ *//'), $(nproc) threads, $(awk '/MemTotal/ {printf "%.0f", $2/1048576}' /proc/meminfo) GB"
DATA="$HERE/history/data/$VERSION.tsv"
[ "$VERSION" = dev ] && DATA="$WORK/dev.tsv"
echo "track: Sharp $VERSION ($VM) on $MACHINE"
echo "       library: ${LIBRARY:-the one of this repository}${SOURCES:+, programs: $SOURCES}"

RUNS=$(setting runs)
[ "$VERSION" != dev ] && [ -n "$(setting versions "$VERSION" runs)" ] && RUNS=$(setting versions "$VERSION" runs)
SHARP_BUILD=$(setting builds sharp)
# what every runner is given: this version's compiler, runtime, library and options
TIMEOUT=$(setting timeout_seconds)
[ "$VERSION" != dev ] && [ -n "$(setting versions "$VERSION" timeout_seconds)" ] && TIMEOUT=$(setting versions "$VERSION" timeout_seconds)
export SHARP SHARPC SHARPC_FLAGS SHARP_FLAGS LIB LIB_FLAG SOURCES TIMEOUT
flags_of() { [ "$1" = O ] && echo "$SHARP_BUILD"; }

ROWS="$WORK/rows_$VERSION.tsv"; : > "$ROWS"      # set, test, build, seconds, memory MB, note
row() { printf '%s\t%s\t%s\t%s\t%s\t%s\n' "$@" >> "$ROWS"; }
wanted() { [ -z "$SET" ] || [ "$SET" = "$1" ]; }
# rows_of <set> <results file>: the lines  name | input | output | seconds | memory  of kostya/run.sh and io/run.sh
rows_of() {
    while IFS='|' read -r name input output seconds memory; do
        name=$(echo $name); seconds=$(echo $seconds); memory=$(echo $memory)
        [ -z "$name" ] || [ "$name" = done ] && continue
        if [ "$seconds" = FAILED ]; then row "$1" "$name" $label "" "" "failed"; else row "$1" "$name" $label "$seconds" "$memory" ""; fi
    done < "$2"
}

# ---- kostya
if wanted kostya; then
    entries=$(setting kostya json entries)
    for label in O c; do
        echo "== kostya $label"
        ONLY= C_BUILD=$(setting builds c) JSON_ENTRIES=$entries \
            BASE64_BYTES=$(setting kostya base64 bytes) BASE64_TIMES=$(setting kostya base64 times) \
            MATMUL_SIZE=$(setting kostya matmul size) \
            PRIMES_UP_TO=$(setting kostya primes up_to) PRIMES_PREFIX=$(setting kostya primes prefix) \
            OUT="$WORK/kostya_$VERSION" bash "$HERE/kostya/run.sh" $label $(flags_of $label) > /dev/null 2>&1
        rows_of kostya "$WORK/kostya_$VERSION/results_$label.txt"
    done
fi

# ---- game: test|language|n|status|seconds|cpu seconds|memory
if wanted game; then
    echo "== game"
    OUT="$WORK/game_$VERSION" RESULTS="$WORK/game_$VERSION/results" RUNS=$RUNS SIZE=track C_BUILD=$(setting builds c_game) \
        bash "$HERE/game/run.sh" c sharp_O > /dev/null 2>&1
    while IFS='|' read -r t lang n status seconds cpu memory; do
        build=$lang; [ $lang = sharp ] && build=plain; [ $lang = sharp_O ] && build=O
        if [ "$status" = ok ]; then row game "$t" $build "$seconds" "$memory" ""; else row game "$t" $build "" "" "$status"; fi
    done < "$WORK/game_$VERSION/rows.txt"
fi

# ---- io
if wanted io; then
    for label in O c; do
        echo "== io $label"
        C_BUILD=$(setting builds c) RUNS=$RUNS \
            FILEIO_MEGABYTES=$(setting io fileio megabytes) FILEIO_ROUNDS=$(setting io fileio rounds) \
            OUT="$WORK/io_$VERSION" bash "$HERE/io/run.sh" $label $(flags_of $label) > /dev/null 2>&1
        rows_of io "$WORK/io_$VERSION/results_$label.txt"
    done
fi

# ---- sweep: the milliseconds of one round (written for the newest language: older versions cannot build it)
if wanted sweep && command -v node > /dev/null && [ -z "$SOURCES" ]; then
    echo "== sweep"
    WORK="$WORK/sweep_$VERSION" bash "$HERE/sweep/run.sh" > "$WORK/sweep_$VERSION.txt" 2>&1
    awk 'found && NF >= 6 { printf "sweep\t%s\tnode\t%.6f\t\t\nsweep\t%s\tplain\t%.6f\t\t\nsweep\t%s\tO\t%.6f\t\t\n", $1, $2/1000, $1, $3/1000, $1, $4/1000 }
         /^benchmark / { found = 1 }' "$WORK/sweep_$VERSION.txt" >> "$ROWS"
fi

# ---- keep it: a set that was not run keeps the rows it had
if [ -f "$DATA" ] && [ -n "$SET" ]; then grep -v "^#" "$DATA" | awk -F'	' -v only="$SET" '$1 != only' >> "$ROWS"; fi
{
    echo "# version	$VERSION"
    echo "# vm	$VM"
    echo "# date	$(date +%Y-%m-%d)"
    echo "# machine	$MACHINE"
    echo "# library	${LIBRARY#$WORK/}"
    echo "# runs	$RUNS"
    sort -t$'\t' -k1,1 -k2,2 -k3,3 "$ROWS"
} > "$DATA"
if [ "$VERSION" = dev ]; then echo "dev numbers (not kept): $DATA"; exit 0; fi
python3 "$HERE/history/history.py" "$HERE/history" || exit 1
echo "kept: $DATA   (tables: history/$VERSION.md, history/README.md)"
