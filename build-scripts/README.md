# Building, testing and releasing Sharp

Three scripts do everything. They are Python: `python3` on Linux and in WSL, `python` on Windows.

| To | Run | Where | Time |
|---|---|---|---|
| build Sharp | `python3 build-scripts/build.py` | Linux / WSL | minutes the first time, then seconds |
| install what is in the repository now, as a development build (no release) | `build-scripts/build.py install` | Linux / WSL / Raspberry Pi, or Windows | about a minute once everything was built before |
| install only the standard library of the repository into the Sharp installed here (after a change to the library alone) | `build-scripts/build.py install library` | anywhere | seconds |
| test it | `test.py` (at the top of the repository) | Windows, or Linux / WSL | quick: a few minutes; `full`: 14 minutes on Linux, 8 more for the Windows half |
| keep the state between two releases as a snapshot | `python build-scripts\build.py snapshot 0.7.1` | Windows only: a snapshot holds both VMs, and is refused on Linux alone | a few minutes |
| make a release on GitHub's machines | `release.py set-version 0.7.5`, the change list's section, commit, merge into master, `git tag v0.7.5 && git push origin v0.7.5` | anywhere; `.github/workflows/release.yml` builds, tests and packs, and makes a DRAFT release - publish it by hand, and `site.yml` rebuilds the website | 35 minutes |
| make a release here | `python build-scripts\release.py 0.7.1` | Windows | 25 minutes |

Each script starts with a text that says what it does, its words, and what it prints
(`test.py help` prints it).

```
test.py                      (at the top of the repository) every test: chooses the tests, runs them, adds up the result

build-scripts/
  build.py                   the VM and the compiler          (build.py compiler = only the compiler, 10 seconds;
                                                               build.py install = and install them here, as a development build)
  release.py                 build + test + pack the zip      (release.py 0.7.1 install = also install it on this PC)
  install_from_source.py     a Raspberry Pi: builds the VM there and installs Sharp with it
  embed_sni_header.py        after a change to runtime/sni/sni.h: the copy of it the compiler carries
  seed.txt                   the pin: the published compiler that builds these sources ("The chain", below)

  steps/                     what the scripts above are made of - one file for each kind of work:
    places.py                  where things are: the repository, the work folder, the version numbers
    shell.py                   running programs and reading what they print
    sources.py                 copying the sources into the work folder; writing the version into them; git
    vm.py                      the VM and the debugger, from their C++ (Linux, Windows, ARM)
    mingw.py                   Windows: finding the MinGW g++
    compiler.py                the compiler compiles itself: from the pin, the day-to-day build
    chain.py                   the pin, the three-generation check, toolchains
    release_compilers.py       the three compilers a release ships, and the checks on them
    gui_library.py             sharpgui.so / sharpgui.dll
    plugin.py                  the CLion plugin
    package.py                 laying out and packing: development build, snapshot, release
    development.py             build, install, install library, snapshot
    testing.py                 the numbered tests, the parts, the suite alone, one program
    checking.py                `test.py check`: changed files -> groups (tests/test_map.txt, test_map.py), what it builds and runs
    test_map.py                reads tests/test_map.txt: a path prefix -> the suite groups and numbered tests it asks for
    capacity.py                how many tests and compiles run at once, from the free memory
    suite.py                   building and judging the suite (calls compiler/tests/suite_program.sh)

  zip-contents/              what every zip carries: the installers, uninstallers and the starters (`sharp`, `sdb`,
                             `sharpc`, `hone`). They are bash and cmd, not Python: they run on a machine that has
                             nothing but the zip. windows/shim/sharp_shim.c is the Windows `sharp.exe` starter, a
                             few KB of C that steps/vm.py (build_shim) compiles with the MinGW.
  tests/                     install_layout.py: the installers, uninstallers and starters, in a temporary root
```

## How Sharp is installed: every version side by side

The installers (`win-install.cmd`, `unix-install.sh`), `build.py install` and `install_from_source.py` all put a
version in its own folder and never overwrite another:

```
%LOCALAPPDATA%\Sharp\   (Linux / WSL / Pi: ~/.sharp/)
  bin\                 the starters on the PATH; they never change between versions
                       sharp.exe  sdb.exe  (the same ~6 KB program: it starts versions\<current>\<its own name>)
                       sharpc.cmd  hone.cmd   (Linux: sharp  sdb  sharpc  hone, shell scripts)
  versions\<version>\  a whole version: sharp.exe sdb.exe sharpgui.dll compiler\ lib\ examples\ hone\ VERSION.txt
                       <version> = the second word of the zip's VERSION.txt: 0.7.0, 0.7.1-dev (build.py install), 0.7.1-snapshot
  current              a text file: the version in use ("0.7.0", no line end needed)
  packages\ github.token   hone's; no install, uninstall or prune removes them
```

- A version is written to `versions\<v>.part` and renamed when whole; `current` is written to a temporary file and
  renamed. Installing the version that is already there replaces only that folder (on Windows it stops, changing
  nothing, when a program of it is running). A plain install makes the installed version the one in use.
- The starters read `current`; `SHARP_VERSION=<v>` overrides it for one run (also for `sharpc` and `hone`);
  `SHARP_INSTALL_ROOT=<folder>` makes them (and the installers) use another root. They tell the programs they start
  `SHARP_ROOT=<root>`; the `hone` starter also sets `HONE_HOME=<root>\versions\<current>`.
  Without `current`: `sharp: no Sharp version is selected: run  hone sharp use <version>`; with a version that is
  not there: `... version 0.7.0 is not installed`.
- The Windows `bin\sharp.exe` is native (`zip-contents/windows/shim/sharp_shim.c`): a `.cmd` would add the start of
  cmd.exe to every program run. It is built wherever the Windows VM is (`vm.build_vm` -> `vm.build_shim`, into
  `cmake-build-windows-vm/starter.exe`) and ships as `windows/starter.exe`; the installer copies it as `sharp.exe` and `sdb.exe`.
- An install of the OLD flat kind (`bin\sharp.exe` a VM, `compiler\` and `lib\` under the root) is moved to
  `versions\<its version>` by the next install (nothing is deleted).
- The installers take `/root <folder>` (Windows, with `/quiet`) and `--root <folder>` (Linux): another root, and the
  PATH is left alone. `build.py install library` replaces the library of the version in use, and only when that is a `-dev` one.
- Test: `python build-scripts\tests\install_layout.py` (Windows) and `python3 build-scripts/tests/install_layout.py` (WSL / Linux),
  `--timing` adds 50 runs through the starter against 50 direct. Nothing touches the Sharp installed on the machine.

The tests themselves are bash scripts and stay where what they test is:

```
compiler/tests/    the compiler, the suite's runs (suite_runner.sh, kindcheck.sh, gc_stress.sh, arm_suite.sh,
                   windows_suite.sh), compatibility.sh
debugger/tests/    run.sh (Linux), run_windows.sh (Git Bash)
tests/vm/          accessor_shape.sh: the machine code of the object accessors
tests/cffi/        calls to C (extern blocks), in seconds:
                     engine_test.sh   the calling conventions alone, without the VM
                     run.sh           from Sharp: numbers, structs, memory, callbacks, mistakes, a project
                     arm.sh           both of them for 32- and 64-bit ARM, on a PC: a cross compiler and qemu
                   (both run in WSL and in Git Bash; on Windows, before a release is installed:
                    COMPILER=<the sharpc_boot built in WSL> bash tests/cffi/run.sh)
```

## What Sharp is made of

| Piece | Written in | Where | What it becomes |
|---|---|---|---|
| The VM | C++ | `runtime` | the program `sharp` (`sharp.exe`) |
| The debugger | C++ | `debugger` (with the VM's sources) | the program `sdb` (`sdb.exe`) |
| The compiler | Sharp | `compiler` | one file, `sharpc`, that the VM runs |
| The standard library | Sharp | `stdlib` | shipped as source files |
| The GUI's native part | C++ | `stdlib/std/guikit/platform/native` | `sharpgui.so` / `sharpgui.dll` |

- **Only the VM, the debugger and the GUI library differ per system**, so those are built once on
  Linux and once on Windows. The compiler and the library are the same files everywhere.
- **The debugger is the VM**: the same sources, with `debugger` compiled in and the hooks of
  `debugger/hooks.h` switched on (`build.py sdb`; `steps/vm.py`).
  [The sdb guide](../debugger/doc/sdb.md) says how it is used and how it is made.
- **The CLion / IntelliJ plugin** (`tools/clion-plugin`) is built on Windows by `build.py plugin` and
  shipped in the release's `clion-plugin/` folder, as the zip the IDE installs from disk. It has its
  own version (`pluginVersion` in `tools/clion-plugin/gradle.properties`).
- **The compiler compiles itself**: it is built by its own last good build. `steps/compiler.py` explains.

## What you need installed

In Linux / WSL: `sudo apt install g++ rsync python3 libsdl2-dev`

For the other platforms of a release (doc/RELEASE_CHECKLIST.md, "What WSL needs for the five platforms", has the exact steps):

- linux-arm64 and linux-arm32: `g++-aarch64-linux-gnu g++-arm-linux-gnueabihf` and `qemu-user` (to run them here); their GUI libraries
  need SDL2 for ARM through multiarch (`dpkg --add-architecture arm64 armhf`, the ports.ubuntu.com source, `libsdl2-dev:arm64 libsdl2-dev:armhf`);
- linux-x86 (32-bit, interpreter only): `gcc-13-multilib g++-13-multilib libc6-dev-i386 lib32gcc-13-dev lib32stdc++-13-dev`.
  NOT the `g++-multilib` / `gcc-multilib` metapackages: they remove the ARM cross compilers.

On Windows, for a release, for `build.py install` and for the Windows half of the tests:

- Python 3 (python.org, or the Microsoft Store), so that `python` runs in a terminal;
- WSL, with the line above installed inside it;
- a MinGW g++ (the one inside CLion is found by itself, see `steps/mingw.py`);
- SDL2's MinGW files in `build/deps/` (`steps/gui_library.py` says where to get them);
- Git for Windows: the test scripts are bash, and its bash runs them.

On a Windows PC, "Linux / WSL" means:

```
wsl
cd "/mnt/c/Users/<you>/Documents/Github/Sharp"
```

## Build

```
python3 build-scripts/build.py
```

It ends with `built: Sharp <version> (VM <version>)`. What it built is in `~/sharp_work`:

```
~/sharp_work/sharp_dev/sharp           the VM
~/sharp_work/out/boot/sharpc_boot      the compiler
~/sharp_work/stdlib                    the standard library
```

Try it on a program:

```
~/sharp_work/sharp_dev/sharp ~/sharp_work/out/boot/sharpc_boot main.sharp -o app -L ~/sharp_work/stdlib
~/sharp_work/sharp_dev/sharp app
```

## Test

There is ONE command for every test, `test.py` at the top of the repository. **doc/TESTING.md is the one page that says
which command when** (four tiers: pinpoint, `check`, `check --all-groups --both`, `nightly`), with the measured times:

```
python3 test.py check                what you changed -> its groups + a smoke set, fast mode: a few minutes
python3 test.py check --all-groups --both     before a push: the whole suite, fast mode, both VMs
python3 test.py nightly              everything (= `full`): HOURS
python3 test.py                      every part, the quick version
python3 test.py full                 = nightly
python3 test.py vm                   one part, quick;   test.py vm full   all of it
python3 test.py changed              the parts whose files changed since the last commit
python3 test.py suite                the suite, one program: every test; the run takes seconds
python3 test.py suite suite.library.collections     one group of the suite and the groups inside it
python3 test.py help                 everything it can do;   test.py list   the parts and their times
```

| Part | Covers |
|---|---|
| `compiler` | reading and checking source, the error messages, the chain; full: code generation, self-hosting |
| `library` | the standard library compiles; full: the suite compiles, and runs four ways |
| `vm` | the suite run once, calls to C++; full: the suite four ways, the kind checks, collector stress, the ARM JIT under qemu, the Windows VM |
| `debugger` | sdb's tests; full: on Windows too |
| `tools` | the command line, the files the editor reads; full: the CLion plugin's tests |
| `programs` | the examples and the benchmarks; the programs written for earlier releases |

- On Windows it runs the Linux half inside WSL and the Windows half itself. On Linux or in WSL it
  runs the Linux half.
- It builds first, so there is nothing to run before it.
- The last lines give one result for each part, and for a failed part the command that runs it again.
- A new kind of test is added to this script, so that there stays one way to test.

Underneath, the Linux half is numbered tests: `test.py numbers` lists them, `test.py only 8 9` runs
the ones named, and `test.py short` is the set a release runs. `steps/testing.py` says what each is.

Tests run side by side: how many is decided from the FREE memory (`steps/capacity.py`, about 600 MB a compile; the run prints
`running 2 tests at once, 3 jobs inside each: 3.1 GB free`). `TEST_GROUPS=<n>` and `TEST_JOBS=<n>` are caps: never more than
they say (`TEST_GROUPS=1` = one after the other), never fewer than 1.

The tests themselves are in `tests/suite/` (the language and the library, one program:
[its README](../tests/suite/README.md)) and `compiler/tests/` (the compiler).

## The chain: which compiler builds the compiler

The compiler is written in Sharp, so every version of it is built by an earlier one - and EVERY
build starts from the same one: the pin, the latest snapshot, committed with the sources. Never a
compiler that exists on one machine only. So every commit can build itself again:

- **Every build.** `steps/compiler.py`: the pinned compiler compiles the sources, and what that
  makes compiles them again (about 2 seconds each); the second is what is tested and installed.
  The pin's zip comes from `snapshots/latest/sharp-snapshot.zip` of the commit (git LFS) when the
  numbered one is not on the machine. Without it nothing is built (`git lfs pull`).

- **The pin.** `build-scripts/seed.txt` names ONE published compiler that builds the sources as
  they are: a release (`releases/<version>/sharp-<version>.zip`) or a snapshot
  (`snapshots/sharp-snapshot-<version>.zip`, and the copy in `snapshots/latest/`), with the sha256
  of its zip. It is written by `build.py snapshot` and by `release.py`, never by hand, and is
  committed - a snapshot's together with `snapshots/latest/sharp-snapshot.zip`.
- **The check.** `build.py chain` (`steps/chain.py`) builds the compiler from the pin in three
  generations (the pin's compiler, then what that built, then what THAT built) and wants the last
  two to be the same bytes. It is test 20 of every test run, and how a machine without a compiler
  gets its first one (a pinned release's zip is downloaded from GitHub Releases when it is not there).
- **A snapshot** is any version between two releases: `python build-scripts\build.py snapshot 0.7.1` (from Windows: never partial)
  bumps the version, checks the chain, packs a short release (both VMs, the compiler, the
  library, the installers) into `snapshots/` and moves the pin to it. `snapshots/README.md`.
- **A release** moves the pin to itself.

**When a build says the pinned compiler cannot compile the sources** (or test 20 fails), the compiler's own source - or the library it is compiled with - uses
something the pinned compiler does not know. Do not go on: either take that use out for now, or
set the change aside, take a snapshot of the sources that still pass, and put the change back.
A new feature therefore goes in two steps: first the compiler learns it (and a snapshot is
taken), then the compiler's own source may use it. A change to what existing code MEANS can need
a step in between, in which the compiler accepts both forms.

**What must never be lost** is the zip the pin names. It is in `snapshots/` or `releases/` on
the machine that made it. A release is also on the GitHub Releases page, under the tag
`v<version>`. A snapshot is published nowhere: keep a backup of it somewhere else.

`build-scripts/build.py toolchains` unpacks every release and snapshot on the machine into
`build/toolchains/<release-or-snapshot>-<version>/`, ready to run - for finding which version
broke something.

## Release

The version numbers move during development, not only at a release:

- **The language version** (compiler + library): `python3 build-scripts/build.py 0.7.1` (or
  `build.py install 0.7.1`) writes it into the sources when the compiler or the library changed.
- **The VM's version**: by hand, when the VM changed: `runtime/main.h`, the last number of
  `#define progvers` (`4.0.19` -> `4.0.20`). `rev` (`r19`) moves only for a major change.

So a release usually takes the numbers the sources already say.

1. **Bring the change list up to date**: `doc/CHANGELIST.md` needs a section
   `##### Version <version> (<date>)` for the release, and nothing left under "Current
   development". `release.py` stops before building anything otherwise.

2. **Run it**, on Windows:

   ```
   python build-scripts\release.py install
   ```

   It builds both systems' halves (the VM, the debugger, the GUI library) and the CLion plugin,
   runs the short tests, and packs one archive per platform into `releases/<version>/`: `sharp-<version>-windows-x64.zip`
   and `sharp-<version>-linux-x64|linux-arm64|linux-arm32|linux-x86.tar.gz` (a release is the first four; x86 is optional). It
   stops at the first step that fails and says which. Its top lists the steps; each is a word of
   `build.py` and also runs alone.

   `release.py 0.7.1 install` writes that number into the sources first. `notests` leaves the
   tests out (only for a release that changed nothing but the standard library). When that
   version's zip already exists it asks `Replace it? [Y/n]` and goes on only after a typed `Y`.

3. **Open a new terminal** and try it: `sharp -V`, `sharpc -V`, `sdb -V`.

4. **Commit and push** (the release moved the pin, `build-scripts/seed.txt`, to itself: that
   belongs in the commit), and publish the archives on the GitHub Releases page BEFORE the site (its `versions.json`
   points at them). The `releases/` folder and every archive are not in the repository. The script never does any of that for you.

Each archive has the installer for its system (`windows\win-install.cmd`, `linux/unix-install.sh`). A machine none of the
platforms fits builds its own VM instead: `python3 build-scripts/install_from_source.py`.

## When something goes wrong

- **A script says something is missing.** It names what to run first. `build.py` is the start of everything.
- **The compiler does not build after an edit.** Nothing was replaced; fix the error and run again.
- **Something is in a strange state.** Delete `~/sharp_work` and run `build.py`: nothing in that
  folder is precious, and it is all built again.
- **WSL runs out of memory building the VM.** `JOBS=2 python3 build-scripts/build.py`.
