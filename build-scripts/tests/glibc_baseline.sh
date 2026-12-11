#!/bin/bash
# THE GLIBC BASELINE: a Linux program of Sharp (the VM `sharp`, `sdb`, `sharpgui.so`, any CPU) must
# need no glibc symbol version newer than 2.35 (Ubuntu 22.04; Raspberry Pi OS Bookworm has 2.36).
# Prints the highest GLIBC_ version of each file and every symbol above the baseline; exit 1 when a
# file needs more (or is not an ELF file / cannot be read). Also lists GLIBCXX_ / CXXABI_ (libstdc++):
# informational, since the release links libstdc++ statically (steps/package.py).
#
#     bash build-scripts/tests/glibc_baseline.sh build/vm-glibc-x64/sharp build/vm-glibc-arm64/sharp
#     BASELINE=2.34 bash build-scripts/tests/glibc_baseline.sh <file>...
#
# Needs readelf (binutils; reads every CPU's files). The same by hand:  objdump -T <file> | grep -o 'GLIBC_[0-9.]*' | sort -uV
# Why a build on a newer system would need more, and how runtime/glibc_compat.h stops it: that header.
BASELINE=${BASELINE:-2.35}
[ $# -gt 0 ] || { echo "usage: $0 <elf file>..."; exit 2; }
bad=0
for file in "$@"; do
    if [ ! -f "$file" ]; then echo "MISSING $file"; bad=1; continue; fi
    syms=$(readelf --dyn-syms -W "$file" 2>/dev/null)
    if [ -z "$syms" ]; then echo "FAIL    $file: no dynamic symbols (not an ELF file?)"; bad=1; continue; fi
    versions=$(echo "$syms" | grep -o 'GLIBC_[0-9][0-9.]*' | sed 's/GLIBC_//' | sort -uV)
    highest=$(echo "$versions" | tail -n 1)
    [ -n "$highest" ] || highest=none
    # every undefined symbol whose version is above the baseline
    over=$(echo "$syms" | grep -E 'GLIBC_[0-9]' | awk -v base="$BASELINE" '
        function newer(a, b,   x, y, n, i) { n = split(a, x, "."); split(b, y, ".");
            for (i = 1; i <= n; i++) { if ((x[i] + 0) > (y[i] + 0)) return 1; if ((x[i] + 0) < (y[i] + 0)) return 0 } return 0 }
        { for (i = 1; i <= NF; i++) if ($i ~ /@GLIBC_[0-9.]+/) { v = $i; sub(/.*@GLIBC_/, "", v); if (newer(v, base)) print "        " $i } }' | sort -u)
    cxx=$(echo "$syms" | grep -o -E '(GLIBCXX|CXXABI)_[0-9.]+' | sort -uV | tail -n 2 | tr '\n' ' ')
    if [ -n "$over" ]; then
        echo "FAIL    $file: needs glibc $highest (baseline $BASELINE)"; echo "$over"; bad=1
    else
        echo "ok      $file: needs glibc $highest (baseline $BASELINE)${cxx:+   libstdc++: $cxx}"
    fi
done
exit $bad
