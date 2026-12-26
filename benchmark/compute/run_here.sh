#!/bin/bash
# usage (from Windows, Git Bash):   MSYS_NO_PATHCONV=1 wsl bash "/mnt/c/.../benchmark/compute/run_here.sh" [program ...]
# run.py with this machine's Sharp (env.sh, unless SHARP and SHARPC are already set). RUNS, LANGS, RESULTS, LABEL as run.py takes them.
HERE="$(cd "$(dirname "$0")" && pwd)"
[ -n "$SHARP" ] || source "$HERE/env.sh"
python3 -u "$HERE/run.py" "$@"
