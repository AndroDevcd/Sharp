#!/usr/bin/env bash
# Runs the server in the foreground. Config: DATABASE_URL, JWT_SECRET, HOST, PORT; DB_POOL_SIZE (80).
# SHARP_VM=<file> runs it on that VM (one built from the repository) and not on the installed one;
# SHARP_OPTIONS="-youngmem 32M" gives the VM options (a VM that has them: 0.8.0 does not know -youngmem).
set -euo pipefail
cd "$(dirname "$0")"
exec "${SHARP_VM:-sharp}" ${SHARP_OPTIONS:-} out/conduit
