# sharpc, written in Sharp

This folder is the Sharp compiler written in Sharp ("the bootstrap
compiler"). It compiles the whole language, the standard library and itself,
and writes executables the existing VM (`sharp`) runs. This page says how to
build it and how to use it. How it works inside is in `doc/`:

| document | what it describes |
|---|---|
| `doc/grammar.md` | the grammar the parser reads |
| `doc/backend.md` | the analysis: names, types, every rule and every error code |
| `doc/codegen.md` | code generation, the executable file, the optimizer, self-hosting |
| `doc/optimizations.md` | the list of optimizations: built, planned, dropped |
| `doc/parser_differences.md` | where this parser reads a program differently from the C++ one |
| `doc/sni.md` | `native` functions written in C++ |
| `doc/extern.md` | `extern` blocks: calling C directly |
| `doc/ide.md` | what the compiler writes for an editor, and the CLion plugin |

(`doc/grammar.md` describes the C++ parser this one was written from; its first lines say
what no longer holds.)

## Building it

`python3 build-scripts/build.py` is the command (`build-scripts/README.md`). What it does for
the compiler:

A compiler written in its own language needs a compiler to start from. That is **the seed**:
the last good build of this compiler; on a machine that has none, the compiler of a release
(the installed one, or a release's zip, downloaded when there is none). The first one ever was
built by the C++ compiler, which is archived in `legacy/sharpc++.zip`.

```
SRC   = every .sharp file below compiler, except tests/
LIB   = the standard library folder, stdlib

sharp <the seed> $SRC -o sharpc_boot -L $LIB          the seed builds the new compiler
```

After a build with no errors the new compiler becomes the seed. A change that uses a new
language feature inside the compiler's own source needs two builds: first the feature, then
its use. A compiler built with `-O` compiles about a third faster than the unoptimized one
(the numbers are in doc/codegen.md 13.7).

A compiler built by itself must write the same file as the compiler that
built it. `tests/selfhost.sh` checks exactly that (the compiler compiling the
sources again gives the same file, byte for byte), and that the self-built compiler
gives the same messages and the same executables for the library,
the tests and the whole suite. `python3 test.py compiler full` runs it.

## Running it

The compiler is a Sharp executable: it runs on the VM.

```
sharp sharpc_self main.sharp -o app -L /path/to/stdlib
sharp app
```

For real use, start the VM with more stack and memory than its defaults:

```
sharp -istack 1mb -mem 4gb sharpc_self <files and options>
```

- `-istack 1mb`: the stack the compiler itself runs on. With the VM's
  default (64 KB) the compiler built with `-O` follows code nested about 100
  blocks deep (the unoptimized one about 70) and then runs out of stack; with
  1 MB the compiler's own limits apply instead, the same in every build: 256
  levels of nesting in the parser, 150 statements deep in the analysis. Code
  that is nested too deeply is never a crash: it is error E0103 or E0992
  with the place (doc/codegen.md 11.8 has the table).
- `-mem 4gb`: compiling the compiler itself (100,000 lines with the library)
  uses about 650 MB; with the default limit the collector runs more often
  and the same compile takes half as long again.

A wrapper script named `sharpc` with that one line (`exec sharp -istack 1mb
-mem 4gb /path/to/sharpc_self "$@"`) makes it a command.

### The command line

```
sharpc {options} file.sharp ...
```

Options and files may be mixed. An option nobody knows is an error.

| option | what it does |
|---|---|
| `-o <file>` | the executable to write. Without it: `out` |
| `-c` | check only: every error and warning, no file |
| `-run` | run the program after a compile without errors (`sharp` must be on the PATH) |
| `-watch` | build, then build again whenever a file of the program is saved (Ctrl+C stops) |
| | one of `-run`, `-coverage`, `-profile` on a line, none of them with `-c`, and `-watch` with `-run` only: two that compete are an error |
| `-L <folder>` | one more library: every `.sharp` file in the folder and below. May be given several times |
| `-stdlib <folder>` | the standard library to build with, instead of the installed one |
| `-files <list>` | more source files: a text file with one path on each line |
| `-tests`, `-test-only <group>` | the tests (`tests "x" { }`, `doc/tests.md`): build them with the program - a project's, or those of the files named - and run only one group or `"group > test"` |
| `-coverage`, `-coverage-min <n>`, `-coverage-out <dir>`, `-coverage-build` | build, run on `sdb` and report which lines of the program's own files ran; fail under n percent; where the report goes; only build (`debugger/doc/sdb.md`) |
| `-profile`, `-profile-out <dir>` | build, run on `sdb` and report where the time and the instructions went: functions, call tree, flame graph, lines; where the report goes (`debugger/doc/sdb.md`) |
| `-args "<text>"` | the arguments of the program that `-run`, `-coverage` or `-profile` starts, in one text: `-args "notes.json 100"` |
| `-O` (`-O1` .. `-O3`) | optimize. `-O0`: do not (the default). `-n<name>` leaves one optimization out, `-Oreport` prints what was done |
| `-dbg`, `-debug` | keep the source text in the executable: stack traces print the lines |
| `-R`, `-release` | no source text in the executable |
| `-obf` | rename classes, fields and functions in the executable; the map is written to `<output>.names` |
| `-v <version>`, `-target <name>` | the version and platform written into the executable |
| `-w`, `-w<kind>`, `-wextra`, `-wlib`, `-werror` | warnings: none, without one kind, with the quiet ones, with the library's, as errors (`--hw` lists the kinds) |
| `-errlmt <n>` | stop printing after n errors (syntax errors included); a whole number from 1 to 100000 |
| `-a` | accepted and changes nothing: every error is always shown (the C++ compiler hides follow-on errors without it) |
| `-j <n>` | how many threads parse the files |
| `-g`, `-green` | use half the threads |
| `-ignore <file>`, `-ignoredir <folder>` | leave a file or a folder out |
| `-p`, `-P <folder>` | compile a project (below) |
| `--new-project <folder>` (`--create-project`) | make a new project |
| `--clean`, `-cache <folder>`, `-cacheoff` | the build cache: forget it, keep it elsewhere, do not use it |
| `-eager` | keep every function and class in the executable, also what the program never reaches |
| `-nolazylib`, `-nlzb` | check every body of the standard library, not only what the program uses (the default leaves the rest unchecked; the executable is the same) |
| `-timings` | print how long each stage took |
| `--bytecode` | also write `<output>.bytecode`: the bytecode of every function, as readable text |
| `-ir`, `-analysis`, `-declarations`, `-parsetree` | print what a stage made of the last file given (`-ir` and `-analysis`: the last file of the program, never a library file `-L` added) |
| `-V`, `-showversion`, `--h`, `-?`, `--hw` | version and help |
| `-sni <folder>` | write the C++ files of the program's `native` functions there: `sni.h`, `<library>_sni.h`, `<library>_sni.cpp` (doc/sni.md). A project needs none: `build/outputs/sni` |
| `-cxx <compiler>` | the C++ compiler that builds a project's native libraries (`"native"` in settings.json; doc/sni.md 5b) |
| `-ide <folder>` | write what an editor needs there: the errors and the index of names (doc/ide.md) |

**The exit code** is 0 when the program compiled, 1 when it has errors or
the command line was refused, and with `-run` whatever the program ended
with: what `main` returned, the n of `exit(n)`, or 1 after an exception
nobody caught (on a runtime built since 2026-11-15; the older one ended
every program with 0). So `sharpc main.sharp -o app && sharp app` does what
it says.

### The standard compiler and the debug compiler

The same sources are built into two kinds of compiler (`configuration/build_kind.sharp`):

- **standard** (`sharpc`, and `sharpc --unoptimized`): prints errors, warnings and what was built for a native
  library - nothing when a compile goes well.
- **debug** (`sharpc --debug`): also prints how the compile went (`parsed ...`, `names resolved ...`,
  `analysis complete`, `code generation: ...`) and has the options that look inside the compiler: `-Oreport`,
  `-Otrace`, `-ir`, `--bytecode`, `-timings`, `-parsetree`, `-declarations`, `-analysis`, `-eager`,
  `-lexstats`, `-parsestats`, `-analysis-stats`, `-magic`. The standard
  compiler refuses those and says to use the debug one.

The compiler built from the repository (`build-scripts/build.py`) is the debug one; a release makes the two
standard ones by setting `debug_compiler` to false in a copy of the sources.

### Projects

```
sharpc --new-project demo        makes demo/, demo/src/main.sharp, demo/tests/main_tests.sharp, demo/settings.json
sharpc -P demo                   compiles every .sharp file in demo/ into demo/build/outputs/demo
cd demo && sharpc -p             the same, from inside the project
sharpc -P demo -tests -run       builds the program with its tests and runs them
```

The installed `sharpc` names the standard library itself. Another one is named with `-stdlib
<folder>` or `"standard_library"` in settings.json; `-L` and `"extern_lib"` only add libraries.

`settings.json` holds the options of the build, so the command line stays
short:

```
{
  "name": "demo",
  "output": "demo",
  "extern_lib": [ "../shared" ],
  "ignore_folders": [ "build" ],
  "optimize_level": 1,
  "warnings_as_errors": false
}
```

Every setting is listed at the top of `configuration/settings_processor.sharp`.
A name that is not a setting is a warning with the nearest names (a misspelt
setting must not silently do nothing); a file that is not JSON stops the
build. A second
build of a project tells you how many files changed since the last one (the
build cache, `build/cache`).

## Testing it

`python3 test.py compiler` (from the top of the repository) runs them; `python3 test.py compiler full`
runs all of them. Each script prints one line per failure and a summary.

| script | what it checks |
|---|---|
| `tests/run.sh` | the parser |
| `tests/backend.sh` | the analysis: programs that must be accepted, programs that must give exactly these errors |
| `tests/helps.sh` | the fixes the messages propose compile |
| `tests/codegen.sh` | generated programs run and print what they must, with and without `-O` |
| `tests/suite_runner.sh`, `tests/kindcheck.sh`, `tests/programs.sh` | the language suite, the benchmarks and the examples, built by this compiler |
| `tests/driver.sh` | the command line: folders, threads, the output file, exit codes, `-run`, projects |
| `tests/selfhost.sh` | the compiler compiles itself and the result is the same compiler |
| `tests/sni.sh` | `native` functions: the glue files, a library built and called |
| `tests/ide.sh` | what the compiler writes for an editor |
| `tests/optimizer_fuzz.sh` | random programs give the same output with and without `-O` (run by hand, after a change to the optimizer) |
