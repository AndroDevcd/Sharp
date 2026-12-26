#!/bin/sh
# Installs Sharp @VERSION@ for the current user. No sudo needed.
#
#     sh unix-install.sh
#     sh unix-install.sh --root <folder>     install into another folder (tests, CI); the PATH is then left alone
#                                            (the environment variable SHARP_INSTALL_ROOT does the same)
#
# What it does: Sharp lives in ~/.sharp (SHARP_HOME chooses another folder), every version SIDE BY SIDE:
#
#     bin/                the starters on your PATH: sharp  sdb  sharpc  hone (each version carries its own: `hone sharp use` puts them here;
#                         they run the version named in `current`)
#     versions/<version>/ one whole version: sharp-vm (the VM), sharp-vm-debug (the debug VM: `sharp --debug`), sdb, sharpgui.so,
#                         compiler, lib, examples, hone, VERSION.txt
#     current             a text file: the version in use
#     options             the settings of the tools (memory), written by `hone config`; only a full uninstall removes it
#     packages/           what hone downloaded (shared by every version; no install or uninstall removes it)
#
# This installer adds the version it came with as versions/<version>/ (an installed version of the same
# number is replaced, no other is touched), makes it the one in use, adds <root>/bin to your PATH (one
# marked line in your shell's start-up files) and compiles and runs a small program to prove that it works.
# An older install in the flat layout (sharp in bin, compiler and lib beside it) is moved to
# versions/<its version> first.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
SHARED="$HERE/../shared"
MARK="# Sharp (added by unix-install.sh)"
CUSTOM=""
DEST=${SHARP_HOME:-$HOME/.sharp}
if [ -n "$SHARP_INSTALL_ROOT" ]; then DEST=$SHARP_INSTALL_ROOT; CUSTOM=1; fi
while [ $# -gt 0 ]; do
    case "$1" in
        --root) shift; DEST=$1; CUSTOM=1 ;;
        --root=*) DEST=${1#--root=}; CUSTOM=1 ;;
        *) echo "unix-install.sh: unknown word '$1'   (the only one: --root <folder>)"; exit 2 ;;
    esac
    shift
done
mkdir -p "$DEST"
DEST=$(cd "$DEST" && pwd)
# what the starters and the proof below use: this root, and no version chosen by the environment
SHARP_INSTALL_ROOT=$DEST
export SHARP_INSTALL_ROOT
unset SHARP_VERSION

# the version this zip holds: the first line of its VERSION.txt, "Sharp 0.7.0"
VERSION=@VERSION@
if [ -f "$HERE/../VERSION.txt" ]; then
    FIRST=$(head -n 1 "$HERE/../VERSION.txt" | tr -d '\r')
    SECOND=$(printf '%s\n' "$FIRST" | awk '{print $2}')
    [ -n "$SECOND" ] && VERSION=$SECOND
fi
case "$VERSION" in
    ""|*[!A-Za-z0-9._+-]*|.*) echo "This script must stay inside the unpacked sharp-@VERSION@ folder: VERSION.txt is not readable there."; exit 1 ;;
esac

# the platform this archive is for (VERSION.txt: `platform: linux-arm64`) against what this machine looks like. A zip made for
# another platform has a VM that cannot run here; only a warning is given (the proof at the end is the real check), because
# `uname -m` can be wrong in the other direction (a 64-bit kernel under a 32-bit Raspberry Pi OS says aarch64: the
# userland's pointer size, `getconf LONG_BIT`, is what counts)
PLATFORM=""
HERE_IS=""
if [ -f "$HERE/../VERSION.txt" ]; then
    PLATFORM=$(grep '^platform:' "$HERE/../VERSION.txt" | head -n 1 | sed 's/^platform:[[:space:]]*//' | tr -d '\r')
fi
if [ -n "$PLATFORM" ]; then
    MACHINE=$(uname -m)
    BITS=$(getconf LONG_BIT 2>/dev/null || echo 64)
    case "$MACHINE:$BITS" in
        x86_64:64|amd64:64) HERE_IS=linux-x64 ;;
        x86_64:32|i?86:*) HERE_IS=linux-x86 ;;
        aarch64:64|arm64:64) HERE_IS=linux-arm64 ;;
        aarch64:32|armv7*:*|armv8l:*|armhf:*) HERE_IS=linux-arm32 ;;
    esac
    if [ -n "$HERE_IS" ] && [ "$HERE_IS" != "$PLATFORM" ]; then
        echo "WARNING: this archive is for $PLATFORM, but this machine looks like $HERE_IS ($MACHINE, $BITS-bit userland)."
        echo "         Its VM probably does not run here: the right archive is sharp-$VERSION-$HERE_IS.tar.gz. Going on; the test program at the end tells."
    fi
fi

if [ ! -f "$HERE/sharp-vm" ] || [ ! -f "$HERE/starter" ] || [ ! -d "$SHARED/lib" ] || [ ! -d "$SHARED/compiler" ]; then
    echo "This script must stay inside the unpacked sharp-@VERSION@ folder: it needs the"
    echo "'shared' folder next to the 'linux' folder. Unpack the whole archive and run it from there."
    exit 1
fi

VERSIONS="$DEST/versions"
TARGET="$VERSIONS/$VERSION"
echo "Installing Sharp $VERSION into $DEST ..."
mkdir -p "$VERSIONS" "$DEST/bin"

# ---- an install of the OLD kind (flat: bin/sharp, compiler/ and lib/ right under the root): its files move,
# whole and not deleted, to versions/<the old version>/ - so it stays usable beside this one
if [ -d "$DEST/compiler" ]; then
    OLD=old
    if [ -f "$DEST/VERSION.txt" ]; then
        OLDSECOND=$(head -n 1 "$DEST/VERSION.txt" | tr -d '\r' | awk '{print $2}')
        case "$OLDSECOND" in ""|*[!A-Za-z0-9._+-]*|.*) ;; *) OLD=$OLDSECOND ;; esac
    fi
    OLDDIR="$VERSIONS/$OLD"
    COUNT=1
    while [ -e "$OLDDIR" ]; do COUNT=$((COUNT + 1)); OLDDIR="$VERSIONS/$OLD-$COUNT"; done
    echo "The OLD layout of Sharp was found in $DEST: moving it to $OLDDIR (nothing is deleted) ..."
    mkdir -p "$OLDDIR"
    for part in bin/sharp bin/sdb bin/sharpgui.so compiler lib examples hone VERSION.txt; do
        [ -e "$DEST/$part" ] && mv "$DEST/$part" "$OLDDIR/"
    done
fi

# ---- the new version is written to <version>.part and renamed when it is whole
rm -rf "$TARGET.part"
mkdir -p "$TARGET.part"
cp "$HERE/sharp-vm" "$TARGET.part/"
chmod +x "$TARGET.part/sharp-vm"
# the debug VM: what `sharp --debug` runs
[ -f "$HERE/sharp-vm-debug" ] && cp "$HERE/sharp-vm-debug" "$TARGET.part/" && chmod +x "$TARGET.part/sharp-vm-debug"
# sdb, the debugger
[ -f "$HERE/sdb" ] && cp "$HERE/sdb" "$TARGET.part/" && chmod +x "$TARGET.part/sdb"
# the GUI's native library goes beside the VM: std.guikit loads it from the VM's own folder
[ -f "$HERE/sharpgui.so" ] && cp "$HERE/sharpgui.so" "$TARGET.part/"
cp "$HERE/../VERSION.txt" "$TARGET.part/" 2>/dev/null || true
cp -r "$SHARED/compiler" "$SHARED/lib" "$SHARED/examples" "$TARGET.part/"
# hone, the package manager
[ -d "$SHARED/hone" ] && cp -r "$SHARED/hone" "$TARGET.part/"
# the starters this version brings: `hone sharp use` puts them in bin/ when the version becomes the one in use
mkdir -p "$TARGET.part/starters"
cp "$HERE/starter" "$HERE/sharpc" "$TARGET.part/starters/"
[ -f "$HERE/hone" ] && cp "$HERE/hone" "$TARGET.part/starters/"
chmod 755 "$TARGET.part/starters/"*
if [ ! -x "$TARGET.part/sharp-vm" ] || [ ! -d "$TARGET.part/lib" ]; then
    echo "The files could not be copied to $DEST."
    exit 1
fi
# an installed version of this same number is replaced now that the new one is whole
rm -rf "$TARGET.old"
[ -e "$TARGET" ] && mv "$TARGET" "$TARGET.old"
mv "$TARGET.part" "$TARGET"
rm -rf "$TARGET.old"

# ---- the starters, in bin/ (each written beside its place and renamed over it, so one that is running is never cut)
put() {
    cp "$1" "$2.new"
    chmod 755 "$2.new"
    mv -f "$2.new" "$2"
}
put "$HERE/starter" "$DEST/bin/sharp"
put "$HERE/starter" "$DEST/bin/sdb"
put "$HERE/sharpc" "$DEST/bin/sharpc"
[ -f "$HERE/hone" ] && put "$HERE/hone" "$DEST/bin/hone"
cp "$HERE/unix-uninstall.sh" "$DEST/" 2>/dev/null || true

# ---- this version is the one in use: `current` is written to a temporary file and renamed
printf '%s' "$VERSION" > "$DEST/current.tmp"
mv -f "$DEST/current.tmp" "$DEST/current"

# ---- the PATH: one line, in the files your shell reads when it starts (not for a root that was named)
if [ -z "$CUSTOM" ]; then
    LINE="export PATH=\"$DEST/bin:\$PATH\"  $MARK"
    for rc in "$HOME/.profile" "$HOME/.bashrc" "$HOME/.zshrc"; do
        # .profile is always given the line; the others only when you already have them
        if [ "$rc" != "$HOME/.profile" ] && [ ! -f "$rc" ]; then continue; fi
        if [ -f "$rc" ] && grep -qF "$MARK" "$rc"; then
            # (grep -v says "failed" when no other line is left: the steps are not chained on it)
            grep -vF "$MARK" "$rc" > "$rc.sharp-tmp" || true
            cat "$rc.sharp-tmp" > "$rc"
            rm -f "$rc.sharp-tmp"
        fi
        printf '%s\n' "$LINE" >> "$rc"
    done
fi

# ---- the proof, through the starters in bin/: compile and run the example, ask hone
WORK=$(mktemp -d)
HONE_SAID=""
if "$DEST/bin/sharpc" "$TARGET/examples/hello.sharp" -o "$WORK/hello" > "$WORK/compile.txt" 2>&1 \
   && "$DEST/bin/sharp" "$WORK/hello" > "$WORK/run.txt" 2>&1 && grep -q "Hello from Sharp" "$WORK/run.txt" \
   && { [ ! -d "$TARGET/hone" ] || HONE_SAID=$("$DEST/bin/hone" --version 2>&1); }; then
    echo ""
    grep "Hello from Sharp" "$WORK/run.txt"
    [ -n "$HONE_SAID" ] && echo "$HONE_SAID"
    echo ""
    echo "Sharp $VERSION is installed, and is the version in use."
    [ -z "$CUSTOM" ] && echo "Open a NEW terminal (so it sees the new PATH), then from any folder:"
    echo "    sharpc myprogram.sharp -o myprogram"
    echo "    sharp myprogram"
    echo "Another version of Sharp, beside this one:  hone sharp list,  hone sharp use <version>"
    echo "An example to start from: $TARGET/examples/hello.sharp"
    rm -rf "$WORK"
else
    echo ""
    echo "Sharp was copied to $DEST, but the test program did not run. What it said:"
    if [ -n "$HERE_IS" ] && [ "$HERE_IS" != "$PLATFORM" ]; then
        echo "(this archive is for $PLATFORM and this machine is $HERE_IS: that is the likely cause)"
    fi
    tail -15 "$WORK/compile.txt" 2>/dev/null
    tail -5 "$WORK/run.txt" 2>/dev/null
    [ -n "$HONE_SAID" ] && echo "$HONE_SAID"
    echo "(the full output is in $WORK)"
    exit 1
fi
