#!/bin/bash
# Finds the MinGW g++ for the tests of this folder on Windows: run.sh and engine_test.sh `source` it.
# (The build finds the same compiler the same way: build-scripts/steps/mingw.py.)
#
#   MINGW       the folder with g++.exe. Given by you, or found here: the MinGW that ships with CLion,
#               in a Toolbox install or in the newest CLion under Program Files.
#   CRT_FLAG    what g++ needs to link a program with -static, empty for most MinGWs.
#
# THE C LIBRARY. A MinGW links against one of Windows' two C libraries: the old msvcrt or the newer UCRT
# (part of Windows 10 and later). As in the build, UCRT is chosen whenever this MinGW can link it (msvcrt's
# math is 5 to 9 times slower): a small threaded program is linked with -mcrtdll=ucrt first, and only a
# MinGW without UCRT falls back to nothing added.
if [ -z "$MINGW" ]; then
    MINGW="$LOCALAPPDATA/Programs/CLion/bin/mingw/bin"
    if [ ! -x "$MINGW/g++.exe" ]; then
        newest=$(ls -d "/c/Program Files/JetBrains/CLion"*/bin/mingw/bin 2>/dev/null | sort -V | tail -1)
        [ -n "$newest" ] && MINGW="$newest"
    fi
fi
[ -x "$MINGW/g++.exe" ] || { echo "no g++.exe in $MINGW (set MINGW=<folder>)"; exit 1; }
export PATH="$MINGW:$PATH"

CRT_FLAG=""
probe=$(mktemp -d)
printf '#include <thread>\n#include <cstdio>\nint main() { std::thread t([] { char b[8]; snprintf(b, 8, "%%d", 1); }); t.join(); }\n' > "$probe/probe.cpp"
if g++ -std=c++17 -static -pthread -mcrtdll=ucrt "$probe/probe.cpp" -o "$probe/probe.exe" 2> /dev/null; then
    CRT_FLAG="-mcrtdll=ucrt"
elif ! g++ -std=c++17 -static -pthread "$probe/probe.cpp" -o "$probe/probe.exe" 2> /dev/null; then
    echo "this MinGW cannot link a static program ($MINGW)"; rm -rf "$probe"; exit 1
fi
rm -rf "$probe"
