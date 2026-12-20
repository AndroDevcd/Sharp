#!/usr/bin/env bash
# Builds the server: out/conduit. The Sharp that builds and runs it is the one in use (`hone sharp use <version>`),
# or the one SHARP_VERSION names; SHARP_LIBRARY=<folder> builds against that standard library (the repository's stdlib).
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p out
LIBRARY=()
[ -z "${SHARP_LIBRARY:-}" ] || LIBRARY=(-stdlib "$SHARP_LIBRARY")
sharpc src/app.sharp src/tools.sharp src/statements.sharp src/reads.sharp -O -o out/conduit "${LIBRARY[@]}"
ls -l out/conduit
