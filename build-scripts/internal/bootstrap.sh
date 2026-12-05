#!/bin/bash
# THE CHAIN: builds the compiler from the sources, starting from THE PIN - the one published
# compiler build-scripts/seed.txt names - the way a machine that has nothing else would.   (Linux / WSL)
#
#     bash build-scripts/internal/bootstrap.sh        must end "the chain: OK"
#
# Sharp's compiler is written in Sharp, so only a Sharp compiler can build it. Day to day that is
# the last good build on this machine (build.sh, THE SEED) - a file that exists nowhere else. This
# script proves that the sources can still be reached from a compiler that IS published, in three
# generations:
#
#     1  the pin's compiler compiles the sources          (run by the pin's own VM, where it runs here)
#     2  generation 1 compiles the sources
#     3  generation 2 compiles the sources                 2 and 3 must be the same bytes
#
# It is test 20 of test.sh, the first seed of a machine that has none (build.sh), and the check
# `build.sh snapshot` makes before it moves the pin.
#
# WHEN IT FAILS at generation 1 or 2, the compiler's own source (or the library it is compiled
# with) uses something the pinned compiler does not know. Either take that use out for now, or
# move the pin first: set the change aside, `build.sh snapshot <next version>` from the sources
# that still pass, then put the change back.
#
# Exits 0: the chain holds, and the compiler it built is ~/sharp_work/out/bootstrap/g3/sharpc_boot.
# Exits 2: the pin's zip is not on this machine and could not be downloaded - nothing was checked.
# Exits 1: the chain is broken (or the zip is not the one the pin names).
source "$(dirname "$0")/common.sh"
[ -x "$VM" ] || fail "no Linux VM at $VM: run  bash build-scripts/build.sh  first"
[ -d "$WORK/src/compiler" ] || copy_sources || exit 1

read_pin || exit 2
[ -f "$PIN_ZIP" ] || fetch_pin || { echo "the chain was NOT checked: the pin is $PIN_KIND $PIN_VERSION, and its zip is not here"; exit 2; }
[ "$(sha256sum "$PIN_ZIP" | cut -d' ' -f1)" = "$PIN_SHA" ] \
    || fail "$(basename "$PIN_ZIP") IS NOT THE FILE THE PIN NAMES (another sha256 than build-scripts/seed.txt says): damaged, or built again under the same number. Get the published one."
TOOLCHAIN=$(unpack_toolchain "$PIN_ZIP" "$PIN_KIND-$PIN_VERSION") || exit 1
PINNED_COMPILER=$(ls "$TOOLCHAIN"/shared/compiler/sharpc-v* 2>/dev/null | head -1)
[ -f "$PINNED_COMPILER" ] || fail "no compiler (shared/compiler/sharpc-v...) in $(basename "$PIN_ZIP")"
# the pin's own VM runs its compiler: a newer VM need not be able to. (Where that VM does not run -
# another kind of machine - the VM of the sources has to do.)
PINNED_VM="$TOOLCHAIN/linux/sharp"
"$PINNED_VM" -V > /dev/null 2>&1 || PINNED_VM="$VM"

# the memory the compiler gets on a small machine (build.sh says why)
MEMORY=()
MACHINE_MB=$(awk '/MemTotal/ {print int($2/1024)}' /proc/meminfo)
[ "$MACHINE_MB" -lt 2400 ] && MEMORY=(-mem "$((MACHINE_MB * 3 / 4))mb")

OUT="$WORK/out/bootstrap"; rm -rf "$OUT"; mkdir -p "$OUT/g1" "$OUT/g2" "$OUT/g3"
# generation <number> <vm> <compiler>: the sources compiled into $OUT/g<number>/sharpc_boot.
# (Every generation is written under one name and then moved: the name given to -o is written into the file.)
generation() {
    rm -f "$OUT/sharpc_boot"
    (cd "$WORK/src/compiler" && "$2" "${MEMORY[@]}" "$3" $(find . -name "*.sharp" -not -path "./tests/*" | sort) -j 1 -o "$OUT/sharpc_boot" -L "$STDLIB" > "$OUT/g$1/c.txt" 2>&1)
    [ -f "$OUT/sharpc_boot" ] && [ "$(grep -c '^error' "$OUT/g$1/c.txt")" = 0 ] || return 1
    mv "$OUT/sharpc_boot" "$OUT/g$1/sharpc_boot"
}
broken() {   # broken <generation> <what happened>
    echo "THE CHAIN IS BROKEN at generation $1: $2"
    grep -a -A6 "^error" "$OUT/g$1/c.txt" | cut -c1-190 | head -30
    [ "$(grep -c '^error' "$OUT/g$1/c.txt")" = 0 ] && tail -5 "$OUT/g$1/c.txt" | cut -c1-190
    echo "    (whole output: $OUT/g$1/c.txt; the top of build-scripts/internal/bootstrap.sh says what to do)"
    exit 1
}
echo "the pin: $PIN_KIND $PIN_VERSION   ($(basename "$PIN_ZIP"))"
generation 1 "$PINNED_VM" "$PINNED_COMPILER" || broken 1 "the compiler of $PIN_KIND $PIN_VERSION cannot compile these sources"
# generation 1 is the new compiler in the old compiler's code: the VM of the sources runs it, or the pin's
generation 2 "$VM" "$OUT/g1/sharpc_boot" || generation 2 "$PINNED_VM" "$OUT/g1/sharpc_boot" \
    || broken 2 "the compiler that $PIN_KIND $PIN_VERSION built does not compile the sources"
generation 3 "$VM" "$OUT/g2/sharpc_boot" || broken 3 "the second generation does not compile the sources"
cmp -s "$OUT/g2/sharpc_boot" "$OUT/g3/sharpc_boot" \
    || { echo "THE CHAIN IS BROKEN: generations 2 and 3 are not the same bytes ($OUT/g2, $OUT/g3) - the compiler does not reproduce itself"; exit 1; }
echo "the chain: OK   ($PIN_KIND $PIN_VERSION builds these sources; generations 2 and 3 are the same $(stat -c %s "$OUT/g3/sharpc_boot") bytes)"
