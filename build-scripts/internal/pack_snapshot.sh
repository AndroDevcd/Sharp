#!/bin/bash
# Packs a snapshot: snapshots/sharp-snapshot-<version>.zip, and moves the pin to it.
# THE LAST STEP OF  build.sh snapshot <version>  - not run on its own.   (Linux / WSL)
#
# A snapshot is a release without the extras: what it takes to compile and run Sharp, and no more.
#
#   sharp-<version>/
#     VERSION.txt
#     windows/   win-install.cmd  win-uninstall.cmd  sharp.exe  sharpc.cmd     (when built on a Windows PC)
#     linux/     unix-install.sh  unix-uninstall.sh  sharp      sharpc
#     shared/    compiler/  lib/  examples/hello.sharp   (the installers build it to prove themselves)
#
# No debugger, no GUI library, no plugin. It packs what build.sh laid out in build/install-dev/.
source "$(dirname "$0")/common.sh"
V=$LANGUAGE_VERSION
D="$REPO/build/install-dev/sharp-$V"
[ -x "$D/linux/sharp" ] && [ -f "$D/shared/compiler/sharpc-v$V" ] || fail "nothing to pack in $D: run  bash build-scripts/build.sh snapshot <version>"
ZIP=$(zip_of snapshot "$V")
[ -e "$ZIP" ] && fail "$(basename "$ZIP") already exists: a snapshot is never replaced - take the next version number"
rm -f "$D"/linux/sdb "$D"/windows/sdb.exe "$D"/linux/sharpgui.so "$D"/windows/sharpgui.dll
if [ ! -f "$D/windows/sharp.exe" ]; then rm -rf "$D/windows"; echo "NOTE: no Windows VM in this snapshot (it was made on Linux alone)"; fi
mkdir -p "$(dirname "$ZIP")"
python3 - "$(dirname "$D")" "sharp-$V" "$ZIP" <<'EOF' || fail "the snapshot could not be packed (python3 is needed)"
import os, sys, zipfile
stage, top, target = sys.argv[1:4]
with zipfile.ZipFile(target, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
    for folder, folders, files in os.walk(os.path.join(stage, top)):
        folders.sort()
        for name in sorted(files):
            path = os.path.join(folder, name)
            z.write(path, os.path.relpath(path, stage))
EOF
write_pin snapshot "$V" || exit 1
echo "snapshot: $ZIP   ($(( $(stat -c %s "$ZIP") / 1024 )) KB; language $V, VM $VM_VERSION)"
