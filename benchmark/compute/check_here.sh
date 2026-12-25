#!/bin/bash
# usage (from Windows, Git Bash):   MSYS_NO_PATHCONV=1 wsl bash "/mnt/c/.../benchmark/compute/check_here.sh" <program> [rounds]
# check.sh with this machine's Sharp (env.sh). A file of its own because a `$` in a command given to `wsl bash -c` from
# Git Bash does not arrive.
HERE="$(cd "$(dirname "$0")" && pwd)"
source "$HERE/env.sh"
bash "$HERE/check.sh" "$@"
