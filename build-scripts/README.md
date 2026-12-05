# Building, testing and releasing Sharp

Three scripts do everything:

| To | Run | Where | Time |
|---|---|---|---|
| build Sharp | `bash build-scripts/build.sh` | Linux / WSL | minutes the first time, then seconds |
| install what is in the repository now, as a development build (no release) | `bash build-scripts/build.sh install` | Linux / WSL / Raspberry Pi, or Git Bash for Windows | about a minute once everything was built before |
| install only the standard library of the repository into the Sharp installed here (after a change to the library alone) | `bash build-scripts/build.sh install library` | Linux / WSL / Raspberry Pi, or Git Bash for Windows | seconds |
| test it | `bash test.sh` (at the top of the repository) | Git Bash on Windows, or Linux / WSL | not measured since the suite became one program (it was 3 minutes; `full`: more than an hour) |
| keep the state between two releases as a snapshot | `bash build-scripts/build.sh snapshot 0.7.1` | Git Bash on Windows, or Linux / WSL | about a minute |
| make a release | `bash build-scripts/release.sh 0.7.1` | Git Bash on Windows | 25 minutes |

Each script starts with a comment that says what it does, its options, and what it prints.

```
build-scripts/
  build.sh       the VM and the compiler          (build.sh compiler = only the compiler, 10 seconds;
                                                   build.sh install = and install them here, as a development build)
  test.sh        the numbered tests of the Linux half: what the repository's test.sh runs (start THAT one)
  release.sh     build + test + pack the zip      (release.sh 0.7.1 install = also install it on this PC)

  linux/         what only Linux does:    build_vm.sh   build_sdb.sh   build_gui_library.sh   install_from_source.sh
  windows/       what only Windows does:  build_vm.sh   build_sdb.sh   build_gui_library.sh   build_plugin.sh   install_release.sh
                                          suite.sh      (the suite on the Windows VM, plain and -O, with the JIT and without)
                                          sdb_tests.sh  (the debugger's tests on Windows)
  internal/      parts the three scripts use (each says at its top whether it also runs alone)

tests/cffi/      calls to C (extern blocks), in seconds:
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
  `debugger/hooks.h` switched on (`linux/build_sdb.sh`, `windows/build_sdb.sh`).
  [The sdb guide](../debugger/doc/sdb.md) says how it is used and how it is made.
- **The CLion / IntelliJ plugin** (`tools/clion-plugin`) is built by `windows/build_plugin.sh` and shipped in the
  release's `clion-plugin/` folder, as the zip the IDE installs from disk. It has its own version
  (`pluginVersion` in `tools/clion-plugin/gradle.properties`).
- **The compiler compiles itself**: it is built by its own last good build. `build.sh` explains.

## What you need installed

In Linux / WSL: `sudo apt install g++ rsync python3 libsdl2-dev`

On Windows, for a release, for `build.sh install` from Git Bash and for the Windows half of the tests: Git Bash, a MinGW g++ (the one inside CLion is found by itself, see `windows/mingw.sh`),
and SDL2's MinGW files in `build/deps/` (`windows/build_gui_library.sh` says where to get them).

On a Windows PC, "Linux / WSL" means:

```
wsl
cd "/mnt/c/Users/<you>/Documents/Github/Sharp"
```

## Build

```
bash build-scripts/build.sh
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

There is ONE command for every test, `test.sh` at the top of the repository:

```
bash test.sh                      everything, the quick version
bash test.sh full                 everything, all of it
bash test.sh vm                   one part, quick;   bash test.sh vm full   all of it
bash test.sh changed              the parts whose files changed since the last commit
bash test.sh suite                the suite, one program: every test; the run takes seconds
bash test.sh suite suite.library.collections     one group of the suite and the groups inside it
bash test.sh help                 everything it can do;   bash test.sh list   the parts and their times
```

| Part | Covers |
|---|---|
| `compiler` | reading and checking source, the error messages; full: code generation, self-hosting |
| `library` | the standard library compiles; full: the suite compiles, and runs four ways |
| `vm` | the suite run once, calls to C++; full: the suite four ways, the kind checks, collector stress, the ARM JIT under qemu, the Windows VM |
| `debugger` | sdb's tests; full: on Windows too |
| `tools` | the command line, the files the editor reads; full: the CLion plugin's tests |
| `programs` | the examples and the benchmarks |

- From Git Bash it runs the Linux half inside WSL and the Windows half itself. From Linux or WSL it
  runs the Linux half.
- It builds first, so there is nothing to run before it.
- The last lines give one result for each part, and for a failed part the command that runs it again.
- A new kind of test is added to this script, so that there stays one way to test.

Underneath, the Linux half is `build-scripts/test.sh`: numbered tests (`build-scripts/test.sh list`),
which `release.sh` also runs.

Tests run side by side: `TEST_GROUPS=<n>` says how many tests at once (default 4, `1` = one after the other) and
`TEST_JOBS=<n>` how many compiles and programs inside each (default: one per core).

`build-scripts/test.sh list` shows every test with its number. The tests themselves are in `tests/suite/`
(the language and the library, one program: [its README](../tests/suite/README.md)) and
`compiler/tests/` (the compiler).

## The chain: which compiler builds the compiler

The compiler is written in Sharp, so every version of it is built by an earlier one. Day to day
that is the last good build on your machine (`build.sh`, "THE SEED") - quick, but a file that
exists nowhere else. So that the sources can always be built again from something published:

- **The pin.** `build-scripts/seed.txt` names ONE published compiler that builds the sources as
  they are: a release (`releases/sharp-<version>.zip`) or a snapshot
  (`snapshots/sharp-snapshot-<version>.zip`), with the sha256 of its zip. It is written by
  `build.sh snapshot` and by `release.sh`, never by hand, and is committed.
- **The check.** `internal/bootstrap.sh` builds the compiler from the pin in three generations
  (the pin's compiler, then what that built, then what THAT built) and wants the last two to be
  the same bytes. It is test 20 of every test run, and how a machine without a compiler gets its
  first one (the pin's zip is downloaded from GitHub Releases when it is not there).
- **A snapshot** is any version between two releases: `bash build-scripts/build.sh snapshot 0.7.1`
  bumps the version, checks the chain, packs a short release (both VMs, the compiler, the
  library, the installers) into `snapshots/` and moves the pin to it. `snapshots/README.md`.
- **A release** moves the pin to itself.

**When test 20 fails**, the compiler's own source - or the library it is compiled with - uses
something the pinned compiler does not know. Do not go on: either take that use out for now, or
set the change aside, take a snapshot of the sources that still pass, and put the change back.
A new feature therefore goes in two steps: first the compiler learns it (and a snapshot is
taken), then the compiler's own source may use it. A change to what existing code MEANS can need
a step in between, in which the compiler accepts both forms.

**What must never be lost** is the zip the pin names. It is in `snapshots/` or `releases/` on
the machine that made it, and belongs on the GitHub Releases page as well: a release under the
tag `v<version>`, a snapshot as a pre-release under `snapshot-<version>`.

`bash build-scripts/build.sh toolchains` unpacks every release and snapshot on the machine into
`build/toolchains/<release-or-snapshot>-<version>/`, ready to run - for finding which version
broke something.

## Release

The version numbers move during development, not only at a release:

- **The language version** (compiler + library): `bash build-scripts/build.sh 0.7.1` (or
  `build.sh install 0.7.1`) writes it into the sources when the compiler or the library changed.
- **The VM's version**: by hand, when the VM changed: `runtime/main.h`, the last number of
  `#define progvers` (`4.0.19` -> `4.0.20`). `rev` (`r19`) moves only for a major change.

So a release usually takes the numbers the sources already say.

1. **Bring the change list up to date**: `doc/CHANGELIST.md` needs a section
   `##### Version <version> (<date>)` for the release, and nothing left under "Current
   development". `release.sh` stops before building anything otherwise.

2. **Run it**, from Git Bash:

   ```
   bash build-scripts/release.sh install
   ```

   It builds both systems' halves (the VM, the debugger, the GUI library) and the CLion plugin,
   runs the short tests, packs `releases/sharp-<version>.zip` and installs it on this PC. It
   stops at the first step that fails and says which.

   `release.sh 0.7.1 install` writes that number into the sources first. `notests` leaves the
   tests out (only for a release that changed nothing but the standard library). When that
   version's zip already exists it asks `Replace it? [Y/n]` and goes on only after a typed `Y`.

3. **Open a new terminal** and try it: `sharp -V`, `sharpc -V`, `sdb -V`.

4. **Commit and push** (the release moved the pin, `build-scripts/seed.txt`, to itself: that
   belongs in the commit), and publish the zip on the GitHub Releases page. The `releases/` folder
   and every zip are not in the repository. The script never does any of that for you.

The zip has an installer for each system (`windows\win-install.cmd`, `linux/unix-install.sh`).
A Raspberry Pi builds its own VM instead: `bash build-scripts/linux/install_from_source.sh`.

## When something goes wrong

- **A script says something is missing.** It names what to run first. `build.sh` is the start of everything.
- **The compiler does not build after an edit.** Nothing was replaced; fix the error and run again.
- **Something is in a strange state.** Delete `~/sharp_work` and run `build.sh`: nothing in that
  folder is precious, and it is all built again.
- **WSL runs out of memory building the VM.** `JOBS=2 bash build-scripts/build.sh`.
