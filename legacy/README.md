# legacy

Things that are no longer part of the project but are kept in case they are needed.

## sharpc++.zip - the C++ compiler

Until 15 Nov 2026 the Sharp compiler was a C++ program in `lib/grammar`. The compiler is now
`compiler/`, written in Sharp and compiled by itself; every release carries it
(`sharp-<version>.zip`, on the GitHub Releases page). The C++ one was archived here so the tree holds one compiler.

The archive is a complete snapshot taken from the commit before the move - everything the C++
compiler needs to build, with the paths it had:

```
sharpc++/
  lib/grammar/       the compiler
  lib/core/          shared with the VM at the time (opcodes, the executable's format)
  lib/util/          shared helpers
  main.cpp  stdimports.h  CMakeLists.txt  build.sh
```

Its version is 0.4.0 (the same language version as the first release of the Sharp-written compiler).

### Building it again

Unzip it anywhere and, inside `sharpc++/`:

```
g++ -std=c++17 -O1 -w -pthread -DMAKE_COMPILER \
    main.cpp lib/util/*.cpp lib/util/zip/*.cpp lib/core/*.cpp lib/core/opcode/*.cpp \
    $(find lib/grammar -name '*.cpp') -o sharpc -lrt -lm
```

or with CMake: set `SHARPC` in `CMakeLists.txt` (the line `#set(SHARPC "build")`) and build the
`Sharpc` target. Always run it with `-j 1`: its multi-threaded front end has a race.

This was checked when the archive was made: the unzipped copy builds and compiles a program that runs.

### Its licence

Sharp is under the Apache License 2.0 (`LICENSE` at the top of the repository), with one exception
inside this archive: the folder `lib/util/zip` is built on SCZ, the Simple Compression Utilities and
Library (http://scz-compress.sourceforge.net/), which is under the GNU Lesser General Public License,
version 2. The Apache header on those files is wrong for the SCZ parts. That code only made large
compiled programs smaller; it was taken out of the VM on 25 Nov 2026 and is in no release after that.

### Why it might be needed

- To compare what the two compilers do with the same program (the tests under `compiler/tests`
  did this while the new compiler was being written; they use a C++ compiler binary when one is
  given, and the expected outputs they compare with are stored in the test files).
- To rebuild the Sharp-written compiler from nothing but source on a machine that has no release:
  the C++ compiler compiles `compiler/` (with the standard library), and the result compiles itself.
  With a release at hand this is not needed - the released compiler compiles the next one.

Comments in `compiler/` that say "C++ comparison: ..." point into this archive (its `lib/grammar` folder).
