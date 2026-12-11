#!/bin/sh
# Removes Sharp from this user account: every installed version (the folders bin and versions of ~/.sharp,
# or SHARP_HOME, and the files `current` and `options`) and the PATH line unix-install.sh added. Programs you compiled are
# yours and are not touched. What hone downloaded (the folder packages) and your login (github.token) stay:
# they are not part of an install.
#
#     sh unix-uninstall.sh
#     sh unix-uninstall.sh --root <folder>     another folder (tests, CI); the PATH is then left alone
#
# (To remove ONE version and keep the others:  hone sharp uninstall <version>)
MARK="# Sharp (added by unix-install.sh)"
CUSTOM=""
DEST=${SHARP_HOME:-$HOME/.sharp}
if [ -n "$SHARP_INSTALL_ROOT" ]; then DEST=$SHARP_INSTALL_ROOT; CUSTOM=1; fi
while [ $# -gt 0 ]; do
    case "$1" in
        --root) shift; DEST=$1; CUSTOM=1 ;;
        --root=*) DEST=${1#--root=}; CUSTOM=1 ;;
        *) echo "unix-uninstall.sh: unknown word '$1'   (the only one: --root <folder>)"; exit 2 ;;
    esac
    shift
done
if [ -z "$CUSTOM" ]; then
    for rc in "$HOME/.profile" "$HOME/.bashrc" "$HOME/.zshrc"; do
        if [ -f "$rc" ] && grep -qF "$MARK" "$rc"; then
            grep -vF "$MARK" "$rc" > "$rc.sharp-tmp"; cat "$rc.sharp-tmp" > "$rc"; rm -f "$rc.sharp-tmp"
        fi
    done
fi
if [ -d "$DEST/versions" ] || [ -d "$DEST/compiler" ] || [ -d "$DEST/bin" ]; then
    # (not $DEST/packages and not $DEST/github.token: those are the downloads and the login of the user;
    #  compiler, lib, examples, hone and VERSION.txt are what an install of the old, flat kind left)
    rm -rf "$DEST/bin" "$DEST/versions" "$DEST/current" "$DEST/current.tmp" "$DEST/options" "$DEST/compiler" "$DEST/lib" "$DEST/examples" "$DEST/hone" "$DEST/VERSION.txt" "$DEST/unix-uninstall.sh"
    rmdir "$DEST" 2>/dev/null || true
    echo "Sharp was removed from $DEST (packages and github.token, if there are any, were kept). Open a new terminal: 'sharp' and 'sharpc' are gone from it."
else
    echo "Sharp is not installed in $DEST (nothing to remove)."
fi
