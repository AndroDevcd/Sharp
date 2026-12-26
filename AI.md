# Sharp: a guide for AI models

This file teaches an AI model to write programs in **Sharp**, a compiled language with its own virtual machine. Sharp is new and
niche: you have probably never seen it. Do NOT assume it works like Java, Kotlin, C#, Python, Go or TypeScript. It looks like
them in places and differs in many small, important ways. Every difference that a model is likely to get wrong is written down
here, and every code block in this file was compiled (and run) with the real compiler.

Project: https://github.com/AndroDevcd/Sharp  (compiler, VM, standard library, package manager `hone`, docs)

## 0. Read this first

### How to use this file
1. **If you can only read part of this file, read Part 0 and Part 8.** They hold the rules that matter most.
2. Before writing code, check that Sharp is installed (section 1.1: `sharpc -V`). If it is not, section 1.2 says how to install
   it, and `hone sharp update` updates it (section 1.3). Ask the person before installing anything.
3. Write the program, compile it with `sharpc`, and READ THE ERRORS. Sharp's error messages name the fix (`= help:` lines, for
   example the `import` you forgot). Fix the first error first, recompile, repeat. Do not hand over code that has not compiled.
4. When a name, function or class is unknown to you, read the standard library's source (section 1.9). It is Sharp code with
   `/** ... */` documentation comments; it is the reference. Do not guess names from another language's library.
5. The parts: 1 install and tools, 2 language basics, 3 classes and generics, 4 core library, 5 DI, mocks and tests,
   6 concurrency, 7 web, data, files and windows, 8 the master list of mistakes.

### The smallest program

```sharp
mod app;

def main() {
    name := "world";
    println("hello, $name!");
}
```

Save it as `hello.sharp`, then `sharpc hello.sharp -o hello` and `sharp hello` print `hello, world!`.

- Every file starts with `mod <name>;` (module declaration). A missing one is error E0390.
- `sharpc` compiles to a file with no extension; `sharp` (the VM) runs it. There is no `.exe` and no `.jar`.
- `main` may be `def main()` or `def main(args: string[])`.

### A slightly bigger program (verified: it builds, runs, and its test passes)

```sharp
mod app;

import ( std.collections, std.testing )

enum level { low, high }

class task {
    title : string;
    hours : int;
    urgency : level = level.low;

    task(title: string, hours: int) {
        self.title = title;
        self.hours = hours;
    }

    def describe() : string {
        return "$title takes ${hours}h (${urgency})";
    }
}

def total_hours(tasks: list<task>) : long {
    return tasks.sum_of { it.hours };
}

def main(args: string[]) {
    tasks := new list<task>();
    tasks.add(new task("write guide", 5));
    tasks.add(new task("test guide", 3));
    tasks.at(1).urgency = level.high;

    foreach(t in tasks) {
        println(t.describe());
    }
    println("total: " + total_hours(tasks) + " hours");

    scores := new hash_map<string, int>();
    scores["ann"] = 3;
    println("ann has " + scores["ann"] + " points, bob has " + scores.get_or("bob", 0));
}

tests "starter" {
    test "total adds the hours" {
        tasks := new list<task>();
        tasks.add(new task("a", 2));
        tasks.add(new task("b", 4));
        expect(total_hours(tasks)).should_be(6);
    }
}
```

Output of `sharpc starter.sharp -o starter` then `sharp starter`:

```
write guide takes 5h (low)
test guide takes 3h (high)
total: 8 hours
ann has 3 points, bob has 0
```

`sharpc -tests starter.sharp -o starter_tests -run` builds the `tests` block instead of `main` and prints:

```
starter
  ok    total adds the hours

all 1 tests passed
```

### Sharp is not Java / Kotlin / Python: the short list

These are the differences a model gets wrong most often. Each is explained, with examples and the compiler's error, in the part named.

| You would write (other languages) | In Sharp | Part |
|---|---|---|
| `int x = 5;` / `var x = 5` / `val x = 5` / `let x = 5` | `x := 5;` or `x : int = 5;` (no `var`, `val`, `let`, `final`) | 2 |
| `this.x` | `self.x` | 3 |
| `class A extends B implements C` | `class a base b : c { }` | 3 |
| `abstract` / `virtual` / `open` / `final` | none of these exist. A function declared WITHOUT a body is the overridable kind; implementing it needs `override` | 3 |
| `for (x : list)` / `for x in list` | `foreach(x in list) { }` (C-style `for(i : long = 0; i < n; i++)` for counting) | 2 |
| `"n=" + 5` and `5 + " items"` | text must come FIRST: `"" + 5 + " items"`. `5 + "x"` is an error (E0511) | 2 |
| `arr.length`, `list.size` | arrays: `sizeof(arr)`; list: `list.size()` (a call) | 4 |
| `int / int` gives a fraction | whole division: `7 / 2` is `3`. Write `7 / 2.0`. Division by zero throws | 2 |
| `if (x != null) { x.foo() }` smart cast | no smart casts: use `!!`, `?.`, `?:` or `with(x) as y { }` | 2 |
| `println('a')` prints a | `println(char)` prints the character's NUMBER; use `"" + c` | 2 |
| `n.abs()`, `c.is_letter()` on numbers | plain numbers have no members: `abs(n)`, `character.is_letter(c)` | 2, 4 |
| `async` / `await` / `synchronized` | do not exist: `deferred { }.await()`, `lock(obj) { }`, `@async` | 6 |
| `@Test`, `assertEquals`, `@Inject` | `tests "g" { test "n" { expect(x).should_be(y); } }`, `inject`, `component` | 5 |
| `sharpc --version`, `--help` | `sharpc -V`, `sharpc --h` | 1 |
| `catch (Exception e)` / `except E as e` | `catch(e: exception) { }` (name, colon, type); the message is `e.get_message()` | 2 |
| `map[key]` returns null if missing | `map[key]` THROWS when missing; `get_or(key, fallback)` or `at(key)` (nullable) | 4 |
| `new C()` runs only constructors you wrote | `new c()` is always accepted; if you wrote only constructors with parameters an empty one is added and none of your code runs | 3 |

### Sharp in one page

- Statements end with `;`. Blocks use `{ }`. Comments are `//` and `/* */` (block comments nest).
- Types: `int`, `long`, `double`, `bool`, `char`, `string`, arrays `T[]`, `list<T>`, `hash_map<K, V>`, nullable `T?`.
  Plain `int/long/double` are values; the `int_ref`/`long_ref`/`double_ref` boxes are objects (used only where an object is
  needed, for example as a generic argument).
- Declarations: `x := value;` (type inferred), `x : T = value;`, `x : T?;` (nullable, starts null), fields likewise.
- Functions: `def name(a: int, b: string = "x") : long { return ...; }`. Named arguments and defaults work.
- Classes: `class point { x : double; y : double; }`; create with `new point()`. A `new` is required.
- Strings: `"hello $name and ${a + b}"` (interpolation), backtick text blocks, `+` joins (text first).
- Collections: `new list<T>()`, `new hash_map<K, V>()`, dictionary literals, Kotlin-style functions (`map`, `filter`, `sum_of`, ...).
- Null safety: non-null object fields need a value (or `excuse`, a promise to set it later); `T?` may be null; `?.`, `?:`, `!!`.
- Errors are exceptions: `try { } catch(e: exception) { } finally { }`.
- Code the compiler writes: annotations such as `@json`, `@data`, `@api`, `@server` (sections 3.15, 3.16, 4.15, 7).
- Dependency injection (`inject`, `component`), mocks (`mock<t>()`, `subject<t>()`) and tests are part of the language (section 5).
- Packages come from GitHub through `hone` (section 1.7). `cli` and `yaml` are packages, not part of the standard library.

### Reading the standard library source (caveats)

The library's doc comments are the best reference but some are older than the code. The code wins. Known stale spots: some
comments still say `decimal` where the type is now `double`; some `channel<int>` examples that use `.value` no longer compile
(use `channel<long_ref>`/`channel<int_ref>`/`channel<string>`); a few comments show `foreach(e in a_hash_map)` (a hash_map is not
loopable: use `.entries()`, `.keys()` or `.values()`); `compiler/doc/grammar.md` is a legacy file (it says there are no varargs,
but varargs, named arguments and defaults all work). When a comment and the compiler disagree, believe the compiler.

---

## 1. Installing Sharp, projects and tools

This section says how to find out whether Sharp is installed, how to install and update it, how to compile and run one file or a whole project (`settings.json`), what the compiler's error and warning messages look like and how to fix the common ones, how packages are added with `hone`, how to debug with `sdb`, and where the standard library's source lives so that you can read it. Sharp programs are compiled by `sharpc` into a file that the Sharp VM (`sharp`) runs. Everything below was run against `sharpc 0.8.1-dev` on Windows unless it says "not run".

Not like Java/Kotlin/Python/Go: there is no `javac` plus `java -jar`, no `pip`/`npm` project file you must edit by hand, and no separate build tool. `sharpc` is the compiler AND the project builder AND the test runner; `hone` is the package manager AND the Sharp version manager.

### The four programs

| Program | What it is | Typical use |
|---|---|---|
| `sharpc` | the compiler (it is itself a Sharp program run by the VM) | `sharpc hello.sharp -o hello`, `sharpc -p` |
| `sharp` | the VM: runs a compiled program | `sharp hello` |
| `sdb` | the debugger (coverage runs on it too) | `sdb -plain hello` |
| `hone` | packages and Sharp versions | `hone sharp list`, `hone add owner/name` |

### 1.1 Is Sharp installed?

Run these in a terminal (a new one, so the PATH is current). All of them only print information.

```
sharpc -V          # prints e.g.  sharpc 0.8.1-dev   (the language/compiler version)
sharp -V           # prints e.g.  sharp 4.1.10r21 build-3   (the VM version)
hone -V            # prints e.g.  hone 0.2.4   (hone has its own version number)
sdb -V             # prints e.g.  sdb 0.3.5 (sharp 4.1.10r21)
hone sharp list --offline     # the Sharp versions on this machine; the one in use is marked * and "active"
```

Surprises a model must know:

- The version flag is `-V` (capital V), NOT `--version`. `sharpc --version` is an error: `invalid option --version, try sharpc --h`. `sharpc -v <x>` (lower case) means "set the version of the application" and needs a value.
- The help is `sharpc --h` (or `-?`), NOT `-h` and not `--help`. `sharp -h` and `sdb -h` DO work for those two programs. `sharpc --hw` shows the warning options.
- If a command is "not found", Sharp is not installed or the terminal was opened before the install. On Windows the programs live in `%LOCALAPPDATA%\Sharp\bin`; on Linux/Raspberry Pi in `~/.sharp/bin`.
- Another message: `sharpc: no Sharp version is selected: run  hone sharp use <version>` means Sharp is installed but no version is active.
- `SHARP_VERSION=<v>` in the environment picks a version for one run; `SHARP_INSTALL_ROOT=<folder>` points the tools at another install folder.

### 1.2 Installing

Download the archive for the system from https://github.com/AndroDevcd/Sharp/releases/latest, unpack ALL of it, run the installer, then open a NEW terminal so that `sharp`, `sharpc`, `sdb` and `hone` are on the PATH. No administrator rights are needed. (These steps change the machine; they were quoted from the docs and were NOT run.)

| System | Archive | Command |
|---|---|---|
| Windows (x86-64), Windows 10 version 1903 or later | `sharp-<version>-windows-x64.zip` | double-click `windows\win-install.cmd` |
| Linux x86-64 (glibc 2.35 or newer, Ubuntu 22.04+) | `sharp-<version>-linux-x64.tar.gz` | `tar xzf` it, then `bash linux/unix-install.sh` |
| Raspberry Pi, 64-bit OS | `sharp-<version>-linux-arm64.tar.gz` | the same |
| Raspberry Pi 2 and up, 32-bit OS (ARMv7+) | `sharp-<version>-linux-arm32.tar.gz` | the same |
| 32-bit x86 Linux | `sharp-<version>-linux-x86.tar.gz` | the same (no GUI library in that archive) |

GUI programs (`std.guikit`) need SDL2 on Linux: `sudo apt install libsdl2-2.0-0`.

Uninstall: `win-uninstall.cmd` (Windows) or `sh unix-uninstall.sh` (Linux).

**Build from source** (a machine no archive runs on: a Pi Zero/1, an older ARM, another CPU). Needs git, python3 and a C++ toolchain; for GUI programs install `libsdl2-dev` first:

```
git clone https://github.com/AndroDevcd/Sharp.git
cd Sharp
python3 build-scripts/install_from_source.py
```

For development of Sharp itself: `python3 build-scripts/build.py` builds the VM and compiler (Linux/WSL), `build-scripts/build.py install` installs the repository's state as a development build named `<version>-dev`, and `test.py` at the repository root runs the tests. A program built by a newer compiler does not run on an older VM.

**Where it goes.** Every version lives in its own folder and nothing is overwritten:

```
%LOCALAPPDATA%\Sharp\      (Linux / Raspberry Pi: ~/.sharp/)
  bin\                     sharp  sharpc  sdb  hone   (starters on the PATH)
  versions\<version>\      sharp, sdb, compiler\, lib\ (the standard library), examples\, hone\, VERSION.txt
  current                  a text file naming the version in use
  packages\                the packages hone installed (shared by every version)
  options                  tool memory settings (made by `hone config set`)
```

### 1.3 Updating and managing versions

`hone sharp ...` keeps several Sharp versions side by side. (`install`, `update`, `use`, `uninstall`, `prune` change the machine: quoted from `hone help sharp`, NOT run. `list --offline` was run.)

| Command | What it does |
|---|---|
| `hone sharp list [--offline] [-v]` | installed versions (in use: `*` and `active`; development builds `dev`), then releases not installed, then `newest: <v>` or `up to date`. `-v` shows the machine and VM found |
| `hone sharp install [version] [--use] [--platform <id>]` | download and install a version (newest for this machine when none named). Does not switch unless `--use`. `--platform` takes another platform's archive (`windows-x64`, `linux-x64`, `linux-arm64`, `linux-arm32`) |
| `hone sharp use <version>` | make an installed version the one in use |
| `hone sharp update [--yes]` | install the newest release and switch to it (`already up to date` when current) |
| `hone sharp uninstall <version> [--yes]` | remove one (the one in use is refused: switch first) |
| `hone sharp prune [--yes]` | remove every release except the one in use; lists them and asks first |

Real output of `hone sharp list --offline`:

```
Installed
    0.8.1       2026-12-19
  * 0.8.1-dev   2026-12-21   active, dev
    0.8.0       2026-12-19
    0.7.8       2026-12-14
```

`hone` downloads over https and checks the archive's SHA-256 before installing. Development builds (`-dev`, `-snapshot`) are never overwritten or pruned. After `use` or `update`, open a new terminal if a program still runs the old version.

`hone config` shows and sets the memory the tools may use (`sharpc.memory`, `sdb.memory`, `hone.memory`, `memory`); `hone config set sharpc.memory 1gb`. A compile that runs out of memory prints this command.

### 1.4 Compiling and running one file

```
sharpc hello.sharp -o hello      # compile: writes the program file `hello`
sharp hello                      # run it
sharpc hello.sharp -o hello -run                 # compile, then run if the compile succeeded
sharpc hello.sharp -o hello -run -args "eggs jam"   # the program gets these arguments
sharpc hello.sharp -o hello -watch               # rebuild whenever a file is saved (Ctrl+C stops); its lines start with [watch]
```

Facts:

- The standard library is always included. Every file begins with `mod <name>;` or the compiler says `E0390: this file does not say which module it belongs to`.
- The output file has NO extension (`hello`, not `hello.exe`). Without `-o` the name is `out`. `sharp` needs the program built by `sharpc`.
- Several files: `sharpc main.sharp util.sharp -o app`. A folder of extra source: `-L <folder>` (every `.sharp` file in it and below is added). Verified: a file `lib1/util.sharp` with `mod util;` and `def twice(a: long)`, and `useL.sharp` with `import ( util )`, built with `sharpc useL.sharp -o useL -L lib1 -run` printed `42`.
- `-run` runs the program with the `sharp` found on the PATH and the compiler exits with the program's exit code. Tests (`tests "g" { }`) are NOT run by a plain build; see 1.6.
- `-O` optimizes the code (all optimizations; `-O1`..`-O3` mean the same; `-O0` is the default, no optimizing). `-n<name>` with `-O` leaves one optimization out.
- Exit status: `sharpc` returns 1 when there are errors, and writes NO output file.

#### Compiler options (from `sharpc --h`)

| Option | Meaning |
|---|---|
| `-V` / `-showversion` | print the version and exit / and continue |
| `-o <file>` | output file (default `out`; in a project `build/outputs/<output>`) |
| `-c` | compile only, do not write the executable |
| `-run` | run the program after a successful compile |
| `-args "<text>"` | arguments for the program that `-run` or `-coverage` starts |
| `-watch` | build, then rebuild whenever a file of the program is saved |
| `-a` | show every error (accepted for scripts; the compiler always does) |
| `-L <path>` | one more library: every `.sharp` file in that folder and below |
| `-stdlib <path>` | build with this standard library instead of the installed one |
| `-files <list>` | more source files: a text file with one path per line |
| `-j <n>` | threads that parse files |
| `-w` | disable all warnings (`-winit`, `-waccess`, `-wambig`, `-wdecl`, `-wmain`, `-wcast`, `-wnull`, `-wdep` disable one kind; see `--hw`) |
| `-wextra` | also the warnings that are off by default (unused names ...) |
| `-wlib` | also warnings located in the standard library |
| `-werror` | warnings are errors |
| `-nolazylib`, `-nlzb` | check all of the standard library, not only what the program uses |
| `-g`, `-green` | "green" mode, consumes less power |
| `-dbg`, `-debug` | keep source text in the executable (stack traces print lines; needed to debug with `sdb`) |
| `-release`, `-R` | release build (no source text) |
| `-obf` | obfuscate names in the executable (map: `<output>.names`) |
| `-coverage` | build, run, and report which lines of the program's own files ran (with `-tests`: by the tests) |
| `-coverage-min <n>` | ... and fail when under n percent (`80` or `80%`) |
| `-coverage-out <dir>` | where the report goes (default `coverage`; in a project `build/coverage`) |
| `-coverage-build` | only build for coverage; run later with `sdb -coverage <program>` |
| `-profile` / `-profile all` | time every function and watch every lock; the program prints a table when it ends |
| `-profile marked` | time only what `@profile` marks; `-profile locks` watches locks only; `-profile marked,locks` both |
| `-O`, `-O0`..`-O3`, `-n<opt>` | optimize / not / leave one optimization out |
| `-ignoredir <dir>`, `-ignore <file>` | ignore a folder or file |
| `-p` | project mode, current folder |
| `-P <path>` | project mode, the project at that path |
| `-tests` | build the tests (`tests "x" { }`) with the program |
| `-test-only <name>` | with `-tests -run`: run only this group or `"group > test"` (repeatable) |
| `--new-project <name>` | create a new project folder |
| `--clean` | flush the build cache and the generators' saved output, compile fresh |
| `-cache <folder>`, `-cacheoff` | cache folder (default `<project>/build/cache`) / no cache |
| `-sni <folder>` | write the C++ files of `native` functions there |
| `-cxx <compiler>` | the C++ compiler that builds a project's native libraries (g++ or clang++) |
| `-errlmt <count>` | max errors before quitting |
| `-v <version>` | set the application version |
| `-target <name>` | target platform |
| `--unoptimized`, `--debug` | FIRST word only: use the compiler built without the optimizer / the debug compiler (extra timing and IR options) |
| `--h`, `-?`, `--hw` | help / warning-option help |

### 1.5 Projects (`settings.json`)

A project is a folder with a `settings.json` and your code under `src`. `sharpc` finds every `.sharp` file in the folder itself; you do not list files. Make one with `sharpc --new-project demo` (verified), which creates:

```
demo/
  settings.json
  src/main.sharp
  tests/main_tests.sharp
  build/cache/ , build/outputs/
```

`settings.json` written by `--new-project` (verified):

```json
{
  "name": "demo",
  "version": "1.0",
  "output": "demo",
  "ignore_folders": [
     "build"
  ]
}
```

`src/main.sharp` (verified):

```sharp
mod main;

/** what the program says (tests/main_tests.sharp checks it) */
def greeting() : string {
  return "hello, world!";
}

def main() {
  println(greeting());
}
```

`tests/main_tests.sharp` (verified):

```sharp
mod main_tests;

import (std.testing, main)

tests "hello_world" {
    test "the program greets the world" {
        expect(greeting() == "hello, world!");
    }
}
```

Build and run (verified; run these inside the project folder, or use `-P <folder>` from outside):

```
sharpc -p                       # builds; the program is build/outputs/demo
sharp build/outputs/demo        # prints: hello, world!
sharpc -p -run                  # build and run
sharpc -p -O -run               # optimized build and run
sharpc -p -tests -run           # build and run the tests (folder `tests` plus the program's files)
sharpc -p -tests -coverage      # run the tests with line coverage
sharpc -p -profile -run         # run with the profiler
sharpc -p -dbg                  # a build `sdb` can show source lines for
sharpc -p -watch                # rebuild on save (not run)
```

Rules for a project:

- The program is every `.sharp` file in the project folder (and below) except the ignored folders and the tests folder. Put `"build"` in `ignore_folders` (the generated project does). The `tests` folder is left OUT of a normal build and is built only with `-tests`.
- The program starts at `def main()` (or `def main(args: string[])`) in the project's own files. A library folder added with `extern_lib`/`-L` that has a `main` does not start the program.
- The output is `build/outputs/<output>` (the `output` setting, or `-o`, or `out`). In a project the file always goes under `build/outputs`; a `settings.json` `output` that overrules `-o` produces a warning.
- Tests build to `build/outputs/<output>_tests`. A `-tests` build with no test declarations anywhere is error E0933. Tests are declarations (`tests "group" { test "name" { } }`), no `main` runs them. A `main` in the tests folder is not called (W1046).
- Verified: `sharpc -p -tests -run` prints
  ```
  hello_world
    ok    the program greets the world

  all 1 tests passed
  RESULT PASS demo (1 tests)
  ```
  A failing test prints `FAIL`, the expected/actual values and the line, then `1 failed, 0 passed (1 tests)` and `RESULT FAIL ...`, and the compiler exits with 1.
- `-test-only hello_world` runs one group. Name a group with dots (`shop.basket`) or by the end of its name (`basket`); one test: `"basket > the test's sentence"`. A name that fits nothing prints `-test-only: no such group or test` and `RESULT FAIL`.
- `-coverage` prints, after the tests, e.g. `coverage: 50% of lines (1 of 2) in 1 file` and a table per file; the report is in `build/coverage` (`index.html`, `lcov.info`, `cobertura.xml`). The library and the tests are not counted. `-coverage-min 80` makes the run fail under 80 percent.
- A command-line option and a `settings.json` setting that name the same thing: the file wins.

#### Every `settings.json` setting (read from the compiler's source)

Wrong kind of value (text where true/false is wanted) is an error naming the setting; an unknown name is only a warning with a did-you-mean; an empty file or a file that is not JSON stops the build (`{ }` is a valid file with no settings); a missing file means defaults with a warning.

| Setting | Type | Same as | Meaning |
|---|---|---|---|
| `name` | string | | the project's name (only shown) |
| `version` | string | `-v` | version written into the executable |
| `output`, `output_file` | string | `-o` | name of the executable in `build/outputs` |
| `compile_only` | bool | `-c` | |
| `show_all_errors` | bool | `-a` | |
| `debug` | bool | `-dbg` / `-R` | keep source text in the executable |
| `release`, `release_build` | bool | `-R -obf` | true: no source text, names obfuscated |
| `obfuscate` | bool | `-obf` | |
| `optimize_level` | number 0, 1 or 2 | `-O0` / `-O` | 0 off; 1 and 2 turn the optimizer on (any other number is an error) |
| `cache_files` | bool | `-cacheoff` when false | build cache |
| `target` | string | `-target` | target platform |
| `target_api` | string | | version of the installed standard library |
| `warnings` | bool | | turn warnings on/off |
| `enable_warnings`, `disable_warnings` | array of strings | | warning kinds |
| `warnings_as_errors` | bool | `-werror` | |
| `error_limit` | number or string | `-errlmt` | |
| `green_mode`, `magic_mode`, `compiler_debug_mode` | bool | `-g` | |
| `tests_folder` | string | | the folder with the project's tests (default `tests`) |
| `profile` | string | `-profile` | `"all"`, `"marked"`, `"locks"`, `"marked,locks"`, `"off"`. A `-profile` on the command line wins |
| `ignore_files`, `ignore_folders` | array of strings | `-ignore`, `-ignoredir` | a path inside the project, else as written |
| `ignore_extern_files`, `ignore_extern_folders` | array of strings | | the same, paths as written |
| `extern_lib`, `extern_libs` | array of strings | `-L` | extra Sharp source folders ADDED to the standard library |
| `standard_library` | string | `-stdlib` | build with this standard library instead of the installed one |
| `native` | object | | your C++ (`sources`), `libraries` to link, the ready-made C libraries your `extern` blocks call; may hold `windows`/`linux`/`mac`/`x86`/`arm` sub-blocks |
| `cxx` | string | `-cxx` | the C++ compiler for native code (also env `SHARP_CXX`) |
| `kind` | string | | `"package"`: a library, no `main`, no executable; anything else or absent: a program |
| `package`, `sharp` | string | | a package's address (`github.com/owner/name`) and the lowest language version it works with |
| `description`, `tags`, `license` | string, array, string | | a package's line in the package index (read by `hone`) |
| `packages` | object | | `{ "github.com/owner/name": "1.2.0" }`: the packages used (written by `hone add`; version or range) |

### 1.6 Errors and warnings

`sharpc` prints one block per problem: `error[E....]` or `warning[W....]`, the place (`file:line:column`), the source line with a caret, then `= note:` and `= help:` lines with a fix. The final line is `N error(s)`. Real example (shortened; the compiler printed all six, each with notes and helps):

```
error[E0727]: the field `motor` of `car` is not given a value
 --> bad.sharp:7:5
  |
7 |     motor : engine;
  |     ^^^^^ a `engine` cannot be null, and this is not always given one
  |
  = help: give it a value where it is declared: `motor : engine = ...;` - or assign it in every constructor
  = help: if it may be missing, say so: `motor : engine?;` - or `excuse motor : engine;` when something else is certain to set it before it is read
```

Always READ the `= help:` lines: they are written to be followed literally. Error codes begin `E`, warnings `W`. A build with errors writes no program. `-w` hides warnings; `-werror` makes them errors; `-wextra` adds the off-by-default ones (for example W1034 `the local variable ... is never used`).

Codes seen while writing this section (each was triggered and printed by the compiler):

| Code | Message (shortened) | Usual fix |
|---|---|---|
| E0101 | `expected ')' / '}' / ';' at the end of ...` (syntax error) | balance the brackets, end the declaration; fix the FIRST syntax error first, later ones follow from it |
| E0303 | `there is no module named 'std.nothing'` | fix the name in `import ( ... )` (check the stdlib folder for the real module name) |
| E0341 | `'c' does not define 'f', which interface 'i' requires` | implement every function of the interface |
| E0390 | `this file does not say which module it belongs to` | start the file with `mod <name>;` |
| E0400 | `there is no variable, field or type named 'x' here` | declare it (`x := value;`), fix spelling (names are case-sensitive), or add the missing `import` |
| E0402 | `'a' has no member named 'g'` | the class or type has no such field or function; read its source |
| E0410 | `expected 'string' for the value of 'y', found a number ('int')` | types are not converted for you; write the value of the right type. Text in quotes is never a number |
| E0501 | `no 'f' takes (int, int)` | wrong number or types of arguments |
| E0600 | `'x' is already a local variable of this function` | `:=` declares; use `x = 2;` to assign again |
| E0605 | `not every path through 'f' returns a value` | add a `return` on every path |
| E0623 | `'x' is the value of this 'with': it cannot be given another value` | change its fields (`x.n = ...`), use a number box (`long_ref`), or set a variable declared before the `with` |
| E0700 | `the function 'unlock()' is private to 'car'` / `'key' is private` | declare `public`, or use a public function |
| E0714 | `'wheels' is 'const': it cannot be given a new value` | remove `const` or use another variable |
| E0720 | `'null' cannot be used for the value of 's': 'string' can never be null` | declare the type nullable: `s : string? = null;` |
| E0722 | `'s' may be null: '.size' cannot be used on it directly` | `s?.size()` (null when null) or `s!!.size()` (throws when null), or test `if(s != null)` first |
| E0727 | `the field 'motor' of 'car' is not given a value` | give a non-null field a value where declared, in `init { }`, or in every constructor; or make it `engine?` |
| E0933 | `-tests` build with no tests | write `tests "g" { test "n" { } }` declarations |
| W1034 | `the local variable 'unused' is never used` (only with `-wextra`) | remove it or name it `_unused` |
| W1054 | `'long' is cut to 'int' here` (a warning, the build succeeds) | `(b) as int` if it always fits, or keep a `long` |

A duplicate `import ( std.time )` line compiled without any message in my test.

A failing test run is not a compiler error: it prints `FAIL`, the left/right values and the line, and `RESULT FAIL`.

### 1.7 Packages with `hone`

A package is a public GitHub repository, written `github.com/<owner>/<repo>` (or just `<owner>/<repo>`, lower case; hone lowercases what you type). A version is a git tag `v1.2.3`. Two steps: INSTALL puts a package on the machine (works anywhere), ADD puts an installed package into a project. `add`, `list` and builds never download; a package that is not installed is an error naming the `hone install` to run. (`install`/`add`/`remove`/`update`/`uninstall` change files: quoted from `doc/HONE.md` and `hone help add`, NOT run. `hone list`, `hone search`, `hone config`, `hone help` were run.)

```
hone index update                       # fetch the list of packages onto this machine (network)
hone search yaml                        # offline search of that list: address, newest version, description, tags
hone info androdevcd/yaml               # one package's details and versions
hone install androdevcd/yaml            # onto this machine (the newest version); @0.2.0 or @0.2.x chooses
cd myapp
hone add androdevcd/yaml                # into the project: settings.json "packages" + packages.lock
hone add androdevcd/yaml 0.2.x          # a range
```

Real output of `hone search yaml` (index copy on this machine):

```
  androdevcd/yaml   0.2.0   YAML files read and written as Sharp values   [yaml, files, text, data]
```

Then in code, `import ( yaml )` (the package's name, the last part of its address; a dash becomes an underscore), and build with `sharpc -p -run`. A package's modules begin with its name (`mod yaml.something;`). Real output of `hone list` in a project with none: `demo  (no packages yet)`.

| Command | Meaning |
|---|---|
| `hone install <pkg>[@version]` | onto this machine; no name inside a project: fetch everything `packages.lock` lists (fresh checkout). `--locked`: the lock is never written (CI) |
| `hone add <pkg> [version]` | use an installed package in this project; version may be exact (`1.2.3`), `1.2.x`, `1.x`, `^1.2`, `[1.0, 2.1]` |
| `hone remove <pkg>` | stop using it here |
| `hone list` | the project's packages as a table (works offline) |
| `hone update [pkg \| all]` | outside a project: install the newest of what is installed; inside: move within the ranges `settings.json` asks for |
| `hone uninstall <pkg>[@version]` | take it off the machine (asks first; `--yes`) |
| `hone packages` | everything installed on this machine |
| `hone link <pkg> <folder>` / `hone unlink <pkg>` | use your own working copy of a package |
| `hone index update` / `hone index reset` | refresh / rebuild the offline index copy |
| `hone search <word...> [--tag <tag>]` | offline search; every word must match |
| `hone info <pkg>` | description, tags, license, versions |
| `hone check` | package authors: is this folder ready to publish |
| `hone login` / `hone logout` | a GitHub token (only needed if GitHub rate-limits you) |
| `hone config [get\|set\|unset] [key] [value]` | tool settings |
| `hone help [section\|command]` | help; sections: sharp, packages, project, index, config |

Project files: `settings.json` (what you asked for) and `packages.lock` (exactly what you got, with sha256). Commit both; never edit the lock by hand. The compiler reads the lock and never uses the network; a missing package says to run `hone install`. A package's own `settings.json` has `"kind": "package"`, `package`, `version`, `sharp`, `description`, `tags`, `license`.

### 1.8 The debugger `sdb`

Build with `-dbg` and WITHOUT `-O` to see the most, then run under `sdb`. Verified on the demo project:

```
sharpc -p -dbg
sdb -plain build/outputs/demo
```

```
at the start of the program: main#main  main.sharp:9   (thread 0, fiber 0)
->     9    println(greeting());
(sdb) break main.sharp:9
breakpoint 1 at main#main  main.sharp:9
(sdb) continue
hello, world!
the program ended with exit code 0
```

The program is stopped before it starts; `break <file>:<line>` or `break <module>#<function>` sets a breakpoint, `continue` goes on. There is no `run` command (use the `-run` option to start at once). Commands, by topic (from `help`): running: `continue, next, into, out, nexti, intoi, quit`; breakpoints: `break, breaks, clear, disable, enable, save`; looking: `backtrace, frame, list, locals, print, set`; threads: `threads, thread, fibers, fiber`; help: `keys, help`. `help <command>` says all about one. Options: `-run` start at once and stop only at breakpoints, `-b <place>` breakpoint before start, `-x <file>` read commands from a file then the keyboard, `-plain` scrolling text instead of the full-screen view, `-map <file>` name map of an `-obf` build, `-settings <file>` (default `sdb.json`), `-machine <port>` for an editor. A name written as `module#function` is how Sharp names functions in traces and tables (`main#main`).

Without a terminal (an AI running commands), use `-plain` and `-x commands.txt` as above.

### 1.9 The standard library: where to read it

The library is Sharp source, and its `/** ... */` doc comments in `std/**` are the reference for names, signatures and behaviour. Read the source instead of guessing from another language's library.

| Where | Path |
|---|---|
| An installed Sharp, Windows | `%LOCALAPPDATA%\Sharp\versions\<version>\lib\std` (and `lib\platform`) |
| An installed Sharp, Linux / Raspberry Pi | `~/.sharp/versions/<version>/lib/std` |
| The repository (https://github.com/AndroDevcd/Sharp) | `stdlib/std/**` (e.g. `stdlib/std/io`, `stdlib/std/testing`) |
| Examples in an install | `versions\<version>\examples` |
| Examples in the repository | `examples/` (`examples/docs/<name>.sharp` + `.out` are checked and run exactly as shown) |

The version in use is the text in `current` (`%LOCALAPPDATA%\Sharp\current`, here `0.8.1-dev`). The module name is the folder path: `std.io`, `std.testing`, `std.net.api`. An `import ( std.guikit.* )` takes a module and every module under it. The library is compiled lazily: only what the program uses is checked, unless `-nolazylib`.

Other docs in the repository: `GETTING_STARTED.md` (language tour), `README.md`, `doc/*.md` (manuals: TESTING, HONE, SQL, CRYPTO, HTTPS, ...), `compiler/doc/*.md`, and `tests/suite/**` (small commented files, one per feature).

### 1.10 AI quick start

1. Check the install: `sharpc -V` (capital V). If "not found": Sharp is not installed (or open a new terminal). Also `hone sharp list --offline`.
2. Install or update (ask the person first; these change the machine): download the archive from https://github.com/AndroDevcd/Sharp/releases/latest and run `windows\win-install.cmd` or `bash linux/unix-install.sh`; later `hone sharp update`. Check again with `sharpc -V`.
3. Learn from the source: read `<install>/versions/<v>/lib/std/...` for the library and `GETTING_STARTED.md`.
4. Write a file: first line `mod app;`, then `import ( ... )` lines, then `def main() { ... }`. For a project: `sharpc --new-project name`, edit `name/src/*.sharp`.
5. Compile: `sharpc file.sharp -o name` (or `sharpc -p` in a project folder). Add `-tests -run` for tests.
6. Run: `sharp name` (or `sharp build/outputs/<output>`; or add `-run` to the compile).
7. Fix errors: read each `error[E....]` block and its `= help:` lines, fix the FIRST error (later ones may follow from it), recompile. Repeat until `sharpc` prints no errors and exits 0. Then run the tests.
8. A missing package: `hone install owner/name` (then `hone add owner/name` in the project), only with the person's agreement.

## 2. The language: basics

This section covers everything in Sharp that is not a class: the shape of a program, comments, variables and constants, the number types and how they convert, strings, operators, `if` / `when` / loops, functions, null safety, enums, tuples, exceptions, type tests and the reserved words. Classes, interfaces, generics, dependency injection and tests have their own sections. Sharp looks like a mix of Kotlin and C, but it differs from both in many small places that a model will get wrong from habit; each such place is marked "Not like ...". Every program in this section was compiled and run; the output shown is the real output. A block that shows an error shows the compiler's real error code.

Quick map of the habits that fail in Sharp:

| You would write (other language) | Sharp |
|---|---|
| `var x = 5;` `val x = 5` `int x = 5;` | `x := 5;` or `x : int = 5;` |
| `fun f(a: Int): Int` / `int f(int a)` | `def f(a: int) : int { ... }` |
| `for (x in items)` / `for x in items:` | `foreach(x in items) { ... }` |
| `for (i in 0..10)` | `for(i := 0; i <= 10; i++)` or `foreach(i in new range(0, 10))` |
| `a and b`, `not a` | `a && b`, `!a` |
| `switch` / `case` | `when(x) { 1 -> { ... } else -> { ... } }` |
| `(string) o`, `o instanceof T` | `o as string`, `o is T` |
| `x.length`, `list.length` | `s.size()` / `s.length()` for text, `sizeof(array)` for arrays |
| `class b extends a` | `class b base a` (interfaces: `class b : i`) |
| `if (p != null) p.name` (smart cast) | not accepted: use `p?.name`, `p!!.name` or `with(p) as x { }` |

### 2.1 Program shape

A source file is a list of top-level items: `mod` (the module the file belongs to), `import` lines, then functions, global variables, classes, interfaces and enums, in any order. A program starts at the function `main`. A function may be used before the place where it is written.

```sharp
mod app;

def main(args: string[]) {
    println("count: " + sizeof(args));
    foreach(a in args) { println("arg: " + a); }
    if(sizeof(args) > 0) { exit(2); }
}
```

Run as `sharp prog eggs jam` (or `sharpc file.sharp -o prog -run -args "eggs jam"`) it printed:

```
count: 2
arg: eggs
arg: jam
exit code: 2
```

and with no arguments `count: 0` and exit code 0.

Rules:

- The first statement of a file is `mod name;`. A module name may have dots (`mod shop.app;`). Every file has exactly one `mod`.
- `main` is either `def main()` or `def main(args: string[])`. `args` holds what was typed after the program name; the array has no `.size()`: its length is `sizeof(args)`.
- `exit(code)` ends the program with that exit code (`exit()` is `exit(0)`). A program that ends because an exception was not caught prints `Unhandled exception on thread Main (most recent call last):`, the call trace and `class_name: message` (observed on the standard output) and exits with code 1.
- `println(x)` writes a value and a line end, `print(x)` without the line end; `eprintln` / `eprint` write to the error output. `read_line() : string` reads a line from the input. They need no import.
- `import` has no semicolon after its list and the list is in parentheses. `import std.io;` is a syntax error.

#### What needs an import

Classes of the module `std` itself need no import: `list`, `dictionary`, `string_builder`, `pair`, the exceptions, the `*_ref` number boxes, `println`, `exit`.

```sharp
mod app;

def main() {
    names := new list<string>();      // list, dictionary, string_builder: no import
    names.add("ann");
    ages := new dictionary<string, int>();
    ages["ann"] = 31;
    sb := new string_builder();
    sb.append("x");
    println("${names.size()} ${ages["ann"]} ${sb.build()}");
}
```

```
1 31 x
```

Everything in another module of the library is imported by module name, for example `std.util` (`range`, `uuid`, ...), `std.math` (`abs`, `sqrt`, `floor`, `min`, `max`, `pow`, `PI`, ...), `std.io`, `std.text`, `std.testing`. A name you did not import is an error that names the module to import:

```sharp
mod app;

def main() {
    r := new range(1, 3);
    println(abs(-3));
}
```

```
error[E0301]: there is no type named `range`
  = help: the class `range` is declared in module `std.util`, which this file does not import; add it to the import list:  import ( std.util )

error[E0400]: there is no function, class or variable named `abs` here
  = help: the function `std.math#abs` exists: add `import (std.math)` to this file
```

Other import forms. A name can always be written with its module and `#`, and a whole import list can be given one alias (`import ( ... ) as alias`, used as `alias#name`):

```sharp
mod shop.app;

import (
    std.util,
    std.math
) as tools

import ( std.text );

def main() {
    r := new tools#range(1, 3);          // alias#name
    println(r.size());
    println(tools#abs(-4));
    q := new std.util#range(1, 9);       // module#name always works
    println(q.size());
}
```

```
3
4
9
```

`import ( std.guikit.* )` imports a module and the modules under it.

### 2.2 Comments

`// to the end of the line` and `/* ... */`. Block comments NEST: every `/*` inside one needs its own `*/`. `/** ... */` in front of a declaration is the documentation comment (the library's reference is written in them). There is no `#` comment: `#` is the module separator.

### 2.3 Variables, constants and defaults

| Form | Meaning |
|---|---|
| `x := 5;` | declare `x`; the type comes from the value |
| `x : long = 5;` | declare with the type written |
| `x : int;` | declare without a value (see "starts as" below) |
| `a : int = 1, b = 2;` | several names in one statement: only the FIRST has `: type`; later ones are `name` or `name = value` |
| `const K := 1;` / `const K : int = 1;` | constant: assigning to it again is error E0714 |
| `x = 6;` | assign (a variable is declared once with `:=` or `:`, then assigned with `=`) |

```sharp
mod app;

// a line comment
/* a block comment
   /* block comments nest */
*/

limit := 10;                 // a global; its type (int) is worked out
const NAME := "sharp";       // a global constant
count : long = 0;            // a global with the type written

class account {
    const bank : string = "sharp bank";   // a constant field
    const id : int;                       // set once, in the constructor
    balance : int = 0;
    account(id: int) { self->id = id; }
}

def main() {
    x := 5;                  // int
    y : long = 7;
    z := 1.5;                // double
    s := "hi";               // string
    b := true;               // bool
    c := 'a';                // char
    println("$x $y $z $s $b $c");
    count += 3;
    println(count + limit);
    const four := 4;         // a constant local
    println(four * 2);
    a : int = 1, d = 2;      // several in one statement: only the first has a type
    p := 1, q;
    q = 2;
    println(a + d + p + q);
    println(NAME);
    acc := new account(7);
    println(acc.id);
    u : int;                 // a number without a value starts at 0
    t : string;              // text starts empty
    f : bool;                // bool starts false
    println("[$u] [$t] [$f]");
}
```

```
5 7 1.5 hi true a
13
8
6
sharp
7
[0] [] [false]
```

Rules and differences:

- Not like Kotlin/Java: there is no `var`, `val`, `let` or `final`. `var q = 5;` is error E0100 ("a declaration is written name first, then the type": write `q := 5;`). `int x = 5;` is the same error.
- A name is declared once per function: declaring `f` again while the first `f` is in scope is E0600. A parameter or local may have the same name as a global (it hides it). A global can be assigned from any function.
- Globals are declared at the top level, with the same two forms, and read and written from every function.
- `const` fixes the variable, not the object it holds: a `const` list can still have items added. A `const` field may be assigned once, in a constructor (`self->id = id;`). Assigning a constant:

```sharp
mod app;

const K := 1;

class car {
    const wheels : long = 4;
}

def main() {
    K = 2;
    const loc := 3;
    loc = 4;
    c := new car();
    c.wheels = 6;
}
```

```
error[E0714]: `K` is `const`: it cannot be given a new value
error[E0714]: `loc` is `const`: it cannot be given a new value
error[E0714]: `wheels` is `const`: it cannot be given a new value
```

- A local number, `bool` or `string` without a value starts as 0, `false` and the empty string. A local of a class, interface, enum, function or array type that cannot be null and is written without a value must be given one on EVERY path before it is read, or the compiler stops with `E0729` (`o : person; println(o.name);` is refused). Give it a value where it is declared, make it `person?`, or write `excuse o : person;` ("set another way; trust me").
- A field of a class that cannot be null must be given a value (where it is declared, in `init`, or in every constructor) or the compiler stops with E0727. Mark a field `excuse` to say it is set later, or make it `T?`:

```sharp
mod app;

class engine { }

class car {
    motor : engine = new engine();       // non-null fields need a value
    spare : engine?;                     // may be missing: starts as null
    excuse later : engine;               // the compiler does not ask; set it before use
}

def main() {
    c := new car();
    println(c.spare == null);
    println(c.motor != null);
}
```

```
true
true
```

- `self->field` is how a constructor names a field that a parameter hides (`self->id = id;`). Inside a method a field is used by its plain name.

### 2.4 Numbers

#### The types

| Type | What it is |
|---|---|
| `int` | 32-bit whole number (the type of `5` and of `x := 5`) |
| `long` | 64-bit whole number (the type of a literal that does not fit an `int`, e.g. `5000000000`) |
| `double` | decimal number (the type of `1.5`, of `1e3` and of the result of `**`) |
| `short`, `ushort`, `uint`, `ulong` | 16-bit / unsigned 16-bit / unsigned 32-bit / unsigned 64-bit |
| `char` | a SIGNED 8-bit number (-128..127) that holds one byte of text |
| `uchar` (also written `byte`) | unsigned 8-bit, 0..255 |
| `bool` | `true` / `false` |
| `string` | an object: text as UTF-8 bytes (see 2.5) |

There is no `float`, no `decimal` and no `var`. These names are keywords, so they cannot be variable names. Number literals: `42`, `1_000_000` (underscores allowed), `0xFF` (lower-case `0x` only; a hex literal too big for an `int` is a `long`), `1.5`, `1e3`, `'a'` (a `char`). There are no suffixes (`10L` is error E0112), no `0b101` and no octal.

```sharp
mod app;

def kind(x: int) : string { return "int"; }
def kind(x: long) : string { return "long"; }
def kind(x: double) : string { return "double"; }
def kind(x: char) : string { return "char"; }
def kind(x: bool) : string { return "bool"; }
def kind(x: string) : string { return "string"; }

def main() {
    i : int = 5;
    l : long = 5;
    d : double = 5;
    c : char = 'a';
    println("5            " + kind(5));
    println("5000000000   " + kind(5000000000));
    println("0xFF         " + kind(0xFF));
    println("1.5          " + kind(1.5));
    println("1e3          " + kind(1e3));
    println("'a'          " + kind('a'));
    println("int + int    " + kind(i + i));
    println("int + long   " + kind(i + l));
    println("int + double " + kind(i + d));
    println("char + 1     " + kind(c + 1));
    println("int / 2      " + kind(i / 2));
    println("int < int    " + kind(i < i));
    println("2 ** 3       " + kind(2 ** 3));
    println("\"ab\".size()  " + kind("ab".size()));
    println("sizeof(arr)  " + kind(sizeof("ab".to_bytes())));
}
```

```
5            int
5000000000   long
0xFF         int
1.5          double
1e3          double
'a'          char
int + int    int
int + long   long
int + double double
char + 1     int
int / 2      int
int < int    bool
2 ** 3       double
"ab".size()  long
sizeof(arr)  int
```

Rules read off this: the result of an operator is the wider of the two operand types (`int`/`long` -> `long`, anything with a `double` -> `double`); arithmetic on `short`, `char` and the like gives an `int`; `**` always gives a `double`; `.size()` of text is a `long`; `sizeof(array)` is an `int`.

#### Overflow and wrap-around

A number stored in a type wraps around like the C type of that size; there is never an overflow error:

```sharp
mod app;

def main() {
    c : char = 127;
    c++;
    println(c as int);              // char is a signed byte
    uc : uchar = 255;
    uc++;
    println(uc as int);
    s : short = 32767;
    s++;
    println(s as int);
    i : int = 2147483647;
    i++;
    println(i);
    l : long = 9223372036854775807;
    l++;
    println(l);
    b : byte = 255;                 // byte is another name for uchar
    println(b as int);
    println(0xFFFFFFFF);            // a hex literal that does not fit an int is a long
    println(1_000_000);
}
```

```
-128
0
-32768
-2147483648
-9223372036854775808
255
4294967295
1000000
```

An unsigned 64-bit value above 2^63 prints as a negative number (`ulong` 0 minus 1 prints `-1`).

Surprising: an expression of type `int` is WORKED OUT with 64 bits and is cut to 32 bits only where it is stored in an `int` (a variable, a field, a function result). Passed straight to `println` or to a parameter it keeps its full value:

```sharp
mod app;

def twice(x: int) : int { return x * 2; }
def show(x: int) { println(x); }

class box { n : int = 2000000000; }

def main() {
    i : int = 2000000000;
    println(i + i);          // worked out in 64 bits and printed as it is
    r := i + i;
    println(r);              // stored in an int: cut to 32 bits
    l : long = i + i;
    println(l);              // stored in a long: kept
    println(twice(i));       // returned as an int: cut
    show(i + i);             // passed on as it is
    b := new box();
    b.n = b.n + b.n;
    println(b.n);            // stored in an int field: cut
}
```

```
4000000000
-294967296
4000000000
-294967296
4000000000
-294967296
```

Use `long` for anything that can pass about 2 billion.

#### Casts with `as` and implicit narrowing

`x as T` converts a number to number type `T`: a decimal loses its fraction (toward zero, nothing is rounded), then only the low bits that fit `T` are kept. It binds TIGHTER than `*` and `/` (so `9 / 2 as double` is `9 / (2 as double)`, which is 4.5). A cast does not turn a number into text or an object: `n as string` is E0412.

```sharp
mod app;

def main() {
    println(3.99 as int);                // the fraction is cut off, toward zero
    println(-3.99 as int);
    println(300 as uchar);               // then only the low bits are kept
    println(7 as double / 2);            // `as` binds tighter than `/`
    println((7 as double) / 2);
    println(9 / 2 as double);            // this is 9 / (2 as double)
    n : long = 5;
    println(n as double);
    println('a' as int);
    println(97 as char);                 // println of a char prints its number
    println("" + (97 as char));           // text + char gives the character
    println(true as int);
    e : int = 3.9 as int;                // writing the cut silences the warning
    println(e);
}
```

```
3
-3
44
3.5
3.5
4.5
5
97
97
a
1
3
```

Giving a wider number to a narrower variable compiles but WARNS, and the value is cut (so write the `as` when the cut is intended):

```sharp
mod app;

def main() {
    big : long = 5000000000;
    k : int = big;
    e : int = 3.9;
    println("$k $e");
}
```

```
warning[W1054]: `long` is cut to `int` here
  = note: a whole number given to a narrower type keeps only its last 32 bits; a value that does not fit becomes another number, with no error
warning[W1055]: `3.9` has a fraction, and `int` holds whole numbers
  = note: a decimal given to a whole-number type loses what is behind the point; nothing is rounded
705032704 3
```

A whole number given to a `double` variable just becomes a decimal (`d : double = 5;`). Text to number goes through the string functions (`"42".to_int()`, `to_long()`, `to_double()`, and `to_int_or(fallback)`, `to_int_or_null()`), never through `as`. Number to text is `"" + n` or `"$n"`. `println(1.5)` prints `1.5` and `println(2.0)` prints `2`: a decimal with no fraction prints without `.0`.

#### Division and remainder

Not like Python 3 / JavaScript: `int / int` is a WHOLE division, as in Java and C. Dividing by zero throws; `%` takes the sign of the left operand. A decimal is only produced when an operand is a decimal.

```sharp
mod app;

def main() {
    println(7 / 2);
    println(-7 / 2);
    println(7 % 3);
    println(-7 % 3);
    println(7 / 2.0);
    println(7.5 % 2);
    println(2 ** 10);
    println(2 ** 3 ** 2);
    println(-2 ** 2);
    d : double = 7 / 2;      // the division is whole, the 3 becomes 3.0
    println(d);
    zero := 0;
    try {
        println(5 / zero);
    } catch(e: invalid_operation_exception) {
        println("whole division: " + e.get_message());
    }
    try {
        println(5 % zero);
    } catch(e: invalid_operation_exception) {
        println("remainder: " + e.get_message());
    }
    z : double = 0;
    println(5.0 / z);
    println(-5.0 / z);
    println(z / z);
}
```

```
3
-3
1
-1
3.5
1
1024
512
4
3
whole division: division by zero
remainder: remainder of a division by zero
Infinity
-Infinity
NaN
```

Details to remember: `-7 / 2` is -3 (toward zero); `7.5 % 2` is `1` (the remainder works on whole numbers); a whole division by zero throws `invalid_operation_exception` (not `division_by_zero_exception`, and `arithmetic_exception` does not catch it); a decimal division by zero gives `Infinity` / `NaN`; `**` groups from the right (`2 ** 3 ** 2` is 512) and `-2 ** 2` is 4 because the minus is applied first. `d : double = 7 / 2` is 3: the division finishes before the conversion, so write `7 / 2.0`.

#### Boxed numbers: `int_ref`, `long_ref`, `double_ref`, ...

Every plain number has a box class named `<type>_ref` (`int_ref`, `long_ref`, `double_ref`, `char_ref`, `short_ref`, `byte_ref`, ...) that holds the number in `.value`. A box is an OBJECT: variables that hold it share it, it can be passed to a parameter of type `object`, and it has members (`to_string()`). A plain number is a value: each variable has its own copy and it has NO members.

```sharp
mod app;

def bump(n: int_ref) { n += 10; }

def main() {
    a : int_ref = 5;          // a box: an object that holds a number in .value
    b := a;                   // the same box, not a copy
    b += 1;
    println(a.value);
    bump(a);                  // a function can change the caller's box
    println(a.value);
    plain : int = a.value;    // a plain copy
    plain++;
    println(a.value);

    o : object = new int_ref(42);     // an object variable needs a box, not a plain 42
    println(o is int_ref);
    n := o as int_ref;
    println(n.value);
    m := new long_ref(9);
    println(m.value + 1);
}
```

```
6
16
16
true
42
10
```

What a model tries and the compiler refuses:

```sharp
mod app;

def main() {
    o : object = 42;
    n : int = 5;
    println(n.to_string());
    println(n as string);
}
```

```
error[E0410]: expected `object` for the value of `o`, found a number (`int`)
  = help: wrap it: `new int_ref(42)`
error[E0405]: `n` is a number (`int`): it has no member `to_string`
  = help: the class `int_ref` has a `to_string`: `new int_ref(n).to_string()`
error[E0412]: a number (`int`) cannot be cast to `string`
  = help: make an object that holds it: `new int_ref(n)`
```

Use a box only where an object is needed (`object`, a place that must see another variable's change, generic `T` fields that hold numbers inside library classes). Everywhere else use the plain types.

#### Numbers that may be null: `long?`, `double?`, `bool?`

A `?` after a number type gives a plain number that may also be null (it is not a box and has no members). You use it with `== null`, `!= null`, `?:` (a number to use instead), `!!` (take the number, throws `nullptr_exception` when null) and `with`. No other operator works on it, and `println` does not take it.

```sharp
mod app;

class reading {
    count : long? = null;        // a number that may be null
    ratio : double? = null;
}

def maybe(want: bool) : long? {
    if(want) { return 41; }
    return null;
}

def main() {
    x : long? = null;
    println(x == null);
    println(x ?: -1);            // ?: gives the number when it is null
    x = 7;
    println(x!!);                // !! takes the number out (throws nullptr_exception on null)
    println(x ?: -1);
    println(maybe(true) ?: 0);
    println(maybe(false) ?: 0);
    flag : bool? = null;
    println(flag ?: false);
    with(maybe(true)) as v {     // inside the block v is a plain long
        println("got " + (v + 1));
    } else {
        println("none");
    }
    r := new reading();
    println(r.count ?: 0);
    r.count = 3;
    println(r.count!! * 2);
    println("count: " + r.count);
    try {
        y : long? = null;
        println(y!!);
    } catch(e: nullptr_exception) {
        println("!! on null throws");
    }
}
```

```
true
-1
7
7
41
0
false
got 42
0
6
count: 3
!! on null throws
```

Refused:

```sharp
mod app;

def maybe(want: bool) : long? {
    if(want) { return 41; }
    return null;
}

def main() {
    println(maybe(true));
    n : long? = 5;
    total : long = n + 1;
    name : string? = "ann";
    len := name?.size() ?: 0;
}
```

```
error[E0501]: no `println` takes (long?)
error[E0511]: `+` cannot be used with `long?` and a number (`int`)
  = help: take the number first: `n!!` (throws when it is null) or `n ?: 0` (a number to use instead)
error[E0725]: `?.` cannot give a plain number: when `name` is null there is no `long` to give
  = help: say what the number is then: `name != null ? name!!.<member> : 0`
```

### 2.5 Strings

A `string` is an immutable object: a run of UTF-8 bytes. Nothing changes a string; every function gives a NEW string (`s += "x"` makes a new string and assigns it). `==` and `!=` compare the text. `<`, `>` are NOT defined on text (error E0511): use `a.compare_to(b) < 0`. `size()` and `length()` count BYTES (`"café".size()` is 5). A `string` is never null unless written `string?`.

#### Interpolation and escapes

`"$name"` puts in a variable, `"${expr}"` puts in any expression. After `$` only the name is taken (letters, digits, `_`), so `"$name.size()"` is the name followed by the text `.size()`. A string with `$` pieces is ONE value, so `"n=$n".size()` is the size of the finished text.

```sharp
mod app;

class pt {
    x : int = 3;
    def twice() : int { return x * 2; }
}

def main() {
    p := new pt();
    n := 4;
    name := "Ann";
    println("hello $name, you have $n items");
    println("$name's");                    // the name stops at the first non-name character
    println("${name}s");                   // ${ } when text follows directly
    println("$name.size()");               // only the name is taken: "Ann" then ".size()"
    println("${name.size()}");             // an expression needs ${ }
    println("${p.x} ${p.twice()} $n$n");
    println("${n > 3 ? "big" : "small"}"); // a string inside ${ } is fine
    println("n=$n".size());                // a string with $ in it is ONE value
    println("price \$5 or $$5 or $5");     // \$ and $$ are a dollar sign; $5 too
    println("tab[\t] quote[\"] back[\\] quote2[\']");
    println("café");                  // non-ASCII text is written as itself (the file is UTF-8)
    println("end$");
    println("size of \"café\" is " + "café".size());   // UTF-8 bytes
}
```

```
hello Ann, you have 4 items
Ann's
Anns
Ann.size()
3
3 6 44
big
3
price $5 or $5 or $5
tab[	] quote["] back[\] quote2[']
café
end$
size of "café" is 5
```

Escapes: `\n \t \r \0 \b \v \f \a \\ \" \' \$` only. There is NO `\u` escape (`"\u00e9"` is error E0114): write non-ASCII characters as themselves in the source file, which is UTF-8. Any other backslash sequence (`"\q"`) is error E0114. A `$` not followed by a name or `{` is a plain `$`. A string literal may not contain a real line end (E0115 "this string is never closed"): use `\n` or a text block.

`+` joins text: text on the LEFT of `+` takes any number, bool or char (`"a" + 1 + 2` is `a12`); a number on the left of text is an error (`1 + 2 + "a"` is E0511: write `"" + 1 + 2 + "a"`, which gives `12a`).

#### Text blocks

A string between backticks may run over many lines. It is taken literally: quotes and backslashes are themselves, only `$name`, `${ }` and the escapes `\$` and `` \` `` act. The indentation shared by all lines is removed, and the first and last lines are dropped when they hold only spaces. A `${value}` alone on its line puts a multi-line value in at that indentation. Text blocks are how code that writes code is written.

```sharp
mod app;

def main() {
    name := "point";
    code := `
        class ${name} {
            label : string = "$name";   // "quotes" and \ are themselves
            cost : string = "\$5";
        }
    `;
    println(code);
    println(code.size());

    one := `  keeps its spaces`;      // on one line: taken as written
    println("[" + one + "]");

    fields := "a : int;";
    body := `
        class two {
            ${fields}
        }
    `;
    println(body);
}
```

```
class point {
    label : string = "point";   // "quotes" and \ are themselves
    cost : string = "$5";
}
106
[  keeps its spaces]
class two {
    a : int;
}
```

#### Characters

`'a'` is a `char`: a plain signed byte, not an object. `println(c)` of a `char` prints its NUMBER; `"$c"` and `"" + c` give the letter. Arithmetic on chars gives numbers (`'A' + 1` is 66; `(... ) as char` makes it a char again). `s.at(i)` (and `char_at`, `first()`, `last()`) give a plain `char`.

```sharp
mod app;

def main() {
    s := "Hello";
    c := s.at(0);                  // a plain char
    println(c);                    // 72
    println("$c");                 // H
    println(c == 'H');
    println('A' + 1);              // 66: char arithmetic gives numbers
    println("" + ('A' + 1) as char);
    println(new string(c));        // a string from one char

    buf := new char[3];            // a char array
    buf[0] = 'a'; buf[1] = 'b'; buf[2] = 'c';
    println(new string(buf));
    println(sizeof(buf));          // an array has sizeof, no members
    println(new string(buf, 1, 3));
    bytes := "hey".to_bytes();     // a copy: changing it leaves the text alone
    bytes[0] = 'H';
    println(new string(bytes));

    for(i := 0; i < s.size(); i++) { print(s.at(i) as int); print(" "); }
    println("");
    foreach(ch in "xyz") { print("" + ch); }
    println("");

    sb := new string_builder();    // build text piece by piece
    for(i := 0; i < 3; i++) { sb.append("n"); sb.append("" + i); }
    println(sb.build());
}
```

```
72
H
true
66
B
H
abc
3
bc
Hey
72 101 108 108 111 
xyz
n0n1n2
```

Surprising: indexing text with `[ ]` gives a `char_ref` OBJECT, not a `char`; it prints as the letter and its number is `.value`. Prefer `at(i)`:

```sharp
mod app;

def main() {
    s := "Hello";
    i := 1;
    c := s[i];                  // [] on a string gives a char_ref (an object)
    println(c);                 // e   (an object prints as its character)
    println(c.value);           // 101
    println(s[i] == 'e');
    d := s.at(i);               // at() gives a plain char
    println(d);                 // 101
}
```

```
e
101
true
101
```

Pitfall: `string_builder.append(i)` with an `int` picks the overload that appends a CHARACTER; append `"" + i` for the digits. In a loop that builds text, use a `string_builder` (`+=` on a string copies the whole string each time).

#### String functions

These are members of every string (declared in `std/text/string/*.sharp`; the library reference has every one). Positions are `long`; "not found" is -1; none of them changes the string. A bad position throws `out_of_bounds_exception`.

| Group | Functions |
|---|---|
| size | `size()` / `length()`, `is_empty()`, `is_not_empty()`, `is_blank()`, `is_not_blank()` |
| characters | `at(pos)`, `char_at(pos)`, `char_at_or(pos, fallback)`, `first()`, `last()`, `first_or(c)`, `last_or(c)`, `chars()` (a `char_ref[]`), `to_bytes()` (a `char[]` copy) |
| search | `index_of(text)`, `index_of(text, start)`, `last_index_of(text)`, `index_of_char(c)`, `contains(text)`, `contains_char(c)`, `contains_any(chars)`, `contains_ignore_case(text)`, `count(text)`, `count_char(c)`, `starts_with(p)`, `ends_with(s)`, `starts_with_ignore_case(p)` |
| slices | `substring(start)`, `substring(start, end)` (end not included), `take(n)`, `take_last(n)`, `drop(n)`, `drop_last(n)`, `substring_before(delim)`, `substring_after(delim)`, `substring_before_last`, `substring_after_last`, `remove_prefix(p)`, `remove_suffix(s)`, `reversed()`, `repeat(n)` |
| trim and pad | `trim()`, `trim_start()`, `trim_end()`, `trim_chars(chars)`, `collapse_whitespace()`, `pad_start(width)`, `pad_start(width, ch)`, `pad_end(width[, ch])`, `center(width[, ch])` |
| change | `replace_all(old, new)`, `replace_first`, `replace_last`, `replace_char(old, new)`, `replace_range(start, end, text)`, `insert(pos, text)`, `remove(text)`, `remove_chars(chars)`, `retain_chars(chars)`, `with_char_at(pos, ch)` |
| split and join | `split(delim) : string[]`, `split(delim, limit)`, `split_any(chars)`, `split_whitespace()`, `lines()`, `chunked(n)`, `string.join(sep, parts)`; on a list: `list.join(", ")`, `list.join(", ") { it.name }` |
| case | `to_upper()`, `to_lower()`, `capitalize()`, `decapitalize()`, `swap_case()`, `title_case()`, `is_upper()`, `is_lower()` |
| compare | `compare_to(other)`, `compare_to_ignore_case`, `equals_ignore_case(other)`, `is_digits()`, `is_letters()`, `is_letters_or_digits()`, `is_ascii()`, `is_palindrome()` |
| convert | `to_int()`, `to_long()`, `to_double()`, `to_bool()`, each with `_or(fallback)` and `_or_null()`; `is_number()`, `is_integer()`. A bad number throws `number_format_exception`. |
| format | `format(args: string...)` with `{}` / `{0}` / `{{` (any number of strings, or an array), `escape()`, `unescape()`, `quote()`, `ellipsize(max)` |

```sharp
mod app;

def main() {
    s := "Hello, World";
    println(s.size());                       // 12: the number of bytes, a long
    println(s.length());                     // the same
    println(s.at(1));                        // 101: a char prints as its number
    println("" + s.at(1));                   // e
    println(s.substring(0, 5));              // Hello: start, end (end not included)
    println(s.substring(7));                 // World
    println(s.index_of("World"));            // 7, or -1
    println(s.contains("lo,"));
    println(s.to_upper() + s.to_lower());
    println(s.replace_all("l", "L"));
    println(s.starts_with("Hell") && s.ends_with("ld"));
    println("  pad ".trim() + "|");
    println("7".pad_start(3, '0'));
    println("ab".repeat(3) + "abc".reversed());
    parts := "a,b,c".split(",");             // a string[]
    println(sizeof(parts));
    foreach(p in parts) { print(p + " "); }
    println("");
    println("42".to_int() + 1);
    println("3.5".to_double());
    println("x".to_int_or(-1));
    println("a" == "a");                     // == compares the text
    println("a".compare_to("b") < 0);        // < is not defined on text
    println("{} + {}".format("1", "2"));
    println("hello world".title_case());
    println(string.join("-", { "a", "b", "c" }));
    names := new list<string>();
    names.add("p");
    names.add("q");
    println(names.join(", "));
    println("abc".contains_char('b'));
    println("a" + 1 + 2);                    // text on the left takes numbers
    println("v=" + 1.5 + true + 'c');
    println("" + 1 + 2 + "a");
}
```

```
12
12
101
e
Hello
World
7
true
HELLO, WORLDhello, world
HeLLo, WorLd
true
pad|
007
abababcba
3
a b c 
43
3.5
-1
true
true
1 + 2
Hello World
a-b-c
p, q
true
a12
v=1.5truec
12a
```

### 2.6 Operators

| Group | Operators |
|---|---|
| arithmetic | `+ - * / % **` (`**` is a power, always a `double`, groups from the right) |
| compare | `== != < > <= >=` (give `bool`; on text only `==` and `!=`) |
| logic | `&& \|\| !` (short circuit; `and`, `or`, `not` are not Sharp) |
| bits | `& \| ^ << >>` (there is no `~`) |
| assign | `= += -= *= /= %= &= \|= ^=` (there is NO `<<=`, `>>=`, `**=`, `&&=`, `\|\|=`) |
| step | `++` `--`, prefix and postfix |
| choice | `a ? b : c` |
| null | `?.` `?:` `!!` (see 2.9) |
| types | `is`, `as` (see 2.12) |
| membership | `x in holder`, `x !in holder` (asks the holder's `contains`; a map asks its keys; text asks for a piece of text) |

Operands are evaluated left to right, as written. `==` on two objects of a class without `operator==` asks whether they are the same object; strings compare by text.

```sharp
mod app;

import ( std.util )

class pt { x : int = 1; }

def side(tag: string, v: bool) : bool { print(tag); return v; }

def main() {
    println(2 + 3 * 4);                 // 14
    println(2 ** 3 ** 2);               // 512: ** groups from the right
    println(-2 ** 2);                   // 4: the minus is applied first
    println(1 << 4);                    // 16
    println(256 >> 2);                  // 64
    println(12 & 10);                   // 8
    println(12 | 10);                   // 14
    println(12 ^ 10);                   // 6
    println(5 > 3 && 2 > 1 || false);   // true
    a := 5;
    a += 2; a -= 1; a *= 3; a /= 4; a %= 3;
    println(a);                         // 1
    i := 0;
    j := i++;                           // j gets the old value
    k := ++i;                           // k gets the new value
    println("" + i + " " + j + " " + k);
    println(side("A", false) && side("B", true));   // B is not evaluated
    println(side("A", true) || side("B", true));    // B is not evaluated
    p := new pt();
    q := new pt();
    println(p == q);                    // false: two objects
    println(p == p);                    // true
    println("ab" == "a" + "b");         // true: text compares by content
    println(0.1 + 0.2 == 0.3);          // false: decimals are binary fractions
    m := 3;
    println(m > 2 ? m > 5 ? "huge" : "mid" : "small");
    println(m in new range(1, 5));      // `in` asks the right side's contains(...)
}
```

```
14
512
4
16
64
8
14
6
true
1
2 0 2
Afalse
Atrue
false
true
true
false
mid
true
```

Notes:

- A comparison is a `bool`. A number is accepted as the condition of `if` (non-zero is true), but a number does not become a `bool` by assignment (`x : bool = n;` is E0410): write `n != 0`. A `string` as a condition is E0411.
- Enum values have `==` and `!=` but no `<`: compare `.ordinal`.
- `a ? b : c` may be nested (above).
- The words `and` / `or` / `not` / `instanceof` / `===` are recognised and reported with the Sharp spelling, they do not work.

### 2.7 `if`, `else`, `when`

`if(cond) { ... } else if(cond) { ... } else { ... }`: the condition is ALWAYS in parentheses; the braces may be left off around a single statement.

`when` is the multi-way branch (there is no `switch` / `case`). The subject is compared with each clause's values in order; the first clause that matches runs, and there is NO fall through, no `break` needed. A clause is `value, value -> statement` where the statement is a `{ block }` or one statement (even `return x;`). `else ->` runs when nothing matched. Without a subject, `when { cond -> ... }` runs the first clause whose condition is true. The values may be numbers, text, chars or enum values.

```sharp
mod app;

import ( std.util )

enum color { red, green, blue }

def describe(n: int) : string {
    if(n < 0) { return "negative"; }
    else if(n == 0) { return "zero"; }
    else { return "positive"; }
}

def grade(score: int) : string {
    when {
        score >= 90 -> return "A";
        score >= 80 -> return "B";
        else -> return "C";
    }
}

def main() {
    println(describe(-1) + " " + describe(0) + " " + describe(5));
    if(true) println("one statement needs no braces");
    x := 7;
    when(x) {
        1 -> { println("one"); }
        2, 3 -> { println("two or three"); }
        else -> { println("other"); }
    }
    println(grade(95) + grade(85) + grade(10));
    c := color.green;
    when(c) {
        color.red -> { println("R"); }
        color.green -> { println("G"); }
    }
    word := "dog";
    when(word) {
        "cat", "dog" -> println("pet");
        else -> println("wild");
    }
    println(x > 5 ? "big" : "small");
    println(3 in new range(1, 5));
    println(4 !in new range(1, 3));
}
```

```
negative zero positive
one statement needs no braces
other
ABC
G
pet
big
true
true
```

Not like Kotlin: `when` is a STATEMENT, not an expression (`y := when(x) { ... };` is error E0102), a `when` with a subject has no `is T ->` clauses and no range clauses (`1..5 ->` is a syntax error). Test types with the subject-less form: `when { item is string -> ...; item is dog -> ...; else -> ... }`. A `return` / `break` / `continue` inside a `when` clause acts on the function or loop around it.

### 2.8 Loops

| Loop | Form |
|---|---|
| C `for` | `for(i := 0; i < n; i++) { }`; any part may be empty: `for(;;) { }` |
| `while` | `while(cond) { }` |
| `do` | `do { } while(cond);` |
| `foreach` | `foreach(x in things) { }` over an array, a `list`, a `string` (its chars), a `range`, a dictionary (`foreach(e in d)` gives pairs: `e.first`, `e.second`; `d.keys()`, `d.values()`) or any class that is `loopable`, or `indexed<t>` (walked by position, with its `size()` and `[i]`; a class that is both is walked by position) |
| leave / skip | `break;` leaves the innermost loop, `continue;` goes to its next round (also from inside a `when` or `with`) |

There is no `for(x in items)` (Python / Kotlin), no `0..10` range syntax and no loop labels. Ranges are objects of `std.util` (import it): `new range(1, 4)` is 1 2 3 4 (the end is INCLUDED), `range.until(0, 4)` is 0 1 2 3, `new range(10, 1, -3)` counts down by a step; `double_range` is the same for decimals; `range.down_to(a, b)`, `.reversed()`, `.stepped(n)`, `.contains(v)` and `.size()` exist. A `for` variable belongs to the loop and the name can be used again in the next loop.

```sharp
mod app;

import ( std.util )

def main() {
    for(i : int = 0; i < 3; i++) { print(i); print(" "); }
    println("");
    for(i := 10; i > 0; i -= 4) { print(i); print(" "); }
    println("");
    n := 3;
    while(n > 0) { print(n); n--; }
    println("");
    do { print("once "); n++; } while(n < 1);
    println("");
    arr := new int[] { 4, 5, 6 };
    foreach(v in arr) { print(v); print(" "); }
    println("");
    foreach(i in range.until(0, 4)) { print(i); print(" "); }       // 0 1 2 3
    println("");
    foreach(i in new range(1, 4)) { print(i); print(" "); }         // 1 2 3 4: the end is included
    println("");
    foreach(i in new range(10, 1, -3)) { print(i); print(" "); }    // 10 7 4 1
    println("");
    foreach(ch in "abc") { print("" + ch); }
    println("");
    d := { "a": 1, "b": 2 };
    foreach(k in d.keys()) { print(k + "=" + d[k] + " "); }
    println("");
    foreach(e in d) { print(e.first + "->" + e.second + " "); }
    println("");
    for(i := 0; i < 10; i++) {
        if(i % 2 == 0) { continue; }
        if(i > 7) { break; }
        print(i);
    }
    println("");
    for(i := 0; i < 3; i++) {
        for(j := 0; j < 3; j++) {
            if(j == 1) { break; }          // leaves only the inner loop
            print("$i$j ");
        }
    }
    println("");
    k := 0;
    while(true) { k++; if(k > 4) { break; } }
    for(;;) { k++; if(k > 8) { break; } }
    println(k);
}
```

```
0 1 2 
10 6 2 
321
once 
4 5 6 
0 1 2 3 
1 2 3 4 
10 7 4 1 
abc
a=1 b=2 
a->1 b->2 
1357
00 10 20 
9
```

The compiler recognises the habits of other languages and says what to write:

```sharp
mod app;

def main() {
    items := { 1, 2, 3 };
    for(x in items) { }
    foreach(i in 0..10) { }
}
```

```
error[E0100]: a loop over the items of something is written `foreach` in Sharp
  = help: write: `foreach(x in items)`
error[E0100]: Sharp has no range `0..10`: it counts with a `for` loop
  = help: write: `for(i := 0; i <= 10; i++)`
```

(`{ 1, 2, 3 }` is an array literal, `{ "a": 1 }` a dictionary literal; `new int[] { 4, 5, 6 }` is the array with the type written. An array's length is `sizeof(items)`.)

### 2.9 Functions

`def name(param: type, ...) : result_type { body }`. The result type is written after a colon; leave it out for a function that returns nothing. Parameters and result types always have the form `name: type`. Functions are declared at the top level and in classes. A `def` inside a function is error E0100 ("`def` cannot be declared inside a function"): use a lambda in a variable.

```sharp
mod app;

def add(a: int, b: int) : int { return a + b; }
def twice(x: int) : int = x * 2;               // expression body with a result type
def thrice(x: int) := x * 3;                   // result type worked out
def greet(name: string, greeting: string = "hello", end: char = '!') : string {
    return greeting + ", " + name + end;
}
def show(v: int) : string { return "int " + v; }
def show(v: double) : string { return "double " + v; }
def show(v: string) : string { return "string " + v; }
def total(first: long, rest: long...) : long {
    sum := first;
    for(i := 0; i < sizeof(rest); i++) { sum += rest[i]; }
    return sum;
}
def log(msg: string) { println("log: " + msg); }          // no result type: returns nothing
def early(n: int) : string {
    if(n < 0) { return "neg"; }
    return "ok";
}
def apply_to(n: int, f: (int)(int)) : int { return f(n); }
def fact(n: long) : long {
    if(n <= 1) { return 1; }
    return n * fact(n - 1);
}
def swap_pair(a: int, b: int) : int[] { return new int[] { b, a }; }

def main() {
    println(add(2, 3));
    println(twice(4) + thrice(4));
    println(greet("ann"));
    println(greet("ann", "hi"));
    println(greet("ann", end: '?'));                     // skip a default by naming the next
    println(greet(end: '.', greeting: "yo", name: "bo"));  // named arguments in any order
    println(show(1) + ", " + show(1.5) + ", " + show("x"));
    println(total(1));
    println(total(1, 2, 3, 4));
    log("x");
    println(early(-1));
    println(apply_to(5, { x -> x * x }));
    println(apply_to(5) { it + 1 });                     // a trailing block is the last argument
    sq := { x: int -> x * x };
    println(sq(7));
    adder := { a: int, b: int -> return a + b; };
    println(adder(1, 2));
    println(fact(15));
    println(swap_pair(1, 2)[0]);
    counter := 0;
    inc := { -> counter++; };
    inc(); inc();
    println(counter);
    f : (int)(int) = { x -> x + 100 };
    println(f(1));
    g : ()() = { -> println("called g"); };
    g();
}
```

```
5
20
hello, ann!
hi, ann!
hello, ann?
yo, bo.
int 1, double 1.5, string x
1
10
log: x
neg
25
6
49
3
1307674368000
2
2
101
called g
```

Rules:

- Result forms: `: T { ... }`, `: T = expr;` (one expression), `:= expr;` (the type is worked out), or no result. `def f() = expr;` without a type is a syntax error. A body ALWAYS needs braces for `def` (the one-statement shortcut is for `if`, loops and constructors).
- Default values (`greeting: string = "hello"`): an expression computed on every call that leaves the parameter out. A named argument is written `name: value`; arguments may be given by position first and then by name, or all by name in any order.
- Overloads: the same name with different parameter types; the call picks by argument types (`show(1)` vs `show(1.5)` above).
- Varargs: the LAST parameter written `rest: long...` takes any number of values and is an array (`long[]`) inside the function (`sizeof(rest)`).
- Not like Java/Kotlin: arrays have no members (`sizeof(a)` is the length, not `a.size()` / `a.length`), and a function with a result type must return on every path: a path without a `return` is error E0605. A `nothing()` call has no value: `c := nothing();` is E0406. Wrong argument types or count is E0501 ("no `two` takes (int)").

```sharp
mod app;

def two() : int { return 2; }
def nothing() { }
def maybe(flag: bool) : int {
    if(flag) { return 1; }
}

def main() {
    c := nothing();
    d : int = two(1);
}
```

```
error[E0605]: not every path through `maybe` returns a value
error[E0406]: this expression has no value
error[E0501]: no `two` takes (int)
```

Lambdas (anonymous functions):

| Form | Meaning |
|---|---|
| `{ x -> x * x }` | one parameter, the value of the expression is the result |
| `{ x: int -> x * x }`, `{ a: int, b: int -> return a + b; }` | parameter types written; a `return` inside is allowed |
| `{ -> statement; }` | no parameters (`{ println("x"); }` without the arrow is an ARRAY literal, not a lambda) |
| `f(a) { it.size() }` | a block right after a call (on the same line) is the LAST argument; one parameter is called `it` |
| `(int)(int)` | the TYPE of a function from `int` to `int`; `(a, b)(r)` takes two; `()()` takes and gives nothing; `(T)(bool)` is a predicate |

A lambda sees and may change the variables around it (`counter++` above changes the outer `counter`), and keeps them alive after the function that made it returns.

### 2.10 Null safety

A type cannot hold null unless it is written with `?`: `string`, `person`, `int[]`, `list<int>` never hold null; `string?`, `person?` may. `null` given to a non-null type, or a possibly null value used as a non-null one, is a compile error. There is no `nil`, `None` or `Optional`.

| Written | Meaning |
|---|---|
| `T?` | the type, or null |
| `x?.name` | `x.name`, or null when `x` is null; chains: `p?.boss?.name` |
| `x ?: y` | `x` when it is not null, else `y` |
| `x!!` | `x` as a non-null value; throws `nullptr_exception` when it is null (`p!!.name` is also fine) |
| `x == null`, `x != null` | tests |
| `with(x) as v { ... } else { ... }` | the block runs when `x` is not null, with `v` the non-null value; `else` runs when it is null |

```sharp
mod app;

class person {
    name : string;
    boss : person? = null;
    person(name: string) { self->name = name; }
    def shout() : string { return name.to_upper(); }
}

def find(names: list<string>, wanted: string) : person? {
    foreach(n in names) {
        if(n == wanted) { return new person(n); }
    }
    return null;
}

def need(text: string?) : string {
    if(text == null) { throw new illegal_argument_exception("no text"); }
    return text!!;
}

def main() {
    names := new list<string>();
    names.add("ann");
    p := find(names, "ann");
    q := find(names, "zed");
    println(p?.name);                        // ann
    println(q?.name);                        // null
    println(q?.name ?: "nobody");            // ?: gives the right side when the left is null
    println(p!!.name);                       // !! says "not null here"; throws if it is
    if(q == null) { println("q is null"); }
    with(p) as who {                         // who is p, known not to be null
        println("with: " + who.name);
    } else {
        println("none");
    }
    println(p?.boss?.name ?: "no boss");     // chains
    println(p?.boss?.shout());
    try {
        println(q!!.name);
    } catch(e: nullptr_exception) {
        println("!! on null threw");
    }
    println(need("hi"));
    n : string? = null;
    println(n == null);
}
```

```
ann
null
nobody
ann
q is null
with: ann
no boss
null
!! on null threw
hi
true
```

Not like Kotlin/Swift/TypeScript:

- NO smart cast. After `if(p != null)` the variable is still `person?`; using `p.name` is error E0722 ("`p` may be null"). Write `p!!.name`, `p?.name`, or use `with(p) as x { ... }`, or declare it non-null with `p := lookup()!!;`.
- `?:` cannot be followed by `throw` (`throw` is a statement): test with `if(x == null) { throw ...; }` then use `x!!`.
- `?.` can only continue with a member that is an OBJECT. `name?.size()` (a `long`) is E0725, and `p?.age` for a plain number field warns W1027: write `name != null ? name!!.size() : 0`, or use `with`.
- `println` of a `string?` that is null prints `null`; `println` of a `long?` does not compile: use `?:`.

```sharp
mod app;

class person {
    name : string = "x";
}
def lookup() : person? { return null; }

def main() {
    p := lookup();
    if(p != null) { println(p.name); }       // no smart cast
    s : string = null;
    q : person = lookup();
}
```

```
error[E0722]: `p` may be null: `.name` cannot be used on it directly
  = help: `p?.name` gives null when `p` is null
  = help: `p!!.name` says it is certainly not null (the program throws when it is)
error[E0720]: `null` cannot be used for the value of `s`: `string` can never be null
  = help: declare it as `string?`
error[E0721]: this value may be null, but the value of `q` is `person`, which cannot hold null
  = help: when it is certainly not null here, say so: `lookup()!!`
```

(After the first E0722 on a variable the compiler does not report the later uses of it again.)

### 2.11 Enums and tuples

An `enum` is a list of named values. Values are used as `color.green`, print as their name, compare with `==` / `!=`, and have `.name`, `.ordinal` (the position, or the explicit number given with `=`). Every enum has `values()` (an array of all its values in order) and `from_name(text)` (the value, or null). An enum may be declared inside a class. An enum value is an object: there is no `<` on it, and it is not an `int`.

```sharp
mod app;

enum color { red, green, blue }
enum level { low = 10, mid = 20, high = 30 }

class light {
    enum state { on, off }                 // an enum can be declared inside a class
    current : state = state.off;
}

def name_of(c: color) : string {
    when(c) {
        color.red -> { return "R"; }
        color.green -> { return "G"; }
        else -> { return "other"; }
    }
}

def main() {
    c := color.green;
    println(c);                            // green: an enum value prints its name
    println(c.name);
    println(c.ordinal);                    // its position (declaration order)
    println(c == color.green);
    println(c != color.red);
    println(name_of(c));
    println(level.mid.ordinal);            // explicit values are the ordinals
    foreach(v in color.values()) { print(v.to_string() + " "); }
    println("");
    println(sizeof(color.values()));
    f := color.from_name("blue");          // color? : null when there is no such name
    println(f!!.ordinal);
    println(color.from_name("pink") == null);
    l := new light();
    println(l.current);
    l.current = light.state.on;
    println(l.current);
}
```

```
green
green
1
true
true
G
20
red green blue 
3
2
true
off
on
```

`color.red < color.blue` is error E0511 ("`color` has no `operator<`"); compare `color.red.ordinal < color.blue.ordinal`. Do not rely on the first ordinal being 0 when no value is written; rely on declaration order.

Tuples: Sharp has no tuple syntax. `pair<A,B>` (`first`, `second`), `triplet<A,B,C>`, `quad<A,B,C,D>` and `quint<A,B,C,D,E>` (fields `first` ... `fifth`) are ordinary classes of `std`, made with `new`, whose fields can be read and assigned. A dictionary literal makes `pair`s (that is what `foreach(e in d)` gives).

```sharp
mod app;

def minmax(items: list<int>) : pair<int, int> {
    lo := items.at(0);
    hi := items.at(0);
    foreach(v in items) {
        if(v < lo) { lo = v; }
        if(v > hi) { hi = v; }
    }
    return new pair<int, int>(lo, hi);
}

def main() {
    items := new list<int>();
    items.add(5); items.add(2); items.add(9);
    mm := minmax(items);
    println("" + mm.first + ".." + mm.second);
    t := new triplet<string, int, bool>("a", 1, true);
    println("" + t.first + t.second + t.third);
    p := new pair<string, double>("pi", 3.14);
    println(p.first + "=" + p.second);
    p.second = 3.0;                        // the fields can be assigned
    println(p.second);
}
```

```
2..9
a1true
pi=3.14
3
```

### 2.12 Exceptions

`throw new exception("message");` throws an object; `try { } catch(e: kind) { } catch(e: other) { } finally { }` handles it. Catch clauses are tried top to bottom and a clause catches the class and every class based on it, so put the narrow classes first. `finally` runs however the block is left (end, exception, `return`, `break`). `try` is a statement. `catch(e: T)` always names the variable and the type. `throw` is also a statement, not an expression.

Reading an exception: `e.get_message()` (the message field is private: `e.message` is E0700), `e.stack_trace` (a `string?`). `println(e)` prints the message. Make your own by basing a class on `exception` (or a more specific one) and passing the message with `-> base(message)`.

```sharp
mod app;

class parse_error base exception {
    line : int = 0;
    public parse_error(message: string, line: int) -> base(message) {
        self->line = line;
    }
}

def risky(n: int) : int {
    if(n == 1) { throw new illegal_argument_exception("one is not allowed"); }
    if(n == 2) { throw new parse_error("bad token", 12); }
    if(n == 3) { throw new exception("plain"); }
    return n * 10;
}

def try_it(n: int) : string {
    try {
        return "ok " + risky(n);
    } catch(e: parse_error) {
        return "parse error at line " + e.line + ": " + e.get_message();
    } catch(e: illegal_argument_exception) {
        return "argument: " + e.get_message();
    } catch(e: exception) {
        return "other: " + e.get_message();
    } finally {
        println("done " + n);
    }
}

def main() {
    println(try_it(0));
    println(try_it(1));
    println(try_it(2));
    println(try_it(3));
    try {
        arr := new int[2];
        arr[5] = 1;
    } catch(e: out_of_bounds_exception) {
        println("bounds: " + e.get_message());
    }
    try {
        zero := 0;
        println(10 / zero);
    } catch(e: invalid_operation_exception) {
        println("div: " + e.get_message());
    }
    try {
        println("abc".to_int());
    } catch(e: exception) {
        println("parse: " + e.get_message());
    }
    try {
        try {
            throw new illegal_state_exception("inner");
        } catch(e: illegal_state_exception) {
            println("inner caught");
            throw new exception("outer from " + e.get_message());
        }
    } catch(e: exception) {
        println(e.get_message());
    }
    try {
        try { throw new exception("boom"); } finally { println("cleanup"); }
    } catch(e: exception) { println("got " + e.get_message()); }
    println(new exception("msg"));
    try { throw new exception("with trace"); } catch(e: exception) { println(e.stack_trace != null); }
}
```

```
done 0
ok 0
done 1
argument: one is not allowed
done 2
parse error at line 12: bad token
done 3
other: plain
bounds: Access to Object at: 5 size is 2
div: division by zero
parse: "abc" is not a valid integer: unexpected character 'a' at position 0
inner caught
outer from inner
cleanup
got boom
msg
true
```

The classes in `std` (all are `exception`s; `throwable` is their root; everything is thrown with `new`):

| Class | Based on | Thrown / meant for |
|---|---|---|
| `exception` | `throwable` | general base class |
| `illegal_argument_exception` | `exception` | a bad argument |
| `illegal_state_exception` | `exception` | an object in the wrong state |
| `class_cast_exception` | `illegal_state_exception` | a failed `as` |
| `out_of_bounds_exception` | `exception` | array index, string position, list index |
| `invalid_operation_exception` | `exception` | whole division / remainder by zero, an operation that cannot be done |
| `nullptr_exception` | `exception` | `!!` on null, reading through a null |
| `io_exception` | `exception` | files, sockets |
| `runtime_exception`, `out_of_memory_exception`, `stack_overflow_exception`, `incompatible_class_exception`, `thread_stack_exception` | `exception` | runtime failures |
| `number_format_exception`, `parse_exception` | `illegal_argument_exception` | text that is not a number / not in the expected format |
| `arithmetic_exception` | `exception` | (bases `division_by_zero_exception`, `overflow_exception`) |
| `no_such_element_exception`, `concurrent_modification_exception`, `interrupted_exception`, `timeout_exception` | `exception` | collections, threads, waiting |
| `error` | `exception` | a serious fault; bases `assertion_error`, `not_implemented_error`, `unsatisfied_link_error`, `object_import_error` |

Helpers: `assert(cond, "message")` throws `assertion_error`; `todo("later")` throws `not_implemented_error`; `exit(n)` ends the program (not an exception). `catch(e: exception)` also catches an `error`, since `error` is an `exception`.

```sharp
mod app;

def main() {
    try { println("abc".to_int()); } catch(e: number_format_exception) { println("number_format_exception"); }
    try { assert(1 > 2, "math is broken"); } catch(e: assertion_error) { println("assertion_error: " + e.get_message()); }
    try { new list<int>().at(3); } catch(e: out_of_bounds_exception) { println("list at: out_of_bounds_exception"); }
    try { todo("later"); } catch(e: not_implemented_error) { println("todo"); }
    try { throw new error("fatal"); } catch(e: exception) { println("error is an exception"); }
}
```

```
number_format_exception
assertion_error: math is broken
list at: out_of_bounds_exception
todo
error is an exception
```

An exception nobody catches ends the program with exit code 1 after printing:

```sharp
mod app;

def boom() { throw new illegal_state_exception("it broke"); }

def main() {
    println("start");
    boom();
    println("never");
}
```

```
start
Unhandled exception on thread Main (most recent call last):
	Source "/home/braxton_nunnally/sharp_work/stdlib/platform/kernel/start/platform.sharp", line 138, in platform.kernel#platform.srt_init()
	Source "/tmp/chk_5luR8W/prog.sharp", line 6, in app#main()
	Source "/tmp/chk_5luR8W/prog.sharp", line 3, in app#boom()

illegal_state_exception: it broke
```

(The source paths are those of the machine the example ran on.)

### 2.13 Type tests: `is` and `as`

`x is T` is a `bool`: true when the object is a `T` (the class, a class based on it, or an interface it implements); it is false for null. `x as T` is a CHECKED cast: it gives the same object viewed as `T` and throws `class_cast_exception` when it is not one.

```sharp
mod app;

interface speaker { def speak() : string; }
class animal { name : string = "?"; }
class dog base animal : speaker {
    override def speak() : string { return "woof"; }
    def fetch() : string { return "fetching"; }
}
class cat base animal { }

def describe(a: animal) : string {
    if(a is dog) { return "a dog"; }
    if(a is cat) { return "a cat"; }
    return "an animal";
}

def kind<T>(v: T) : string {
    if(v is string) { return "string"; }
    if(v is dog) { return "dog"; }
    return "other";
}

def main() {
    a : animal = new dog();
    println(describe(a));
    println(describe(new cat()));
    println(a is speaker);
    println(a is cat);
    d := a as dog;                       // a checked cast: the object itself
    println(d.fetch());
    println((a as dog).fetch());
    s := a as speaker;
    println(s.speak());
    try {
        c := a as cat;
        println("not reached");
    } catch(e: class_cast_exception) {
        println("bad cast: " + e.get_message());
    }
    n : animal? = null;
    println(n is dog);                   // null is nothing
    o : object = "text";
    println(o is string);
    println(o is animal);
    println(kind("a") + " " + kind(new dog()) + " " + kind(new cat()));
    items := new list<object>();
    items.add("s"); items.add(new dog()); items.add(new int_ref(4));
    foreach(item in items) {
        when {
            item is string -> println("string");
            item is dog -> println("dog");
            item is int_ref -> println("int_ref");
            else -> println("?");
        }
    }
}
```

```
a dog
a cat
true
false
fetching
fetching
woof
bad cast: invalid cast from: app#dog to: app#cat
false
true
false
string dog other
string
dog
int_ref
```

Not like Kotlin/TypeScript:

- NO smart cast: after `if(a is dog)` the variable is still an `animal`, and `a.fetch()` is error E0402 ("`animal` has no member named `fetch`"). Write `(a as dog).fetch()` or keep the cast in a variable.
- There is no safe cast: `a as dog?` still throws when it is not a dog. Test with `is` first.
- On numbers, `as` is a numeric conversion (2.4), not a type test; `is` works on objects (use `int_ref` for a boxed number).
- A cast to the type the value already has does nothing and warns W1003.

```sharp
mod app;

class animal { }
class dog base animal { def fetch() : string { return "fetching"; } }

def main() {
    a : animal = new dog();
    if(a is dog) {
        println(a.fetch());
    }
}
```

```
error[E0402]: `animal` has no member named `fetch`
```

### 2.14 Reserved words

These words can never be used as the name of a variable, parameter, function, field or class (the compiler says "`word` cannot be used as a name"):

```
mod import class interface enum mutate alias obfuscate component single factory inject
def operator init get set
public private protected static local const ext stable native excuse override localized inline
if else while do for foreach when try catch finally throw return break continue goto lock asm
new self base null nil true false sizeof as is in
object bool double char short int long uchar ushort uint ulong byte
```

Notes:

- `byte` is another spelling of `uchar`. `goto` and `asm` are reserved but `goto` has no statement. `nil` is only a result-type word.
- `get` and `set` are reserved, so a function named `get` or `set` is an error (use `get_value`, `put`, `set_value`). `local` is reserved too (do not name a variable `local`).
- NOT reserved, and fine as names: `var`, `val`, `final`, `void`, `float`, `string`, `list`, `it`, `test`, `tests`, `with`, `apply`, `from`, `to`, `type`, `value`, `data`, `count`. (`string`, `list`, `int_ref` are library classes; naming a variable `string` hides the class in that function, so avoid it.) `it` is the implicit lambda parameter; `with` and `apply` are built-in block forms; `test` / `tests` start a test declaration only in front of a string.
- Words that are habits of other languages (`and`, `or`, `not`, `instanceof`, `extends`, `implements`, `fn`, `function`, `===`) are not keywords; the compiler reports them with the Sharp spelling.

### 2.15 Pitfalls checklist (this section)

- Declare with `x := v;` or `x : T = v;`. No `var`, `val`, `let`, `final`, no `T x = v;`.
- Arrays have `sizeof(a)`, not `.size()` / `.length`. Strings have `.size()` and `.length()`.
- `int / int` is whole; `7 / 2` is 3. `d : double = 7 / 2` is still 3. Whole division by zero throws `invalid_operation_exception`.
- `**` is a `double` and `-2 ** 2` is 4. `7.5 % 2` is 1.
- Integers wrap with no error; an `int` expression is cut to 32 bits only where it is stored. Use `long`.
- `x as T` between numbers truncates and wraps; there is no `float`; no literal suffixes; no `0b`.
- `println(c)` of a `char` prints a number; use `"$c"` or `"" + c`. `s[i]` is a `char_ref`, `s.at(i)` is a `char`.
- Text on the left of `+` takes numbers; a number on the left of text is an error. `<` on text is an error: `compare_to`.
- `"$name.size()"` takes only `name`; use `"${name.size()}"`.
- `string_builder.append(int)` appends a character, not digits.
- Plain numbers have no members (`n.to_string()` is an error); `_ref` boxes are objects and are shared.
- A `?` number (`long?`) works only with `==`, `?:`, `!!` and `with`; `?.` cannot give a plain number.
- No smart casts for null tests or `is` tests; no safe cast; `?: throw` does not exist.
- `when` is a statement with no fall through, no `is` or range clauses, no value.
- `foreach` for items, C `for` for counting; no `0..10`; ranges are `new range(a, b)` from `std.util` with the end included.
- `catch(e: T)` needs the name; read the text with `e.get_message()`.
- Inheritance is `class b base a`, an interface is `class b : i`; constructors call the base with `-> base(args)`.
- Names of other modules need `import ( module )`; `std.math` for `abs`, `sqrt`, `min`, `max`, `pow`; `std.util` for `range`.

## 3. Classes, interfaces, generics and closures

This section covers how Sharp programs are structured: classes (fields, constructors, `self`, properties, `const`, `excuse`, static members), inheritance with `base` and the one unusual rule about which functions can be overridden, interfaces, data classes (`@data`), generic classes and functions with constraints, function types, lambdas and closures (including trailing blocks and `it`), operator overloading, the access words `public` / `private` / `protected`, modules and imports, and annotations with the generators that read them. Dependency injection (`inject`, `component`) is only pointed at. Every program below was compiled and run with the current compiler; the output shown is the real output. Sharp looks like Kotlin and C# but several rules differ in ways that matter; each place has a "Not like" note.

### 3.1 Classes and fields

A class is `class name { members }`. A field is `name : type = value;` or `name := value;` (the type is worked out from the value). `public` is the default for everything. Objects are made with `new name(args)`; the word `new` is optional (`name(args)` does the same).

```sharp
mod app;

class point {
    x : long = 0;
    y : long = 0;
    label : string = "p";
    next : point?;                  // may be null; starts as null
    scores : long[]?;               // an array that may be null

    point() { }
    point(both: long) { x = both; y = both; }
    point(x: long, y: long) {
        self->x = x;                // self-> tells the field from the parameter
        self->y = y;
    }

    def sum() : long { return x + y; }
    def moved(dx: long) : point {
        x += dx;
        return self;                // the same object, so calls can be chained
    }
}

def main() {
    a := new point(1, 2);
    b := point(3);                  // `new` is optional
    c := new point();
    println("${a.sum()} ${b.sum()} ${c.sum()}");
    println(a.moved(10).moved(100).x);
    d := a;                         // d and a are the same object
    d.x = 0;
    println(a.x);
    println(a == d);
    println(a == new point(0, 2));  // equal fields, different object
    println(c.next == null);
    println(c.label);
}
```

```
3 6 0
111
0
true
false
true
p
```

Rules a model must know:

| Rule | Detail |
|---|---|
| Variables hold references | `d := a;` makes `d` and `a` one object. `==` on two objects of a class with no `operator==` is "same object", never "same fields". A copy needs a constructor or `@data` `copy()` (3.9). |
| Method call on the object | inside a class, a field or function of the same class is used by its plain name (`x`, `sum()`). |
| `self` | the object the function was called on. `self->x` and `self.x` both work (3.3). There is no `this`. |
| Order of members | free: a function may use a field declared below it. |
| Declaration forms | `name : type;`, `name : type = value;`, `name := value;` (type inferred). There is no `var`/`val`/`let`. |

#### Starting values of fields without a value

A field written without `= value` starts at the zero of its type. A field whose type cannot be null (an object, an array, a `list<...>`) must be given a value or the compiler refuses the class.

```sharp
mod app;

class d {
    n : long;
    f : double;
    b : bool;
    s : string;
    c : char;
    m : long?;
    o : d?;
}

def main() {
    x := new d();
    println("${x.n} ${x.f} ${x.b} [${x.s}] ${x.m} ${x.o}");
    println(x.c == 0);
}
```

```
0 0 false [] null null
true
```

A number is `0`, a `bool` is `false`, a `string` is the empty string, a `char` is 0, and anything declared with `?` is `null`. An object, array or list field that cannot be null and has no value is an error:

```sharp
mod app;

class d {
    arr : long[];
    l : list<string>;
}

def main() { }
```

```
error[E0727]: the field `arr` of `d` is not given a value
error[E0727]: the field `l` of `d` is not given a value
```

The compiler accepts any of these as "given a value": a value where it is declared (`l : list<string> = new list<string>();`), an assignment in an `init { }` block, an assignment on every path through every constructor, or the word `excuse` (3.5). Or make it nullable: `l : list<string>?;`.

Not like Java/Kotlin: there is no `lateinit`; `excuse name : type;` is the equivalent. Not like Kotlin: a class body has no primary-constructor syntax; constructors are written inside the class with the class's name.

### 3.2 Constructors

A constructor is the class's own name followed by a parameter list and a body; it has no return type. Several constructors may exist (overloaded by their parameters). The constructor chosen is the one that fits the arguments.

#### Default values for parameters

A constructor whose parameters ALL have defaults is also the constructor for `new x()`. The default values of the fields are still applied by every constructor.

#### Calling the base constructor: `-> base(...)`

```sharp
mod app;

class counter {
    n : long = 5;
    counter(start: long = 10) { n = start; }
}

class animal {
    name : string = "none";
    animal(called: string = "animal") { name = called; }
}
class dog base animal {
    dog() { }                        // no -> base(...): the base constructor with defaults runs
}
class cat base animal {
    cat(called: string) -> base(called) { }
}

def main() {
    println(new counter().n);
    println(new counter(3).n);
    println(new dog().name);
    println(new cat("tom").name);
}
```

```
10
3
animal
tom
```

The call to the base constructor is written after the parameter list as `-> base(args)`, before the body. Its arguments may be any expression of the constructor's parameters (`-> base(4)`, `-> base(side, side)`).

**Pitfall: a missing `-> base(...)` is not an error when the base class has only constructors with parameters.** The base constructor is then simply not run (its field initial values still are):

```sharp
mod app;

class animal {
    name : string = "none";
    animal(name: string) { self->name = name; println("animal(name) ran"); }
}
class dog base animal {
    dog() { println("dog()"); }
}
class cat base animal {
    cat() -> base("tom") { println("cat()"); }
}

def main() {
    d := new dog();
    println(d.name);
    c := new cat();
    println(c.name);
}
```

```
dog()
none
animal(name) ran
cat()
tom
```

Always write `-> base(...)` when the base class has a constructor with parameters.

Not like Java/Kotlin/C#: one constructor cannot call another constructor of the same class. `p(a: long) -> self(a, a) { }` is a syntax error (E0102). Share code with a function, or give the parameters defaults.

#### Order of initialization, `init` blocks

For a new object the order is: field initial values, `init { }` blocks (top to bottom, wherever they are written), then the constructor body; for a class with a base class, the whole sequence of the base class runs first. `static init { }` runs once for the class before `main`.

```sharp
mod app;

class base_thing {
    name : string = "";
    private hidden : long = 2;
    protected shared : long = 3;
    const id : long = 7;
    excuse owner : string;
    init { name = "set in init"; println("base init"); }
    base_thing() { println("base ctor"); }
    def show() : long { return hidden; }
}

class derived base base_thing {
    init { println("derived init"); }
    derived() { println("derived ctor"); }
    def peek() : long { return shared; }
}

def main() {
    d := new derived();
    println(d.name);
    println(d.peek());
    println(d.show());
    d.owner = "ann";
    println(d.owner);
}
```

```
base init
base ctor
derived init
derived ctor
set in init
3
2
ann
```

A class with no constructor at all gets one with no parameters. **Pitfall: `new c()` with no arguments is accepted even when every constructor you wrote has parameters.** The compiler adds an empty one; none of your constructor code runs (field initial values and `init` blocks still do), so a field such a constructor would have set keeps its initial value (or is refused with `E0727` when it cannot be null):

```sharp
mod app;
class a { x : long = 1; a(p: long) { x = 50; println("ctor ran"); } }
def main() { z := new a(); println(z.x); y := a(); println(y.x); }
```

```
1
1
```

#### `init(x: type)`: a class that a plain value converts to

`init(c: long) { ... }` (with a parameter) is not an init block. It lets a variable of the class be declared with a value of that type:

```sharp
mod app;

class money {
    cents : long = 0;
    init(c: long) { cents = c; }           // lets a value of this class be written as a number
    money() { }
    def show() : string { return "cents " + cents; }
}

def main() {
    m : money = 250;
    println(m.show());
}
```

```
cents 250
```

#### Private constructors

`private` in front of a constructor keeps `new` for the class itself (factory functions, singletons):

```sharp
mod app;

class secretive {
    private secretive() { }
    static def make() : secretive { return new secretive(); }
}

def main() {
    s := secretive.make();
    t := new secretive();
}
```

```
error[E0700]: the constructor `secretive()` is private to `secretive`
```

### 3.3 `self`, `self` as a result type, and `with` / `apply`

`self` is the object the function runs on. Use `self->field` (or `self.field`) when a parameter has the same name as a field. A function declared with the result type `: self` returns the object it was called on, so calls chain:

```sharp
mod app;

class builder {
    parts := new list<string>();
    def add(p: string) : self { parts.add(p); return self; }
}

def main() {
    b := new builder();
    b.add("a").add("b").add("c");
    println(b.parts);
}
```

```
[a, b, c]
```

`apply(object) { ... }` runs a block inside the object (names are looked up in the object first) and gives the object back. `with(value) as name { ... } else { ... }` runs the first block when the value is not null:

```sharp
mod app;

class thing { n : long = 1; }

def main() {
    t := apply(new thing()) { n = 5; };
    println(t.n);
    with(t) as x { println(x.n); }
}
```

```
5
5
```

The value of a `with` or an `apply` is ALWAYS the value in its parentheses: the blocks do not produce a value (this is not Kotlin's `let` or Rust's `if let`). The blocks are ordinary blocks of the function, so `return` leaves the function and `break` / `continue` act on the loop around. To change what a `with` gives, change the value itself through its name:

```sharp
mod app;

class thing { n : long = 1; }

def find() : thing? { return new thing(); }

def main() {
    kept := with(find()) as x { x.n = 9; };          // the object is changed: kept is that object
    println(kept!!.n);
    box := with(new long_ref(1)) as n { n = 7; };    // a number box: 7 goes into the box
    println(box);
}
```

```
9
7
```

Giving the name ANOTHER value is error E0623, because the new value would be lost: `x = new thing();`, and `n = 7;` / `n++` when the value is a plain number (a copy; use its box, `long` -> `long_ref`) or a string. For a different result, set a variable declared before the `with`.

### 3.4 Properties: `get` and `set`

A field may be followed by a `get { }` block, a `set name -> { }` block, or both. The getter runs every time the field is read (inside the class too), the setter every time it is assigned, with the new value in the name after `set`. Inside the blocks the field's own name reaches the stored value directly (that is how a setter stores). `+=` and `++` on a property run the getter once and the setter once.

```sharp
mod app;

class thermometer {
    celsius : double = 20;

    // a getter: runs every time the field is read
    fahrenheit : double = 0;
        get { return celsius * 9 / 5 + 32; }

    // a setter: runs every time the field is assigned; `v` is the new value
    percent : long = 0;
        set v -> {
            if(v < 0) { percent = 0; }
            else if(v > 100) { percent = 100; }
            else { percent = v; }
        }

    // a getter and a private setter: only the class itself may assign
    label : string = "t";
        get { return "[" + label + "]"; }
        private set text -> { label = text; }

    def rename(text: string) { label = text; }
}

def main() {
    t := new thermometer();
    println(t.fahrenheit);
    t.celsius = 100;
    println(t.fahrenheit);
    t.percent = 250;
    println(t.percent);
    t.percent = 0 - 5;
    println(t.percent);
    t.percent += 30;
    println(t.percent);
    t.rename("kitchen");
    println(t.label);
}
```

```
68
212
100
0
30
[kitchen]
```

Rules and refusals:

| Rule | Detail |
|---|---|
| `private set` | only the class itself may assign; from outside: `E0700` "the setter of `label` is private to `t`". |
| A getter may not have its own access word | `private get { }` is `E0377` (it is the field's). |
| A `const` field cannot have a setter | `E0375`. |
| A getter alone does NOT make a field read-only | `x.ro = 4` from outside is accepted and stores 4; reads still go through the getter. A property with a getter and nothing else is "computed on read", not "read-only". To refuse assignment use `private set`. |

### 3.5 `const`, `excuse`, `private`, `protected`, `public`

| Word | Meaning |
|---|---|
| `const name : type = value;` | the variable keeps its value: assigning it again is `E0714` ("`id` is `const`: it cannot be given a new value"). A `const` field without a value may be assigned once in a constructor (`const id : long; ... self->id = id;`). An object a `const` holds can still change inside. |
| `excuse name : type;` | "the compiler need not check this has a value". Only for a class, interface, enum, function or array type that cannot be null and is written without a value: on a number, `string`, `object`, `T?`, a `const` or a variable with a value it is `E0733`. The field starts as null; reading it before it is set throws `nullptr_exception`. Use it for fields that something else always sets (injection, a framework). |
| `private` | only the class itself (a class below it, or a class nested inside it, does not count). |
| `protected` | the class itself, the classes above and below it, and ANY code in the same module. From another module only a class derived from it. |
| `public` | the default. |

```sharp
mod app;

class engine { power : long = 100; }

class car {
    excuse motor : engine;
    def start() : long { return motor.power; }
}

def main() {
    c := new car();
    try { println(c.start()); } catch(e: nullptr_exception) { println("motor was never set"); }
    c.motor = new engine();
    println(c.start());
}
```

```
motor was never set
100
```

These are all refused (one error each):

```sharp
mod app;

class base_thing {
    private hidden : long = 2;
    const id : long = 7;
}
class derived base base_thing {
    def bad() : long { return hidden; }
}

def main() {
    t := new base_thing();
    t.id = 8;
}
```

```
error[E0700]: `hidden` is private to `base_thing`
error[E0714]: `id` is `const`: it cannot be given a new value
```

Not like Java: `private` also shuts out subclasses (use `protected`). Not like Java/C#: `protected` is also open to every class of the same module. Error codes: `E0700` private, `E0701` protected.

### 3.6 Static members

`static` fields exist once for the class; `static` functions are called on the class and have no `self`. A static field is reached as `classname.field`; an instance function may read and write static fields by plain name. `static init { }` runs once, before `main`. Two classes with a static field of the same name do not share it.

```sharp
mod app;

class ticket {
    static next_number : long = 1;
    static issued : long = 0;
    number : long = 0;

    static init { println("static init runs once, before main"); }

    ticket() {
        number = next_number;
        next_number++;
        issued++;
    }

    static def upcoming() : long { return next_number; }
    static def reset() { next_number = 1; issued = 0; }
}

class registry {
    static instance : registry?;
    static def the_one() : registry {
        if(instance == null) { instance = new registry(); }
        return instance!!;
    }
}

def main() {
    a := new ticket();
    b := new ticket();
    println("${a.number} ${b.number} ${ticket.upcoming()} ${ticket.issued}");
    ticket.reset();
    println(ticket.next_number);
    println(registry.the_one() == registry.the_one());
}
```

```
static init runs once, before main
1 2 3 2
1
true
```

`static localized x : long = 0;` is a static with one value per thread. Using an instance field or `self` from static code is an error (`E0703`, `E0421`). Variables and functions written outside every class belong to the module (3.14).

### 3.7 Inheritance, `base`, and which functions can be overridden

`class dog base animal` makes `dog` inherit from `animal`. A class has at most one base class. Everything not `private` is inherited. `base->name()` runs the version of `name` from the class above. Every class without `base` inherits from the library's root class (which is where `to_string()` and `hash_code()` come from).

**The most important difference from Java, Kotlin and C#: only a function declared WITHOUT a body is chosen by the object's class when the program runs.** A function that has a body is never replaced at run time. There are no `virtual`, `abstract`, `open` or `final` keywords.

| What you write | What happens |
|---|---|
| `def speak() : string;` (no body) in a class or interface | the function is open to override. The class cannot be created with `new` while any such function has no body (`E0519`), and every class below must give one (`E0341`). |
| `override def speak() : string { ... }` in a class below | the version used for objects of that class, whatever the variable's declared type. Required: leaving `override` off is `E0344`. |
| `override` on a function whose base version HAS a body | `E0342` "marked `override` but there is nothing for it to override" ("only a function declared WITHOUT a body can be overridden"). |
| a function with the same name and parameters as a base function that has a body, without `override` | it only HIDES the base one: a call through a variable of the base type still runs the base function. Warning `W1041` when it has parameters. |
| `override def` of an already overridden function in a class further down | allowed; it replaces the one above for objects of the lower class, and may call `base->name()`. |

```sharp
mod app;

class animal {
    def speak() : string;                          // no body: every class below must give one
    def describe() : string { return "it says " + speak(); }
}

class dog base animal {
    override def speak() : string { return "woof"; }
}

class loud_dog base dog {
    override def speak() : string { return base->speak() + "!!"; }     // base-> runs the version above
}

class quiet_dog base dog {
    def speak() : string { return "hush"; }        // no `override`: dog.speak has a body, so this only HIDES it
}

def main() {
    a : animal = new dog();
    println(a.describe());
    b : animal = new loud_dog();
    println(b.describe());
    c : animal = new quiet_dog();
    println(c.describe());                          // still woof
    d : dog = new quiet_dog();
    println(d.speak());                             // still woof
    q : quiet_dog = new quiet_dog();
    println(q.speak());                             // hush: the declared type is quiet_dog
}
```

```
it says woof
it says woof!!
it says woof
woof
hush
```

The compiler's messages for the usual mistakes (each is a real error):

```sharp
mod app;
class animal {
    def speak() : string { return "..."; }       // has a body
}
class cat base animal {
    override def speak() : string { return "meow"; }
}
def main() { }
```

```
error[E0342]: `speak()` is marked `override` but there is nothing for it to override
   = note: only a function declared WITHOUT a body can be overridden
   = help: to choose by the object's class when the program runs, declare it without a body above (`def speak(...);`) and give each class below its own `override def speak`
```

```sharp
mod app;
class animal {
    def speak() : string;
}
class mute base animal { }
def main() {
    m := new mute();
}
```

```
error[E0341]: `mute` does not define `speak`, which class `animal` requires
error[E0519]: an object of `mute` cannot be made: its function `speak` has no body (declared in `animal`)
```

```sharp
mod app;
class animal {
    def speak() : string;
}
class dog base animal {
    def speak() : string { return "woof"; }
}
def main() { }
```

```
error[E0344]: `speak` defines a function of `animal` but is not marked `override`
```

Constructors run from the base class down (3.2). A variable of the base type may hold any object of a class below it; `x is dog` tests, `x as dog` casts (and throws `class_cast_exception` when the object is not one):

```sharp
mod app;

class animal { name : string = "x"; }
class dog base animal { def bark() : string { return "woof"; } }
class cat base animal { }

def main() {
    a : animal = new dog();
    println(a is dog);
    println(a is cat);
    d := a as dog;
    println(d.bark());
    try {
        c := a as cat;
        println("no");
    } catch(e: class_cast_exception) {
        println("cast failed");
    }
    if(a is dog) { println("a is a dog"); }
}
```

```
true
false
woof
cast failed
a is a dog
```

`to_string()` is such an open function in the library's root class: to make `println(obj)`, `"$obj"` and `"text " + obj` show your own text, write `override def to_string() : string { ... }`. Without `override` the function only hides and the object prints as `null`:

```sharp
mod app;
class a { n : long = 3; def to_string() : string { return "a" + n; } }
class c { n : long = 3; override def to_string() : string { return "c" + n; } }
def main() {
    println(new a());
    println(new c());
    x := new c();
    println("c is $x and ${x.n}");
}
```

```
null
c3
c is c3 and 3
```

### 3.8 Interfaces

An interface lists functions without bodies. A class names its interfaces after `:` (after the `base` clause when there is one) and writes every function with `override`. An interface may extend another with `:`. A variable of an interface type holds any object whose class (or base class) implements it. `is` and `as` work with interfaces.

```sharp
mod app;

interface shape {
    def name() : string;
    def area() : double;
}

interface solid : shape {          // an interface extending an interface
    def volume() : double;
}

interface printable { def show() : string; }

class circle : shape {
    r : double = 1;
    circle(r: double) { self->r = r; }
    override def name() : string { return "circle"; }
    override def area() : double { return 3.0 * r * r; }
}

class cube : solid, printable {      // several interfaces
    s : double = 2;
    override def name() : string { return "cube"; }
    override def area() : double { return 6 * s * s; }
    override def volume() : double { return s * s * s; }
    override def show() : string { return "a cube"; }
}

class base_shape : shape {
    override def name() : string { return "shape"; }
    override def area() : double { return 0; }
}
class sq base base_shape : printable {        // base class first, then interfaces
    override def area() : double { return 4; }
    override def show() : string { return "square"; }
}

def describe(s: shape) : string { return s.name() + " " + s.area(); }

def main() {
    items : list<shape> = new list<shape>();
    items.add(new circle(2));
    items.add(new cube());
    items.add(new sq());
    foreach(s in items) { println(describe(s)); }
    o : object = new cube();
    println(o is solid);
    println(o is shape);
    println(o is circle);
    x := o as solid;
    println(x.volume());
    c := items.at(0) as circle;
    println(c.r);
}
```

```
circle 12
cube 24
shape 4
true
true
false
8
2
```

Interface rules, each a compile error:

| Mistake | Error |
|---|---|
| a class does not give a function the interface declares | `E0341` "`a` does not define `area`, which interface `shape` requires" |
| `def area()` in the class without `override` | `E0344` |
| the override has a different result type | `E0343` "`area` returns `long`, but the function it overrides returns `double`" |
| the override has different parameters | `E0342` |
| `new shape()` on an interface | `E0507` "an object of `shape` cannot be made" |
| a field (`n : long;`) in an interface | `E0379` "interface `z` cannot have the field `n`" |
| a function WITH a body in an interface | `E0379` "the function `f` of interface `z` cannot have a body" |

There are no default methods in interfaces. For shared behaviour put the code in a base class and have the class say `base shape_base : shape`, or call a helper function.

Interfaces may be generic (`interface source<T> { def next() : T; }`, 3.10).

### 3.9 Data classes: `@data`

`import ( std.data_class )` and put `@data` in front of a class: it gets `==` and `!=` by fields, `to_string()` (and so `println`), `hash_code()` (so it works as a key of a `hash_map` or an element of a set), and `copy()` (when the class can be made with no arguments). The compiler writes these functions while it builds the program.

```sharp
mod app;

import ( std.data_class )

@data
class point {
    x : long = 0;
    y : long = 0;
    point() { }
    point(x: long, y: long) { self->x = x; self->y = y; }
}

@data
class order {
    id : long = 0;
    items : list<string> = new list<string>();
    where : point = new point();
}

def main() {
    a := new point(1, 2);
    b := new point(1, 2);
    println(a == b);
    println(a != new point(3, 4));
    println(a);
    println(a.to_string());
    c := a.copy();
    c.x = 9;
    println("${a.x} ${c.x}");
    seen := new hash_map<point, string>();
    seen.put(a, "first");
    println(seen.at(b));
    o := new order();
    println(o);
}
```

```
true
true
point(x=1, y=2)
point(x=1, y=2)
1 9
first
order(id=0, items=[], where=point(x=0, y=0))
```

Notes: `static` fields are not part of the data; a field that holds another object is compared with that object's own `==` (a data class by fields, any other class by identity); `copy()` shares the objects inside (it is shallow). Every field of a `@data` class needs a written type (`x : long = 0;`, not `x := 0;`). A `stable` class cannot be `@data`. Without `@data` a class is compared by identity and printed as `null` (3.7) unless it writes its own `operator==` and `to_string`. `copy()` exists only for a class that has a constructor without parameters.

Not like Kotlin: there is no `data class` keyword and no primary constructor; the annotation does the work.

### 3.10 Generics

A class, interface or function may have type parameters in `< >`: `class box<T>`, `def first_of<T>(...)`. The type is filled in at use: `new box<long>(5)`, `box<string>("hi")`. Several parameters: `pair<A, B>`.

```sharp
mod app;

class box<T> {
    item : T;
    box(first: T) { item = first; }
    def take() : T { return item; }
    def put(next: T) { item = next; }
}

class pair<A, B> {
    left : A;
    right : B;
    pair(left: A, right: B) { self->left = left; self->right = right; }
    def swapped() : pair<B, A> { return new pair<B, A>(right, left); }
}

class animal { def sound() : string { return "..."; } }
class dog base animal { def sound() : string { return "woof"; } }

// a constraint: T must be animal or a class below it
class kennel<T base animal> {
    held : list<T> = new list<T>();
    def add(one: T) { held.add(one); }
    def first_sound() : string { return held.at(0).sound(); }
}

def first_of<T>(items: T[]) : T { return items[0]; }
def largest<T>(items: list<T>, score: (T)(double)) : T {
    best := items.at(0);
    foreach(item in items) { if(score(item) > score(best)) { best = item; } }
    return best;
}

def main() {
    b := new box<long>(5);
    b.put(b.take() + 1);
    println(b.take());
    s := box<string>("hi");              // `new` optional here too
    println(s.take());
    p := new pair<string, long>("a", 1);
    println(p.swapped().left);
    k := new kennel<dog>();
    k.add(new dog());
    println(k.first_sound());
    println(first_of(new long[] { 7, 8 }));          // type argument worked out
    println(first_of<string>(new string[] { "x" }));
    words := new list<string>();
    words.add("pear"); words.add("fig"); words.add("banana");
    println(largest<string>(words) { it.size() });  // a trailing block is the last argument
}
```

```
6
hi
1
woof
7
x
banana
```

Key rules:

| Rule | Detail |
|---|---|
| Constraint | `<T base animal>`: `T` must be that class or a class below it. The body may then call the class's functions on a `T`. Using an unfit type is `E0351` ("`string` cannot be the `T` of `kennel`: it is not a `animal`"). Not `where T : animal` and not `T extends animal`. |
| Several parameters | each may have its own constraint: `class m<K, V base shape>`. |
| Generic functions | `def name<T>(...)`: `T` may be given (`first_of<string>(...)`) or left out when the arguments tell it. Methods of a class (also static ones) may be generic too. |
| Generic functions in an open family | a generic function cannot be declared without a body and then overridden (`E0345`). |
| Classes without arguments | `box` alone, where `box<T>` is needed, is `E0354` ("which box?"). Too many arguments: `E0350`. |
| Type tests on a type parameter | `if(t is long) { ... } else if(t is string) { ... }` is decided when the program is compiled, separately for each type; the branches that do not apply are left out, so a branch may use what only its type can do. |
| Generic interface | `class counter : source<long>` fixes the type; `class words<U> : source<U>` keeps it open. |

```sharp
mod app;

class animal { }
class dog base animal { }
class kennel<T base animal> { held : list<T> = new list<T>(); }

def main() {
    a := new kennel<dog>();
    b := new kennel<string>();
    c := new kennel<long>();
}
```

```
error[E0351]: `string` cannot be the `T` of `kennel`: it is not a `animal`
error[E0351]: `long` cannot be the `T` of `kennel`: it is not a `animal`
```

```sharp
mod app;

interface source<T> { def next() : T; }

class counter : source<long> {
    n : long = 0;
    override def next() : long { n++; return n; }
}
class words : source<string> {
    override def next() : string { return "w"; }
}

def drain<T>(s: source<T>, times: long) : list<T> {
    out := new list<T>();
    for(i := 0; i < times; i++) { out.add(s.next()); }
    return out;
}

def main() {
    println(drain<long>(new counter(), 3));
    println(drain<string>(new words(), 2));
}
```

```
[1, 2, 3]
[w, w]
```

```sharp
mod app;

class probe<t> {
    item : t;
    probe(item: t) { self->item = item; }
    def kind() : string {
        if(t is long) { return "a long, doubled is " + (item * 2); }
        else if(t is string) { return "a string of " + item.size(); }
        else { return "something else"; }
    }
}

def main() {
    println(new probe<long>(4).kind());
    println(new probe<string>("abc").kind());
}
```

```
a long, doubled is 8
a string of 3
```

Note that type parameters are ordinary names: `T` or `t` both work. Nested closing brackets: `list<list<long>>` is read correctly.

### 3.11 Function types, lambdas and closures

A function type is written with the parameter types in parentheses, then the result type in parentheses: `(long)(long)` takes a `long` and gives a `long`; `(long, long)(long)` takes two; `(string)()` takes a string and gives nothing; `()()` takes nothing and gives nothing; `()(long)` takes nothing and gives a `long`. There is no arrow: the first parentheses are what goes in, the second what comes out (empty for nothing). Not like Kotlin's `(Int) -> Int`. A function type may be nullable: `()()?`.

A lambda is written in braces:

| Form | Meaning |
|---|---|
| `{ x -> x * 2 }` | one parameter; a single expression is the result |
| `{ a, b -> a * b }` | several parameters |
| `{ a: long, b: long -> a + b }` | parameter types written |
| `{ x -> return x - 1; }` | statements; the result needs `return` |
| `{ -> println("hi"); }` | no parameters; the arrow is written |
| `{ println("hi"); }` as a trailing block | no parameters, no arrow needed |
| `{ it * it }` as a trailing block | one parameter named `it` |

A block written directly after a call is its LAST argument: `apply(5) { it * it }` is `apply(5, { it * it })`, and `run { ... }` passes it to a function that takes only a block. `it` exists ONLY in a trailing block; in `apply(5, { it + 1 })` it is `E0809` ("`it` means nothing here"). A block with more than one statement needs `return` for a result (`E0605` "not every path through this lambda returns a value").

```sharp
mod app;

def apply(x: long, f: (long)(long)) : long { return f(x); }
def combine(a: long, b: long, f: (long, long)(long)) : long { return f(a, b); }
def run(block: ()()) { block(); }
def repeat(times: long, block: ()()) { for(i := 0; i < times; i++) { block(); } }

def main() {
    double_it : (long)(long) = { x -> x * 2 };
    println(double_it(4));
    println(apply(5, { x -> x + 1 }));
    println(apply(5) { it * it });                         // trailing block, implicit `it`
    println(apply(5) { x -> return x - 1; });             // statements, explicit return
    println(combine(3, 4) { a, b -> a * b });
    println(combine(3, 4, { a: long, b: long -> a + b }));
    run { println("no parameters"); }
    run({ -> println("explicit empty arrow"); });
    count := 0;
    repeat(3) { count += 2; }                              // a closure changes a local of the enclosing function
    println(count);
    typed : (long)(string) = { n -> "n=" + n };
    println(typed(9));
    nothing : ()() = { -> println("called"); };
    nothing();
}
```

```
8
6
25
4
12
7
no parameters
explicit empty arrow
6
n=9
called
```

#### Closures

A lambda may use the variables of the function it is written in, and change them. Each call of the outer function makes a fresh set. A loop variable is captured per pass of the loop.

```sharp
mod app;

def make_counter() : ()(long) {
    count := 0;
    return { -> count += 1; return count; };
}

def make_adder(amount: long) : (long)(long) {
    return { x -> x + amount };
}

def main() {
    a := make_counter();
    b := make_counter();
    println("${a()} ${a()} ${a()} ${b()}");
    add5 := make_adder(5);
    println(add5(10));
    fns := new list<(long)(long)>();
    for(i := 1; i <= 3; i++) {
        fns.add({ x -> x * i });
    }
    foreach(f in fns) { print("" + f(10) + " "); }
    println("");
}
```

```
1 2 3 1
15
10 20 30
```

#### Function values in fields, classes and parameters

```sharp
mod app;

class machine {
    step : (long)(long) = { x -> x + 1 };               // a field holding a function
    on_done : ()()?;                                    // may be null
    def run(n: long) : long {
        v : long = 0;
        for(i := 0; i < n; i++) { v = step(v); }
        if(on_done != null) { on_done!!(); }
        return v;
    }
}

def square(x: long) : long = x * x;
def apply(x: long, f: (long)(long)) : long { return f(x); }

def main() {
    m := new machine();
    println(m.run(3));
    m.step = { x -> x * 2 + 1 };
    m.on_done = { -> println("done"); };
    println(m.run(3));
    println(apply(6, square));                    // a named function as a value
    f : (long)(long) = square;
    println(f(7));
    println(apply(3) { it + apply(it, square) });
}
```

```
3
done
7
36
49
12
```

Things that are errors or surprises:

| Mistake | What happens |
|---|---|
| using an instance function as a value (`g : (string)(string) = obj.shout;`) | `E0804` "`shout` is an instance function of `machine`: it cannot be used as a value". Write a lambda: `{ s -> obj.shout(s) }`. A module's function (`square`) and a `static` function can be used by name. |
| a lambda whose body is only another lambda: `return { b -> { c -> a + b + c } };` | syntax error (`E0101`). Write the inner function through a named function or a variable (`return { b -> adder(a + b) };`). |
| a statement lambda without `return` | `E0605`. |
| `5 + "x"` (number first) | `E0511`: text must come first: `"" + 5 + "x"`. |
| `v := 0;` then `v = step(v)` where `step` gives a `long` | `v` is an `int`: warning `W1054` "`long` is cut to `int`". Write `v : long = 0;`. |

### 3.12 Operator overloading

A class gives meaning to an operator with `def operator+(other: type) : result { ... }`. The same operator may be written several times with different right-hand types. The result may be an object, a number, a `bool`, or nothing. `a += b` uses `operator+=` when the class has it, otherwise it means `a = a + b` using `operator+`. A comparison like `<` needs its own `operator<`; there is no automatic derivation.

```sharp
mod app;

class vec {
    x : long = 0;
    y : long = 0;
    vec(x: long, y: long) { self->x = x; self->y = y; }

    def operator+(o: vec) : vec { return new vec(x + o.x, y + o.y); }
    def operator-(o: vec) : vec { return new vec(x - o.x, y - o.y); }
    def operator*(k: long) : vec { return new vec(x * k, y * k); }        // vec * long
    def operator*(o: vec) : long { return x * o.x + y * o.y; }           // vec * vec is a number
    def operator==(o: vec) : bool { return x == o.x && y == o.y; }
    def operator!=(o: vec) : bool { return x != o.x || y != o.y; }
    def operator<(o: vec) : bool { return x + y < o.x + o.y; }
    def operator[](i: long) : long { if(i == 0) { return x; } return y; }
    def operator-() : vec { return new vec(0 - x, 0 - y); }
    def to_string() : string { return "($x, $y)"; }
}

def main() {
    a := new vec(1, 2);
    b := new vec(10, 20);
    println((a + b).to_string());
    println((b - a).to_string());
    println((a * 3).to_string());
    println(a * b);
    println(a == new vec(1, 2));
    println(a != b);
    println(a < b);
    println(b[0] + b[1]);
    a += b;                          // no operator+=: means a = a + b
    println(a.to_string());
    println((-a).to_string());
}
```

```
(11, 22)
(9, 18)
(3, 6)
50
true
true
true
30
(11, 22)
(-11, -22)
```

Available operators (all used by the standard library): `+ - * / % **`, `& | ^ << >>`, `&& ||`, `< > <= >= == !=`, the compound forms `+= -= *= /= %= &= |= ^=`, `[]`, `=`, and the prefix `++` / `--` (`operator++()`; a version taking one parameter is the postfix form). A unary minus is `operator-()` with no parameter.

- Index stores: `grid[1, 2] = 7`, `grid[1, 2] += 3` and `grid[k]++` read with `operator[]` and write with a function named `put(key, value)` (several index values are allowed). `operator[]` alone makes a read-only index (`r[0] = 5` is `E0711` "cannot be assigned to").
- `operator=(v: long) : counter` lets a variable of the class be assigned a plain value: `c = 40;` stores into the existing object.
- With NO `operator==`, `==` is identity. **If you write only `operator==`, `!=` is NOT its negation: `!=` stays identity.** Always write both. `x == null` and `x != null` are plain null tests whatever the class defines.
- An operator the class does not define is `E0511`: "`plain + plain`: `plain` has no `operator+` that takes `plain`".
- `to_string()` is not an operator, but see 3.7: it needs `override` to take part in `println`, `"$x"` and `+` with text.

```sharp
mod app;

class grid {
    cells := new long[9];
    def operator[](row: long, column: long) : long { return cells[row * 3 + column]; }
    def put(row: long, column: long, value: long) { cells[row * 3 + column] = value; }
}

class counter {
    n : long = 0;
    def operator++() : long { n += 1; return n; }       // ++c
    def operator--() : long { n -= 1; return n; }
    def operator=(v: long) : counter { n = v; return self; }  // c = 5 on an existing variable
    override def to_string() : string { return "counter " + n; }
}

def main() {
    g := new grid();
    g[1, 2] = 7;
    g[1, 2] += 3;
    println(g[1, 2]);
    c := new counter();
    ++c;
    ++c;
    println(c.n);
    c = 40;
    println(c.n);
    --c;
    println(c.n);
    println(c);
    println("it is $c");
}
```

```
10
2
40
39
counter 39
it is counter 39
```

```sharp
mod app;

class v {
    n : long = 0;
    v(n: long) { self->n = n; }
    def operator==(o: v) : bool { return n == o.n; }
}

def main() {
    println(new v(1) == new v(1));
    println(new v(1) != new v(1));      // identity, not !(==)
}
```

```
true
true
```

### 3.13 Nested classes, `mutate`, `alias` and extension functions

A class, an enum or an alias may be written inside a class; it is reached through the outer class (`outer.part`). `mutate name { ... }` adds fields and functions to an existing class from anywhere (it is what generators write; it is refused for a `stable` class, `E0381`). `def type.name(...)` adds a function to a type. `alias a as b;` gives a type a second name.

```sharp
mod app;

class outer {
    static count : long = 7;
    class part {
        static depth : long = 3;
        v : long = 1;
    }
    enum mode { off, on }
    m : mode = mode.on;
}

class animal { name : string = "x"; }
alias animal as creature;

mutate animal {
    def shout() : string { return name + "!"; }
}

def string.twice() : string { return self + self; }

def main() {
    println(outer.part.depth);
    p := new outer.part();
    println(p.v);
    println(new outer().m == outer.mode.on);
    c := new creature();                      // an alias is the same type under another name
    println(c.shout());
    println("ab".twice());
}
```

```
3
1
true
x!
abab
```

### 3.14 Modules and imports

Every file starts with `mod name;`. The name is dotted (`shop.model`); several files may declare the same module and then share everything in it. A module is made of classes, and of functions and variables written outside every class (these are global to the module: `def tax(...)`, `rate : long = 10;`). `mod` must be the first declaration of a file (`E0390`) and appear once (`E0391`).

`import ( a.b, c.d )` makes the classes and functions of those modules usable by their plain names. There is no semicolon after the closing parenthesis. The module `std` and the console functions (`print`, `println`) are always visible; everything else of the standard library needs an import (`import ( std.io, std.testing )`). `import ( shop.* )` imports every module whose name starts with `shop.`.

How a plain name is found: the file's own module first, then the imports in the order written. Specific rules, all observed:

| Situation | Result |
|---|---|
| a CLASS name that two imported modules both have | no error: the module imported FIRST wins, silently. Write `module#name` to choose: `new shop.model#printer()`. |
| a FUNCTION name that two imported modules both have, and the call fits both | `E0520` "`tax` is in two imported modules: `shop.model` and `shop.report`". Write `shop.model#tax(...)`. |
| a name only one imported module has | works by its plain name |
| the name is in the file's own module and in an import | the file's own module wins |
| `module#name` | looks only in that module; `E0303` no such module, `E0403` the module has no such name |
| `import ( a, b ) as g;` | `g#name` looks in those modules only, in the order written. The same `as` name twice in a file is `E0393`. A module imported twice is warning `W1008`. |

Files `model.sharp`, `report.sharp` and `main.sharp`, compiled together:

```sharp
mod shop.model;

rate : long = 10;                      // a variable outside every class belongs to the module

class item {
    name : string = "";
    price : long = 0;
    item(name: string, price: long) { self->name = name; self->price = price; }
}

class printer {
    def show(i: item) : string { return i.name + ": " + i.price; }
}

def tax(amount: long) : long { return amount * rate / 100; }
```

```sharp
mod shop.report;

class printer {
    def show(text: string) : string { return "report: " + text; }
}

def tax(amount: long) : long { return amount / 5; }
def only_here() : string { return "only in shop.report"; }
```

```sharp
mod app;

import (
    shop.report,
    shop.model
)

def main() {
    p := new printer();                        // two modules have a `printer`: the first import wins
    println(p.show("x"));
    m := new shop.model#printer();             // module#name says which
    println(m.show(new item("pen", 30)));
    println(only_here());                      // only one module has it
    println(shop.model#tax(200));
    println(shop.report#tax(200));
    println(shop.model#rate);
}
```

```
report: x
pen: 30
only in shop.report
20
40
10
```

With an import group name (`as`), the group name replaces the plain names:

```sharp
mod app;

import ( shop.model ) as models;
import ( shop.report ) as reports;

def main() {
    a := new models#printer();
    b := new reports#printer();
    println(a.show(new models#item("pen", 30)));
    println(b.show("done"));
    println(models#tax(100) + reports#tax(100));
}
```

```
pen: 30
report: done
30
```

And the ambiguous call:

```sharp
mod app;

import ( shop.model, shop.report )

def main() {
    println(tax(30));
}
```

```
error[E0520]: `tax` is in two imported modules: `shop.model` and `shop.report`
   = help: say which module: `shop.model#tax(...)` or `shop.report#tax(...)`
```

#### Access words on module-level things

| Word in front of a `def` or variable outside every class | Who may use it |
|---|---|
| (nothing) / `public` | everyone |
| `protected` | any code of the same module; another module: `E0701` |
| `private` | only the module's own global code (its global functions, in any file of the module). NOT the classes of the module (`E0700` "private to the global code of module `tools`") and not other modules. |
| `local` | only the same file (`E0702`) |

A `private`, `protected` or `local` class or variable follows the same table.

Not like Java/Kotlin: there is no package directory structure tied to the module name; the `mod` line is the only thing that says which module a file is in. Not like Python: `import` does not run anything and names are not qualified with a dot (`shop.model#tax`, with `#`).

### 3.15 Annotations

An annotation is a name with a few values that you put in front of a class, a field, a function or a parameter. It does nothing by itself: some code reads it back (at run time through `std.reflect`, or at compile time through a generator, 3.16). Declare one at the top of a file with `annotation`:

```
annotation name(value: type = default, ...) on place1, place2
```

The places are `class`, `interface`, `enum`, `field`, `function`, `param`, `test`; without `on` it may go anywhere. A value's type is text, a plain number, `bool`, an enum, a function type, a class (`class_info`), or an array of one of those; a default must be a constant. A use is `@name(values)`; by position or all by name (mixing is `E0983`); the same annotation twice with other values is `E0982`; on a place the `on` clause does not list is `E0981`. `@module#name` picks one when two modules have the same annotation name. An array value is written in braces: `@route(path: "/x", methods: { "GET", "POST" })`.

Reading them at run time:

```sharp
mod app;

import ( std.reflect )

annotation ignore on field
annotation column(name: string = "", optional: bool = false) on field
annotation route(path: string, methods: string[] = { "GET" }) on function

class user {
    @column("user_name")
    name : string = "ann";

    @column(optional: true)
    nickname : string = "";

    @ignore
    session : string = "s-1";

    @route(path: "/hello", methods: { "GET", "POST" })
    def hello() : string { return "hi"; }
}

@keep
def unused_but_kept() { }

def main() {
    shape := reflect.of<user>();
    foreach(field in shape.fields()) {
        if(field.has<ignore>()) { println(field.name + ": ignored"); continue; }
        label := field.name;
        with(field.find<column>()) as how {
            if(how.name != "") { label = how.name; }
            if(how.optional) { label = label + " (optional)"; }
        }
        println(label);
    }
    foreach(f in shape.functions()) {
        with(f.find<route>()) as r {
            println(f.name + " answers " + r.path + " with " + sizeof(r.methods) + " methods");
        }
    }
}
```

```
user_name
nickname (optional)
session: ignored
hello answers /hello with 2 methods
```

`reflect.of<T>()` gives the class's description: `fields()`, `functions()`, `field("name")`; each of those (and the class itself) has `has<a>()`, `find<a>()` (the annotation object or null; its values are fields), `annotations()`, `annotate(note)` and `remove<a>()`. An annotation value is `const`; `annotate` takes `new column("sid", false)` with every value written. The values of an array use `sizeof(...)`, not `.size()`.

```sharp
mod app;

import ( std.reflect )

annotation ignore on field
annotation column(name: string = "", optional: bool = false) on field

class user {
    @ignore
    session : string = "s-1";

    @deprecated("use the field `session`")
    def old_session() : string { return session; }
}

def main() {
    shape := reflect.of<user>();
    session := shape.field("session")!!;
    println(session.has<ignore>());
    session.remove<ignore>();
    println(session.has<ignore>());
    session.annotate(new column("sid", false));
    println(session.find<column>()?.name);
    println(new user().old_session());
}
```

```
true
false
sid
s-1
```

(and the compiler prints `warning[W1050]: `user.old_session` is deprecated: use the field `session``.)

Annotations the compiler itself acts on: `@deprecated("reason")` (a warning wherever it is used), `@suppress("W1036")` (silences that warning from the `@` to the end of the class or function), `@keep` (keeps the class, field or function in the program even if nothing uses it), `@profile`, `@unoptimized`.

**Pitfall: a program holds only what it uses, and an annotation is not a use.** A function that nothing calls and that is only found through its annotation is left out of the program (the compiler says so, warning `W1049`). Put `@keep` in front of it.

An annotation can carry others: `@audited("team") annotation sensitive on class` makes `@sensitive` mean `@audited("team")` too, and `has<audited>()` on a class with `@sensitive` is true. An annotation that carries itself is `E0990`.

The library is built on this: `@json` (std.json), `@api` / `@server` (std.net.api), `@data` (3.9), `@wraps`, `@rate_limit`, tests' `@flaky`.

### 3.16 Writing a generator: code the compiler writes

A generator is a class that extends `generator<annotation_name>` (module `std.generate`). While the program is compiled, the compiler runs it once for every class that has the annotation, and compiles the text the generator hands to `code.add(...)` as if it were written in the program. Typical use: writing `to_json()`, `describe()`, a `copy()`, or a web client for a class.

Rules:

- A generator must live in a module of its own, separate from the classes it writes for (its module and what it imports must not need the code it writes). Put the annotation and the generator together in one module and the user classes in another, as in the two files below.
- It runs while the compiler runs and is not part of the program: `new` of a generator in a program is `E0719` ("it runs while the program is compiled, not in the program"). It sees only what the program DECLARES (names, types, annotations), never values at run time.
- `override def write(target: declared, code: generated_code)` is required. `on_written` and `on_finish` are optional.
- `target` describes the class: `name`, `full_name`, `module`, `kind`, `base_class`, `interfaces`, `fields` (each with `name`, `type`, `is_static`, `is_private`, `is_const`, `has<a>()`, `find<a>()`), `functions`, `constructors`, `has<a>()` and `find<a>()` for the annotations on the class. A field's `type` has `source` (a name that works from any module), `is_known`, `is_nullable`, `is_array`, `is_number`, `is_text`, and more. The library's `std.generate` helpers (`instance_fields()`, `refuse_stable`, `refuse_names_taken`, `code.error_at`, `code.add_to`) cover the common checks.
- The text is Sharp source. Written with backtick text blocks (`` `...` ``, where `${expr}` fills in a value), without a `mod` line it joins the module of the class it is written for, so the class's own name means the class. Write other names with their module (`std#string`).
- A mistake in the user's class is reported with `code.error(target, "message")`, shown at that class.

Files `kit.sharp` and `main.sharp`, compiled together:

```sharp
mod kit;

import ( std.generate )

/** a class with this gets a describe() function, written by the compiler */
annotation describable(title: string = "")

/** a field with this is left out */
annotation hidden on field

class describable_generator base generator<describable> {
    override def write(target: declared, code: generated_code) {
        title : string = target.name;
        mine := target.find<describable>();
        if(mine != null && mine!!.title != "") { title = mine!!.title; }
        parts := new list<string>();
        foreach(field in target.fields) {
            if(field.is_static || field.has<hidden>()) { continue; }
            parts.add(`"${field.name}=" + ${field.name}`);
        }
        body : string = "\"" + title + "\"";
        foreach(part in parts) { body = body + " + \" \" + " + part; }
        code.add(`
            mutate ${target.name} {
                def describe() : std#string { return ${body}; }
            }
        `);
    }
}
```

```sharp
mod app;

import ( kit )

@describable
class point {
    x : long = 3;
    y : long = 4;
}

@describable("an account")
class account {
    owner : string = "ann";
    @hidden pin : long = 1234;
    balance : long = 10;
}

def main() {
    println(new point().describe());
    println(new account().describe());
}
```

```
point x=3 y=4
an account owner=ann balance=10
```

`@data` (3.9) and the library's `@json` are generators of exactly this shape.### 3.17 Dependency injection: where it is

A class may ask for the objects it needs with `inject name : type;` and a `component name { factory { new x() } }` says how they are made; `subject<c>()` and `mock<c>()` in tests build the class under test with mocks in every injected field. That is the subject of a different section. Here: `inject` is a word in front of a field, and the objects of an injected field come from the component.

## 4. The core library

This section describes the part of the standard library (`stdlib/std`) that nearly every program uses: printing and number text, the collections (`list`, `hash_map`, `dictionary`, sets, queues, arrays) and the Kotlin-style functions on them, strings and `string_builder`, files, paths, streams and buffers (`std.io`), arguments, environment variables and child processes (`std.system`), math, dates, times and time zones (`std.time`), random numbers, regular expressions and other text tools (`std.text`), small utility types (`std.util`: optional, either, lazy, range, version, uuid ...), reflection, and JSON and object serialization. Every program and call shown below was compiled and run with the repository compiler; output shown is real. Names are snake_case everywhere (`to_upper`, `index_of`, `read_text`), as in Kotlin with underscores. Networking, threads and coroutines, testing, logging, crypto, databases and the GUI kit are other sections.

A rule that holds everywhere in this library: **a question that can have no answer comes in two forms**: the plain name throws (`first()`, `at(i)`, `to_int()`, `map["key"]`), and a name with `_or_null` / `_or(fallback)` or a function named `at(key)` / `find(...)` gives `null` or your fallback. Types that "may be null" are written with `?` and the compiler makes you handle them (see the language section); several examples below use `?:`, `!!` and `with(x) as y { } else { }` for that reason.

### 4.1 What needs an import

`mod name;` starts every file. A file sees everything in module `std` without importing it. Everything else is brought in with `import ( module, module )`. The compiler tells you which import is missing and writes the line (`error[E0301]: there is no type named hash_set ... add it to the import list: import ( std.collections )`, `E0400` for a function).

| Import | What it brings |
|---|---|
| none (module `std`, always visible) | `list`, `hash_map`, `hash_table`, `dictionary`, `flat_hash_map`, `synced_list`, `map_entry`, `pair`, `triplet`, `quad`, `result`, `string`, `string_builder`, `char_array`, `character`, `loopable`, `printable`, `object`; the functions `list_of`, `set_of`, `map_of`, `pair(a, b)`; every Kotlin-style function of a collection (`filter`, `map` ...); every method of `string` and `string_builder`; `println`, `print`, `eprintln`, `eprint`, `read_line`, `read_char`, `flush`, `exit`, `utc_mills`, `nano_time`, the class `console`; `rand`, `rand_int`, `rand_double`, `set_seed`, `rand_range`, `rand_bool`, `rand_pick`, `rand_shuffle`, `rand_string`, `seeded_random`; the exceptions `exception`, `illegal_argument_exception`, `illegal_state_exception`, `out_of_bounds_exception`, `io_exception`, `invalid_operation_exception`, `nullptr_exception`, `runtime_exception`, `no_such_element_exception`, `number_format_exception`, `parse_exception`, `timeout_exception` |
| `std.collections` | `hash_set`, `tree_set`, `tree_map`, `linked_hash_map`, `linked_list`, `deque`, `queue`, `stack`, `priority_queue`, `bit_set`, `immutable_list`, `arrays`, `var_arrays`, `collections` |
| `std.io` | `file`, `path`, `temp_files`, `file_stream`, `byte_reader`, `byte_writer`, `streams`, `byte_buffer`, `binary_writer`, `binary_reader`, `string_writer`, `string_text_reader`, `buffered_reader`, `char_buffer`, `thread`, `fs` |
| `std.text` | `regex`, `template`, `scanner`, `glob`, `text_table`, `text_wrap`, `text_align`, `number_format`, `case_format`, `string_joiner`, `string_tokenizer`, `string_similarity`, `text_diff`, `unicode_text`, `html` |
| `std.math` | `sqrt`, `pow`, `floor`, `ceil`, `round`, `abs`, `min`, `max`, `clamp`, `PI`, `gcd`, `is_prime`, `lerp`, `statistics`, `bits`, `big_integer`, `big_decimal` |
| `std.time` | `date`, `time_of_day`, `date_time`, `instant`, `duration`, `period`, `zone_id`, `zoned_date_time`, `stopwatch`, `measure_mills`, `deadline`, `clock` |
| `std.util` | `optional`, `either`, `lazy`, `counter`, `ref`, `range`, `comparator`, `uuid`, `ulid`, `version`, `data_size`, `preconditions`, `id_generator`, `hashing` |
| `std.system` | `environment`, `process`, `subprocess`, `platform_info`, `args_parser`, `signals`, `program` |
| `std.json` | `@json`, `@key`, `@format`, `@required`, `@min`, `@max`, `@min_length`, `@max_length`, `@pattern` |
| `std.data` | `json`, `json_value`, `json_parser`, `json_exception`, `csv`, `base64`, `hex`, `url_codec`, `xml_document`, `toml`, `msgpack`, `cbor`, `ini_file`, `env_file` |
| `std.export`, `std.reflect` | `serialize`, `deserialize`; `reflect`, `class_info`, `field_info` |

`thread` is in `std.io`; `thread.sleep(milliseconds)` is how a program sleeps (the class name is lower case).

### 4.2 Printing, and how numbers become text

`print(x)` writes without a line end, `println(x)` with one, `eprint` / `eprintln` write to the error output (use them for usage messages and errors, so that `2> file` keeps them apart), `println()` writes only a line end. They accept: `string`, `char[]`, `bool`, any plain number, any object (its `to_string()`; an object whose class has none prints `null`), and arrays of plain numbers (`long[]` prints `[5, 2, 9]`).

```sharp
mod app;

class point {
    x : long;
    y : long;
    point(x: long, y: long) { self->x = x; self->y = y; }
    override def to_string() : string? { return "($x, $y)"; }
}

class plain_thing { }

def main() {
    p := new point(1, 2);
    println(p);                                   // (1, 2)
    println("p is " + p);                         // p is (1, 2)
    println("p is $p and sum ${p.x + p.y}");      // p is (1, 2) and sum 3
    println(new plain_thing());                   // null
    println(list_of(p, p));                       // [(1, 2), (1, 2)]
    println(3);                                   // 3
    println(3.0);                                 // 3
    println(2.50);                                // 2.5
    println(10 / 4);                              // 2
    println(10 / 4.0);                            // 2.5
    println(1000000 * 1000000);                   // 1000000000000
    big_num : long = 9007199254740993;
    println(big_num);                             // 9007199254740993
    println(true);                                // true
    print("no newline");
    print(" ... ");
    println("then newline");
    eprintln("to the error output");
    println("tab\tquote\" backslash\\ dollar\$"); // tab<TAB>quote" backslash\ dollar$
}
```

The comments above are the output of that exact program (one line each, in order; `eprintln` goes to the error stream). Rules:

* A `double` prints in its shortest exact form: `3.0` prints `3`, `0.1 + 0.2` prints `0.30000000000000004`, `1.0 / 3` prints `0.3333333333333333`, `1e21` prints `1e+21`, `1.5e-7` prints `0.00000015`. `"" + 3.0` is `"3"` too.
* **A `char` is a number.** `println('a')` prints `97`, and `foreach(c in "abc") print(c)` prints `979899`. To print the character write `"" + c` (that prints `a`) or `string.of_char(c)`. `"abc"[1]` and `"abc".char_at(1)` are numbers too.
* **A number that may be null cannot be printed directly**: `println(map.at("k"))` for a `hash_map<string, long>` is error `E0501: no println takes (long?)`. Write `println(map.at("k") ?: -1)`.
* **An array of strings (or of objects) cannot be printed**: `println("a,b".split(","))` is `E0501`. Wrap it: `println(list_of("a,b".split(",")))` prints `[a, b]`.
* `"text" + value` appends the text of any number, bool, char or object: `"x" + 1 + 2.5 + true + 'c'` is `x12.5truec`. `"$name"` and `"${expr}"` do the same inside a literal; `\$` is a dollar sign.
* **Integer division of two whole numbers is whole** (`7 / 2` is `3`); `7 / 2.0` is `3.5`. Dividing a whole number by zero throws `invalid_operation_exception` (message `division by zero`), not `division_by_zero_exception` (that class exists but `/` does not throw it).
* Reading input: `read_line()` returns the next line as a `string` (`""` at the end of input, it does not tell you); `console.read_line_or_null()` returns `null` at the end of input; `console.prompt("name? ")` prints a message and returns the line; `console.prompt_or(message, fallback)`; `console.read_int(message)` asks again until a whole number is typed; `console.confirm(message)` is a yes/no `bool`; `read_char()` reads one key.

```sharp
mod app;

def main() {
    first := console.read_line_or_null();     // string?  (null when the input has ended)
    with(first) as line {
        println("read: " + line);
    } else {
        println("no input");
    }
    answer := console.prompt_or("name? ", "nobody");
    println(answer);
}
```

With two lines piped in (`typed line` and `second`) it printed `read: typed line`, then `name? second` (the prompt text is written, and the answer is the second line).

Other `console` helpers (all static): `print_text`, `print_line`, `print_colored(text, color)`, `println_colored`, `print_styled`, `clear`, `clear_line`, `move_cursor(row, column)`, `read_int_between(message, low, high)`, `read_number`, `choose(message, list<string>)`, `pause(message)`. `ansi` has the escape codes (`ansi.colored(text, color)`, `ansi.strip(text)`).

### 4.3 `list<T>`

A growable array. `list<T>` is the general collection. Elements keep their order; positions start at 0. `list<long>`, `list<double>`, `list<bool>` hold plain numbers (nothing is boxed). A list is not thread safe (`synced_list` is the locked one). Constructors: `new list<T>()`, `new list<T>(array)` (takes the array over, no copy), `new list<T>(new int_ref(capacity))` (room for that many; **pass an `int_ref` object**, a bare number is ambiguous with the array constructor). The usual way to make one with contents is `list_of(a, b, c)` (the type is worked out: `list_of(1, 2)` is `list<int>`, `list_of("a")` is `list<string>`; write `list_of<long>(1, 2)` for another type; `list_of<string>()` is empty; one array argument is copied into a list).

| Call | Meaning | Not found / bad index |
|---|---|---|
| `add(e)`, `add_all(list<T>)`, `add_every(any collection)` | append | |
| `insert(index, e)` (0..size), `insert_all(index, collection)` | put in at a position | `out_of_bounds_exception` |
| `at(i)`, `list[i]`, `first()`, `last()` | read | `out_of_bounds_exception` (message `Index: 5, size: 2`) |
| `list[i] = e`, `put(i, e)` | replace; `put` returns the old element | `out_of_bounds_exception` |
| `size() : long`, `is_empty()`, `is_not_empty()` | | |
| `index_of(e)`, `last_index_of(e)` | position or `-1` (compared with `==`) | |
| `contains(e)` | | |
| `remove(e)` | first equal element; nothing when none | |
| `remove_at(i)`, `pop_first()`, `pop_last()` | remove and (for the pops) return | `out_of_bounds_exception` |
| `remove_every(e)`, `remove_all { cond }`, `retain_all { cond }`, `remove_range(from, to)` | bulk removal; the first three return how many went | |
| `clear()` | | |
| `sub_list(from, to)` | new list, `to` excluded | `out_of_bounds_exception` |
| `to_array() : T[]`, `get_elements() : T[]?` | copy as an array (`get_elements` is `null` when empty) | |
| `sort(compare)` | in place, stable: `(T, T)(double)` negative = first argument first | |
| `sort_by { key }`, `sort_by_descending { key }`, `sort_by_text { text }` | in place | |
| `reverse()`, `shuffle()`, `swap(i, j)`, `fill(e)` | in place | |

```sharp
mod app;

def main() {
    names := new list<string>();
    names.add("ann");
    names.add("bob");
    names.insert(1, "cy");
    println(names);                       // [ann, cy, bob]
    println(names.size());                // 3
    println(names[0] + " " + names.at(2)); // ann bob
    names.put(0, "ada");
    println(names.index_of("bob"));       // 2
    println(names.contains("zed"));       // false
    println(names.pop_last());             // bob
    names.remove("cy");
    println(names);                       // [ada]
    println(names.is_empty());            // false

    nums := list_of<long>(5, 3, 9, 1);
    nums.sort({ a: long, b: long -> (double) return a - b; });
    println(nums);                        // [1, 3, 5, 9]
    nums[1] = 100;
    println(nums);                        // [1, 100, 5, 9]
}
```

Notes:

* The comparison block of `sort` is `(T, T)(double)`: a lambda with typed parameters and a `(double)` result, `{ a: long, b: long -> (double) return a - b; }`. For "sort by a field" use `sort_by { it.field }`, which is simpler.
* **`list<long>` and `list<int>` have no `sum()`, `min()`, `max()`, `sorted()`**; those exist only for `list<int_ref>`, `list<long_ref>`, `list<double_ref>` and `sorted`/`sorted_descending` for `list<string>`. For plain numbers use `sum_of { it }`, `max_of { it }`, `sorted_by { it }` (below). `names.sum()` on a `list<string>` is `E0402`.
* `names.size` without parentheses is `E0501` ("called with (a function)"): a function is called with `()` always.
* `list` is `loopable`, so `foreach(x in list)` works. It walks a copy, so changing the list inside the loop is safe (the loop still sees the elements as they were at its start).
* `for(x in list)` is an error (`E0100`): `for` is the C loop `for(i : long = 0; i < n; i++)`; the item loop is `foreach(x in ...)`.
* Elements are compared with `==`: numbers and strings by value, other objects by identity (unless the class defines `operator==`).

### 4.4 Kotlin-style functions on collections

These are functions of `loopable<T>` (so of a `list`, `hash_set`, `tree_set`, `deque`, `queue`, `stack`, `linked_list`, `priority_queue`, `immutable_list`, a `dictionary`, a `string`, a `range` ...) unless the table says `list` (they need positions). They never change the collection; they make a new `list`. The block comes after the call; `it` is the element; `{ a, b -> ... }` names parameters. **Kotlin's names with underscores**, with these differences: `single` is `only`, `elementAt` is `at`, `chunked`/`windowed`/`flatten` are static functions of `collections<T>` (`std.collections`).

| Group | Functions (block shape) |
|---|---|
| keep | `filter { bool }`, `filter_not`, `filter_indexed { index, e -> bool }` (list), `partition { bool }` (gives `.first` and `.second` lists), `distinct()`, `distinct_by<K> { key }` |
| parts | `take(n)`, `take_last(n)`, `drop(n)`, `drop_last(n)`, `take_while { }`, `take_last_while { }`, `drop_while { }`, `drop_last_while { }`, `slice(from, to)` (all list) |
| one element | `first()` (list's own; throws when empty), `first { cond }` (throws `no_such_element_exception`), `first_or_null()`, `first_or_null { cond }`, `find { cond }` (= first_or_null), `last { cond }`, `last_or_null()`, `find_last { cond }`, `only()`, `only_or_null()`, `only_or_null { cond }`, `at_or_null(i)`, `at_or(i, fallback)`, `random()`, `random_or_null()`, `index_of_first { cond }`, `index_of_last { cond }` (list) |
| questions | `any()`, `any { cond }`, `all { cond }`, `none()`, `none { cond }`, `is_not_empty()`, `contains_all(others)`, `count()`, `count { cond }`, `count_of(e)` (list) |
| numbers | `sum_of { double }`, `average_of { double }` (0 when empty), `min_of { }`, `max_of { }` (throw when empty), `min_by { }`, `max_by { }` (the element; throw when empty), `min_by_or_null`, `max_by_or_null`, `min_with_or_null { a, b -> double }`, `max_with_or_null` |
| order | `sorted_by { number }`, `sorted_by_descending`, `sorted_by_text { string }`, `sorted_by_text_descending`, `sorted_with { a, b -> double }`, `reversed()`, `shuffled()` (last two list), `is_sorted_by { }`, `is_sorted_with`, `binary_search(key, compare)` (list, result `< 0` means "not found, insertion point is `-r - 1`"), and for `list<string>`: `sorted()`, `sorted_descending()` |
| combine | `to_list()`, `plus(collection)`, `plus_one(e)`, `minus(collection)`, `minus_one(e)`, `intersect(collection)`, `union(collection)` (all list), `zip<R>(other)` (gives `list<pair<T, R>>`), `join(between)`, `join(between) { text }` |
| transform | `map<R>() { value }`, `map_indexed<R>() { index, e -> }` (list), `map_not_null<R>() { value? }`, `flat_map<R>() { list<R> }`, `first_not_null_of<R>() { }`, `fold<R>(start) { acc, e -> }`, `fold_right`, `running_fold`, `reduce { a, b -> }` (throws when empty), `reduce_or_null`, `running_reduce` |
| group | `group_by<K> { key }` (a `linked_hash_map<K, list<T>>`, keys in first-seen order), `count_by<K> { key }` (map of `int_ref`), `associate_by<K> { key }`, `associate_with<V> { value }` (maps) |
| each | `for_each { }`, `for_each_indexed { index, e -> }` (list) |
| change a list | `add_every`, `remove_all { }`, `retain_all { }`, `sort_by`, `sort_by_descending`, `sort_by_text`, `shuffle()`, `fill(e)`, `swap(i, j)`, `insert_all(i, c)`, `remove_range(a, b)`, `remove_every(e)` |

```sharp
mod app;

import ( std.collections )

class person {
    name : string;
    age : long;
    city : string;
    person(name: string, age: long, city: string) {
        self->name = name;
        self->age = age;
        self->city = city;
    }
}

def main() {
    nums := list_of<long>(5, 3, 9, 1);
    println(nums.sum_of { it });                       // 18
    println(nums.sorted_by { it }.join(","));          // 1,3,5,9
    println(nums.max_of { it });                       // 9
    println(nums.filter { it > 2 }.map { it * 2 }.join(" "));   // 10 6 18

    people := list_of(new person("ann", 31, "oslo"), new person("bob", 17, "rome"), new person("cy", 45, "oslo"));
    println(people.filter { it.age >= 18 }.map { it.name }.join(", "));   // ann, cy
    by_city := people.group_by { it.city };
    foreach(e in by_city.entries()) {
        println(e.key + ": " + e.value.join(",") { it.name });            // oslo: ann,cy   then   rome: bob
    }
    println(people.sum_of { it.age });                                    // 93
    total := people.fold<long>(0) { so_far, p -> so_far + p.age };
    println(total);                                                       // 93
    people.for_each_indexed { at, p -> println("" + at + " " + p.name); };  // 0 ann / 1 bob / 2 cy
    println(people.max_by { it.age }.name);                               // cy
    println(people.any { it.age > 40 });                                  // true
    println(people.sorted_by_text { it.name }.first().name);              // ann
    println(collections<long_ref>.chunked(list_of<long_ref>(5, 3, 9, 1), 3));   // [[5, 3, 9], [1]]
}
```

Details that trip people:

* The block of `sum_of`, `average_of`, `min_of`, `max_of`, `sorted_by`, `min_by`, `max_by` must give a plain number (`double`); a block that gives an `int_ref` is `E0410: expected double ... found int_ref; read the number: it.second.value`. This matters for the values of a dictionary literal (`{ "a": 1 }` has `int_ref` values).
* When the compiler cannot work out the type of the result from the block, write it: `people.map<string>() { it.name }`, `people.group_by<string> { it.city }`, `people.fold<long>(0) { ... }`, `words.zip<int_ref>(numbers)`. Where `{ it.name }` is simple the type is worked out (`people.map { it.name }` worked above).
* `first()` on a list is its own method (throws `out_of_bounds_exception` when empty); `first { cond }` is the collection function (throws `no_such_element_exception`).
* A block that must return null needs a typed lambda: `map_not_null<string>() { p: person -> (string?) if(p.age < 18) { return null; } return p.name; }`.
* `list` plus another collection: `a.plus(b)` makes a new list; `a.add_every(b)` changes `a`.

### 4.5 Maps, sets and the other collections

**Maps.** Four maps share one API (`std`: `hash_map`, `dictionary`, `flat_hash_map`; `std.collections`: `linked_hash_map`, `tree_map`; `hash_table` is `hash_map` with a lock):

| Class | Order of `keys()`, `values()`, `entries()` | Use |
|---|---|---|
| `hash_map<k, v>` | unspecified (bucket order, changes when it grows) | general map |
| `flat_hash_map<k, v>` | unspecified | the same API, smaller and faster for most uses |
| `dictionary<k, v>` | insertion order | what a `{ key: value }` literal makes; also `loopable<pair<k, v>>` |
| `linked_hash_map<K, V>` | insertion order | |
| `tree_map<K, V>` | sorted by the comparison function given to its constructor | `new tree_map<string, long>({ a: string, b: string -> (double) return a.compare_to(b); })`; also `first_key()`, `last_key()`, `floor_key`, `ceiling_key`, `lower_key`, `higher_key`, `first_entry()`, `poll_first()`, `sub_map(from, to)`, `head_map`, `tail_map`, `range_keys` |

API of every map: `put(k, v) : bool`, `m[k] = v` (same as put), `m[k]` (**throws `no_such_element_exception` when the key is missing**), `at(k) : v?` (null when missing), `get_or(k, fallback)`, `contains_key(k)`, `k in m`, `contains_value(v)`, `remove(k) : bool`, `take(k) : v?` (remove and return), `update(k, start) { old -> new }` (one lookup: the block gets the old value, or `start` for a new key), `put_if_absent(k, v) : bool` (true when it added), `put_all(other)`, `keys() : list<k>`, `values() : list<v>`, `entries() : list<map_entry<k, v>>` (each with `.key` and `.value`; a copy), `size()`, `is_empty()`, `clear()`.

**A `hash_map` is not `loopable`: `foreach(e in map)` is a compile error** ("not an array and not loopable ... walk what it hands over: keys(), values(), entries()"). Write `foreach(e in map.entries())` or `foreach(k in map.keys())`. A `dictionary`, `linked_hash_map` and `tree_map` are loopable (a `dictionary` gives `pair` with `.first`/`.second`; the other two give `map_entry` with `.key`/`.value`).

```sharp
mod app;

import ( std.collections )

def main() {
    ages := new hash_map<string, long>();
    ages["ann"] = 31;
    ages.put("bob", 45);
    println(ages["ann"]);                   // 31
    println(ages.at("zed") ?: -1);          // -1
    println(ages.get_or("zed", 0));         // 0
    println(ages.contains_key("bob"));      // true
    ages.update("ann", 0) { old -> old + 1 };
    println(ages["ann"]);                   // 32
    println(ages.size());                   // 2
    try {
        println(ages["nobody"]);
    } catch(e: no_such_element_exception) {
        println("no such key");             // no such key
    }
    println("ann" in ages);                 // true
    ages.remove("ann");
    println(ages.keys());                   // [bob]

    prices := { "wash": 12, "polish": 30 };   // a dictionary, in insertion order
    prices["wax"] = 18;
    foreach(pr in prices) println(pr.first + "=" + pr.second);   // wash=12 / polish=30 / wax=18
    println(prices);                          // {wash=12, polish=30, wax=18}

    counts := { as <string, long> : };        // an empty dictionary with its types written
    foreach(w in "a b a c a b".split(" ")) {
        counts.update(w, 0) { old -> old + 1 };
    }
    println(counts);                          // {a=3, b=2, c=1}

    tm := new tree_map<string, long>({ a: string, b: string -> (double) return a.compare_to(b); });
    tm.put("z", 1); tm.put("a", 2); tm.put("m", 3);
    println(tm.keys());                       // [a, m, z]
    println(tm.floor_key("n") ?: "none");     // m
    println(prices.filter { it.second.value > 15 }.map<string>() { it.first }.join(","));   // polish,wax
}
```

In a dictionary literal the types come from the first pair: text is `string`, a whole number an `int_ref`, a number with a fraction a `double_ref`; write `{ as <string, long> : }` (empty) when you need other types. `map_of(pair("http", 80), pair("https", 443))` makes a `hash_map<string, int>`; `pair(a, b)` makes a `pair` without `new`. `flat_hash_map` is used exactly like `hash_map` (`m["a"] = 1; m.update("a", 0) { old -> old + 1 };`).

**Sets.** `hash_set<T>` (`std.collections`) and `tree_set<T>` (needs a comparison function in its constructor): `add(e) : bool`, `contains`, `remove`, `size`, `is_empty`, `clear`, `add_all(list)`, `union(other)`, `intersect(other)`, `subtract(other)`, `contains_all(other)`, `same_elements(other)`, `to_list()`, `to_array()`. `tree_set` also has `first()`, `last()`, `poll_first()`, `poll_last()`, `floor(e)`, `ceiling(e)`, `lower(e)`, `higher(e)` (null when none), `range(from, to)`, `head(to)`, `tail(from)`, `descending_iterator()`. `set_of("a", "b", "a")` makes a `hash_set` (`size()` is 2). Sets are `loopable`, so `foreach` and every function of 4.4 work on them.

```sharp
mod app;

import ( std.collections )

def main() {
    tags := set_of("a", "b", "a");
    println(tags.size());                   // 2
    println(tags.contains("a"));            // true
    other := set_of("b", "c");
    println(tags.union(other).size());      // 3
    println(tags.intersect(other));         // [b]

    ts := new tree_set<long>({ a: long, b: long -> (double) return a - b; });
    ts.add(5); ts.add(1); ts.add(3);
    println(ts);                            // [1, 3, 5]
    println(ts.ceiling(2) ?: -1);           // 3
}
```

**Stacks, queues, deques, linked lists.** All `loopable`, all in `std.collections`, all with `size()`, `is_empty()`, `clear()`, `contains(e)`, `to_list()`, `to_array()`:

| Class | Operations |
|---|---|
| `stack<T>` | `push(e)`, `pop()` (throws on empty), `pop_or_null()`, `peek()`, `peek_or_null()`, `search(e)` |
| `queue<T>` | `enqueue(e)` / `add(e)`, `dequeue()` (throws on empty), `dequeue_or_null()`, `peek()`, `peek_or_null()`, `back()` |
| `deque<T>` | `add_first`, `add_last` / `add`, `remove_first`, `remove_last`, `first`, `last`, `first_or_null`, `last_or_null`, `at(i)`, `put(i, e)`, `index_of(e)` |
| `linked_list<T>` | `add`, `add_first`, `add_last`, `first`, `last`, `remove_first`, `remove_last`, `at(i)`, `put`, `insert`, `remove_at`, `remove(e)`, `index_of`, `reverse()`, `descending_iterator()` |
| `priority_queue<T>` | `new priority_queue<T>(compare)`; `add(e)`, `poll()`, `poll_or_null()`, `peek()`, `peek_or_null()`, `remove(e)`, `add_all(list)`, `to_sorted_array()`; `poll()` gives the element that sorts FIRST by `compare` |
| `immutable_list<T>` | `new immutable_list<T>(array_or_collection)`; `at`, `first`, `last`, `index_of`, `contains`, `plus(e)` (a new list), `sub_list`, `reversed()` |
| `bit_set` | `set_bit(i)`, `clear_bit(i)`, `flip(i)`, `test(i)`, `cardinality()`, `next_set_bit(from)`, `and_with`, `or_with`, `xor_with`, `and_not`, `intersects` |

```sharp
mod app;

import ( std.collections )

def main() {
    st := new stack<long>();
    st.push(1); st.push(2);
    println(st.pop());                      // 2
    println(st.peek());                     // 1
    q := new queue<string>();
    q.enqueue("a"); q.enqueue("b");
    println(q.dequeue());                   // a
    d := new deque<long>();
    d.add_first(1); d.add_last(2); d.add_first(0);
    println(d);                             // [0, 1, 2]
    pq := new priority_queue<long>({ a: long, b: long -> (double) return a - b; });
    pq.add(5); pq.add(1); pq.add(3);
    println(pq.poll());                     // 1
    println(pq.poll());                     // 3
    ll := new linked_list<string>();
    ll.add("x"); ll.add_first("w");
    println(ll);                            // [w, x]
    try {
        s2 := new stack<long>();
        s2.pop();
    } catch(e: exception) {
        println(e.get_message());           // stack: pop called on an empty stack
    }
}
```

**Pairs, triples.** `pair<A, B>` (`.first`, `.second`), `triplet<A, B, C>`, `quad`, and so on, all in `std`. `pair("http", 80)` needs no `new`. The type arguments of the tuple classes must be object types or the number classes (`triplet<string, long_ref, bool_ref>`).

### 4.6 Arrays

An array `T[]` has a fixed length, read with `sizeof(arr)` (an array has no members: `arr.size()` is `E0405`). `new long[3]` is zero filled; `new string[] { "pear", "fig" }` writes the elements; a `string[]` starts all `null`. `list_of(arr)` copies an array into a list (`list_of(new long[3])`); `list.to_array()` goes the other way. Helpers:

* `arrays<T>` (`std.collections`) for arrays of objects: `sort(items, compare)` (stable), `sorted`, `is_sorted`, `binary_search`, `reverse`, `reversed`, `swap`, `fill`, `copy_of(items, new_length)`, `copy_of_range(items, from, to)`, `concat`, `index_of`, `last_index_of`, `contains`, `count`, `min(items, compare)`, `max`, `sum_of(items, selector)`, `equals`, `to_list(items)`, `from_list(list)`.
* `var_arrays` for `double[]`: `sort`, `sort_descending`, `sorted`, `reverse`, `fill`, `copy_of`, `index_of`, `contains`, `min`, `max`, `sum`, `average`, `equals`, `to_list`.

```sharp
mod app;

import ( std.collections )

def main() {
    arr := new long[3];
    arr[0] = 5; arr[1] = 2; arr[2] = 9;
    println(sizeof(arr));                    // 3
    println(arr);                            // [5, 2, 9]
    println(list_of(arr).sorted_by { it });  // [2, 5, 9]

    words := new string[] { "pear", "fig", "apple" };
    arrays<string>.sort(words, { a: string, b: string -> (double) return a.size() - b.size(); });
    println(words[0]);                       // fig
    println(arrays<string>.index_of(words, "apple"));   // 2
    println(arrays<string>.to_list(new string[] { "q", "r" }));   // [q, r]

    fa := new double[] { 1.5, 2.5 };
    println(var_arrays.max(fa));             // 2.5
}
```

`chunked`, `windowed`, `flatten` of lists: `collections<int_ref>.chunked(list, 2)`, `collections<int_ref>.windowed(list, 3)`, `collections<T>.flatten(list_of_lists)`; **`T` must be an object type or a number class (`int_ref`, `long_ref`, `string`, your own class), NOT a plain number**: `collections<long>` is error `E0351: long cannot be the T of collections ... write collections<long_ref>`. For example (`collections<int_ref>.chunked(list_of<int_ref>(1,2,3,4,5), 2)` prints `[[1, 2], [3, 4], [5]]`; `windowed(nums, 3)` on the same list prints `[[1, 2, 3], [2, 3, 4], [3, 4, 5]]`). A two dimensional array written `new double[2][2]` is not an array of arrays in Sharp: keep a `list<list<double>>` or one flat array indexed by `row * width + column`.

### 4.7 Strings, `string_builder` and characters

A `string` is **immutable** text, stored as UTF-8 bytes. `size()` and `length()` count bytes (`"café".size()` is `5`; a non-ASCII character is written as itself in the source), `at(i)` / `[i]` give a byte as a number. Every operation returns a NEW string. For whole-character work (`graphemes`, `to_upper` with `ss`, display width) use `unicode_text` (`std.text`): `unicode_text.grapheme_count("café")` is `4`, `unicode_text.to_upper("straße")` is `STRASSE`. Compare with `==` (by value). `+=` on a string in a loop copies the whole string each time: build long text with a `string_builder`. No import is needed to use any string method.

| Group | Functions |
|---|---|
| size, test | `size()`, `length()`, `is_empty()`, `is_not_empty()`, `is_blank()`, `is_not_blank()`, `first()`, `last()`, `first_or(c)`, `last_or(c)`, `char_at(i)`, `char_at_or(i, c)`, `chars()` |
| search | `contains(text)`, `contains_ignore_case`, `contains_char(c)`, `contains_any(chars)`, `starts_with(p)`, `ends_with(p)`, `starts_with_ignore_case`, `index_of(text)` / `index_of(text, start)` (`-1` when absent), `last_index_of`, `index_of_char`, `index_of_any`, `count(text)`, `count_char(c)` |
| cut | `substring(start, end)` (end excluded), `substring(start)`, `take(n)`, `take_last(n)`, `drop(n)`, `drop_last(n)`, `substring_before(delim)`, `substring_after(delim)`, `substring_before_last`, `substring_after_last` (each also with a `missing` text), `remove_prefix`, `remove_suffix`, `remove_surrounding(delim)`, `remove_range(a, b)`, `reversed()`, `repeat(n)` |
| trim, pad | `trim()`, `trim_start()`, `trim_end()`, `trim_chars(chars)`, `collapse_whitespace()`, `pad_start(width)` / `pad_start(width, pad_char)`, `pad_end`, `center` |
| replace | `replace_all(old, new)`, `replace_first`, `replace_last`, `replace_char(old, new)`, `replace_range(a, b, text)`, `insert(pos, text)`, `remove(text)`, `remove_chars(chars)`, `retain_chars(chars)` |
| split, join | `split(delim) : string[]`, `split(delim, limit)`, `split_any(delims)`, `split_whitespace()`, `lines()`, `chunked(n)` (all give `string[]`); `string.join(separator, array)` (static); lists join with `list.join(sep)` |
| case | `to_upper()`, `to_lower()`, `capitalize()`, `decapitalize()`, `title_case()`, `swap_case()`, `is_upper()`, `is_lower()` |
| compare | `compare_to(other)` (negative, 0, positive), `compare_to_ignore_case`, `equals_ignore_case`, `is_digits()`, `is_letters()`, `is_letters_or_digits()`, `is_ascii()`, `is_palindrome()` |
| convert | `to_int()`, `to_long()`, `to_double()`, `to_bool()` (these **throw `number_format_exception`** on bad text), `to_int_or(fallback)`, `to_long_or(f)`, `to_double_or(f)`, `to_bool_or(f)`, `to_int_or_null()`, `to_long_or_null()`, `to_double_or_null()`, `to_bool_or_null()`, `to_int(radix)`, `is_number()`, `is_integer()` |
| format | `"{} + {} = {}".format("1", "2", "3")` (also `{0}`, `{1}`; `{{` for a brace), `quote()`, `escape()`, `unescape()`, `ellipsize(max)`, `if_empty(other)`, `if_blank(other)`, `filter_chars { c -> bool }`, `count_chars { }`, `any_char { }`, `all_chars { }`, `string.of_int(n)`, `string.of_char(c)` |

```sharp
mod app;

def main() {
    s := "  Hello, World  ";
    println(s.trim());                                    // Hello, World
    println(s.trim().length());                           // 12
    println(s.size());                                    // 16
    println("hello world".title_case());                  // Hello World
    println(list_of("a,b,,c".split(",")));                // [a, b, , c]
    println(list_of("one two  three".split_whitespace())); // [one, two, three]
    println(list_of("x\ny".lines()));                     // [x, y]
    println("hello".substring(1, 3));                     // el
    println("hello".take(2) + "|" + "hello".drop(2) + "|" + "hello".take_last(2));   // he|llo|lo
    println("ab".repeat(3));                              // ababab
    println("a-b-c".replace_all("-", "+"));               // a+b+c
    println("hello".index_of("z"));                       // -1
    println("5".pad_start(3, '0'));                       // 005
    println("key=value".substring_before("="));           // key
    println("key=value".substring_after("="));            // value
    println("42".to_int() + 1);                           // 43
    println("4x".to_int_or(-1));                          // -1
    println("x".to_long_or_null() == null);               // true
    println("abc".compare_to("abd"));                     // -1
    println("{} + {} = {}".format("1", "2", "3"));   // 1 + 2 = 3
    println("hello".ellipsize(4));                        // h...
    println("tab\there".quote());                         // "tab\there"
    name := "Ada";
    n := 3;
    println("hi $name, ${n + 1} items, \$5");             // hi Ada, 4 items, $5
    foreach(c in "abc") print("" + c + ".");               // a.b.c.
    println("");
    parts := "a,b,,c".split(",");
    println(sizeof(parts));                               // 4
    println(string.join("; ", parts));                    // a; b; ; c
    try {
        "abc".to_int();
    } catch(e: number_format_exception) {
        println(e.get_message());       // "abc" is not a valid integer: unexpected character 'a' at position 0
    }
}
```

`split` returns an **array** (`string[]`): use `sizeof(parts)`, `parts[1]`, `foreach`, or `list_of(parts)` to get a list with all the functions of 4.4; it keeps empty pieces (`"a,b,,c"` has 4).

**Characters.** A `char` is a plain number; the functions on characters are static in `character` (`std`): `character.is_letter(c)`, `is_digit`, `is_letter_or_digit`, `is_whitespace`, `is_upper`, `is_lower`, `to_upper(c)`, `to_lower(c)`, `digit_value(c)`, `is_punctuation`, `is_vowel`. A plain `char` or `int` variable has no members (`c.is_letter()` is `E0405: a plain number has no members`; the hint is `new char_ref(c).is_letter()`).

**`string_builder`** builds text in one growing buffer. `append` returns the builder, so calls chain; `build()` gives the string (`to_string()` gives `string?`).

| Call | Meaning |
|---|---|
| `append(string)`, `append(bool)`, `append(char)`, `append(char[])`, `+= text` | add; **`append(42)` appends the CHARACTER with code 42 (`*`), not the digits** |
| `append_int(number)`, `append_number(number, decimals)`, `append_bool`, `append_line()`, `append_line(text)`, `append_repeat(text, n)`, `append_all(string[], separator)` | add text of numbers, line ends, repeats |
| `insert(pos, text)`, `insert_char`, `delete(start, end)`, `delete_char_at(pos)`, `replace_range(start, end, text)`, `set_char_at(pos, c)`, `reverse()`, `clear()`, `set_length(n)` | edit in place (return the builder) |
| `size()`, `length()`, `is_empty()`, `char_at(i)`, `index_of(text)`, `contains(text)`, `starts_with`, `ends_with`, `slice(start, end)`, `== "text"` | read |
| `build()`, `to_string()` | the string |

```sharp
mod app;

def main() {
    sb := new string_builder();
    sb.append("total: ").append(42).append(", ").append(true).append_line();
    sb.append("x = ").append_int(7).append_number(2.5, 1).append('!');
    println(sb.build());
    println(sb.size());
    sb.clear();
    sb += "a";
    sb += "b";
    println(sb.build());                     // ab
    println(sb == "ab");                     // true

    big := new string_builder();
    for(i : long = 0; i < 5; i++) {
        if(i > 0) big.append(", ");
        big.append("item " + i);
    }
    println(big.build());                    // item 0, item 1, item 2, item 3, item 4
}
```

The first `println` printed `total: *, true` and, on the next line, `x = 72.5!`: `append(42)` wrote the character `*`, while `append_int(7)` and `append_number(2.5, 1)` wrote `7` and `2.5`. The builder methods are declared with `double` for positions and counts; pass any whole number.

### 4.8 `std.io`: files, paths, streams, buffers

`import ( std.io )`. A `file` object is only a path: creating one touches nothing. Functions that read, write, copy or move **throw `io_exception`** when they fail; yes/no questions and permission changes answer `bool`. Paths use `/` or `\` on any system when read; the `/` operator joins: `dir / "notes.txt"`.

| Group | Calls on a `file` |
|---|---|
| what it is | `exists()`, `is_file()`, `is_directory()`, `is_hidden()`, `is_readable()`, `is_writable()`, `is_empty()`, `size()`, `last_modified()` |
| names | `path` (a field), `name()`, `extension()`, `name_without_extension()`, `parent() : file?`, `parent_path()`, `absolute_path()`, `child(name)`, `/`, `sibling(name)`, `is_absolute()` |
| read | `read_text() : string`, `read_lines() : list<string>`, `lines()` (a lazy reader: `for_each { line -> }`, `next()`), `read_bytes() : char[]?`, `read { reader -> }` (a `file_reader` closed for you) |
| write | `write_text(text)`, `write_lines(list)`, `append_text(text)`, `append_line(text)`, `write_bytes(bytes)`, `write(append: false) { out -> out.write_line(...) }` |
| one call from a path (static) | `file.read_text(path)`, `file.read_lines(path)`, `file.write_text(path, text)`, `file.append_text(path, text)` |
| folders | `mkdir()`, `mkdirs()`, `list_names() : list<string>`, `list_files() : list<file>`, `list_files(accept)`, `walk(max_depth, files_only, directories_only)`, `glob(pattern)`, `tree_size()`, `create_new()`, `remove()`, `delete_recursively()`, `copy_to(file)`, `move_to(file)` |
| temp files | `temp_files.directory()`, `temp_files.create_file(prefix, suffix)`, `temp_files.create_directory(prefix)`, `temp_files.new_path(prefix, suffix)` |

```sharp
mod app;

import ( std.io )

def main() {
    dir := new file(temp_files.directory()) / "guide_io_demo";
    dir.delete_recursively();
    dir.mkdirs();
    notes := dir / "notes.txt";
    notes.write_text("first\nsecond\n");
    notes.append_line("third");
    println(notes.exists());                                   // true
    println(notes.name() + " " + notes.extension() + " " + notes.name_without_extension());   // notes.txt txt notes
    println(notes.read_text().size());                         // 19
    foreach(line in notes.read_lines()) println("> " + line);  // > first / > second / > third
    notes.lines().for_each { line -> println("line: " + line); };

    notes.write { out ->
        out.write_line("a");
        out.write_line("b");
    };
    notes.read { reader ->
        println(reader.read_line());                           // a
    };

    file.write_text((dir / "x.csv").path, "1,2\n3,4\n");
    println(file.read_text((dir / "x.csv").path));             // 1,2 / 3,4 (and an empty line after: the text ends in a newline)
    foreach(f in dir.list_files()) { println(f.name()); }      // notes.txt / x.csv

    try {
        file.read_text((dir / "missing.txt").path);
    } catch(e: io_exception) {
        println("io_exception caught");
    }

    dir.delete_recursively();
    println(dir.exists());                                     // false
}
```

`read_text()` gives bytes as characters; a file that ends in `\n` has no extra empty line in `read_lines()`. `file_stream.open(path, "w")` / `"r"` reads and writes in pieces: `write_text(text)` (chains), `read_line() : string?`, `read_text(most)`, `read(most) : char[]`, `position()`, `seek(offset)`, `seek_end()`, `size()`, `at_end()`, `close()`.

```sharp
mod app;

import ( std.io )

def main() {
    p := temp_files.new_path("guide", ".txt");
    out := file_stream.open(p, "w");
    out.write_text("hello\nworld\n");
    out.close();
    inp := file_stream.open(p, "r");
    println(inp.read_line());                // hello
    println(inp.read_text(100));             // world (and a line end)
    inp.close();
    new file(p).remove();
}
```

**`path`** (static, text only, nothing touches the disk): `path.join(a, b)`, `path.join(a, b, c)`, `path.join_all(list)`, `path.normalize(p)`, `path.clean(p)`, `path.parent(p)`, `path.file_name(p)`, `path.extension(p)` (`archive.tar.gz` gives `gz`), `path.stem(p)`, `path.with_extension(p, ext)`, `path.is_absolute(p)`, `path.relative_to(p, start)`, `path.split(p) : list<string>`, `path.to_unix(p)`, `path.to_native(p)`. Verified: `path.join("src", "main.sharp")` is `src/main.sharp`, `path.file_name("/home/joe/a.txt")` is `a.txt`, `path.parent("/home/joe/a.txt")` is `/home/joe`, `path.normalize("a/./b/../c//d/")` is `a/c/d`.

**Bytes, streams and buffers.**

* `byte_reader` (`read(into: char[], offset, count) : long`, `-1` at the end) and `byte_writer` (`write(from, offset, count)`) are the two stream interfaces. `bytes_reader.of_text("text")` reads from memory, `bytes_sink` collects (`to_text()`, `to_bytes()`, `size()`), `streams.copy(source, target) : long`, `streams.read_all(source, most)`, `streams.read_all_text(source, most) : string`, `streams.copy_n`, `streams.write_all`, `streams.write_text`. Wrappers: `limit_reader`, `tee_reader`, `multi_reader`, `multi_writer`, `section_reader`, `counting_reader`, `counting_writer`; `pipe` is a synchronous in-memory pipe between two threads.
* `byte_buffer` is a growable byte array with a read position and a byte order (`big_endian()` default, `little_endian()`): `put_int8/16/32/64(n)`, `put_float64(d)`, `put_string_prefixed(text)`, `put_string(text)`, `put_bytes(bytes)`, and `get_int8/16/32/64()`, `get_uint8/16/32()`, `get_float64()`, `get_string_prefixed()`, `get_string(len)`, `get_bytes(len)`; `size()`, `position()`, `remaining()`, `has_remaining()`, `rewind()`; `byte_buffer.from_string(text)`, `byte_buffer.wrap(bytes)`, `byte_buffer.from_file(file)`. Puts chain.
* `binary_writer` / `binary_reader`: compact values in a byte_buffer: `write_string`, `write_int`, `write_long`, `write_double`, `write_bool`, `write_varint`, `write_bytes`, `write_string_list`, `save(file)`, `get_buffer()`; the reader (`new binary_reader(buffer)` or `binary_reader.load(file)`) has `read_string()`, `read_int()`, `read_bool()`, `read_varint()`, `read_double()` ... in the same order.
* Text readers and writers (interfaces `text_reader`, `text_writer`): `string_text_reader`, `file_reader`, `buffered_reader` (with `unread`, `read_word`, `read_until`, `line()`, `column()`), `string_writer`, `file_writer`, `buffered_writer`, `console_writer`. `char_buffer` is the plain char builder (`append`, `append_int`, `build()`).

```sharp
mod app;

import ( std.io )

def main() {
    source := bytes_reader.of_text("hello streams");
    sink := new bytes_sink();
    copied := streams.copy(source, sink);
    println(copied);                         // 13
    println(sink.to_text());                 // hello streams

    buf := new byte_buffer();
    buf.put_int32(1234).put_string_prefixed("hello").put_float64(2.5);
    println(buf.size());                     // 21
    println(buf.get_int32());                // 1234
    println(buf.get_string_prefixed());      // hello
    println(buf.get_float64());              // 2.5
    println(buf.has_remaining());            // false

    out := new binary_writer();
    out.write_string("player one").write_int(12500).write_bool(true).write_varint(300);
    input := new binary_reader(out.get_buffer());
    println(input.read_string());            // player one
    println(input.read_int());               // 12500
    println(input.read_bool());              // true
    println(input.read_varint());            // 300

    w := new string_writer();
    w.write("a = ");
    w.write_int(1);
    w.new_line();
    w.write_line("done");
    println(w.length());                     // 11

    r := new string_text_reader("alpha\nbeta\n");
    println(r.read_line());                  // alpha
    println(r.read_line());                  // beta
    println(r.read_line() == null);          // true
}
```

`fs` is an interface for "a file system as a value" (`dir_fs`, `memory_fs`, a zip, or files embedded in the program), used to make code testable; `fs_utils` has helpers (`read_text(files, path)`, `glob`, `all_files`).

### 4.9 `std.system`: arguments, environment, processes, exit

`main` may be `def main()` or `def main(args: string[])`; `sharp prog eggs jam` (or `sharpc file.sharp -o prog -run -args "eggs jam"`) gives `args` two elements, `eggs` and `jam` (checked: `sizeof(args)` is 2; with none it is 0). `exit(code)` ends the program with that exit code (`exit()` is `exit(0)`); inside a test it throws instead.

| Class | Calls |
|---|---|
| `environment` | `value(name) : string?` (null when unset or empty), `value_or(name, fallback)`, `has(name)`, `put(name, value)`, `remove(name)` |
| `process` | `process.run(command)` runs a shell command to its end and gives a `process`: `succeeded()`, `exit_code()`, `output()`, `output_trimmed()`, `output_lines()`, `error_output()`, `check()`; `process.run_with_input(command, input)`, `process.run_merged`, `process.execute(command)` (output goes to the console, returns the exit code), `process.quote(argument)` (quote EVERY non-constant part of a command), `process.command_exists(name)`, `process.id()` |
| `subprocess` | `subprocess.start(command)` / `start_program(file, args)` / `run(sharp_program, args)` for a program you talk to while it runs: `read_line() : string?` (null at the end), `read_all_text()`, `write_text(text)`, `close_input()`, `is_running()`, `wait() : long`, `wait_for(ms)`, `exit_code()`, `kill()`, `close()` |
| `platform_info` | `os_name()` (`windows` or `unix`), `is_windows()`, `is_unix()`, `processor_count()`, `home_directory()`, `current_directory()`, `temp_directory()`, `user_name()`, `host_name()`, `line_separator()`, `app_name()` |
| `signals` | `signals.on_interrupt({ -> ... })` (Ctrl+C), `on_terminate`, `on_hangup`, `forget_hooks()`; the hook runs on its own thread |
| `program` | `program.on_exit { println(it.reason + " " + it.code); }`: one hook that runs however the program ends (`exit_reason`: `main_returned`, `exit`, `exception`, `interrupt`, `terminate`) |
| `args_parser` | flags and options: see below |

```sharp
mod app;

import ( std.system )

def main(args: string[]) {
    println("arguments: " + sizeof(args));              // arguments: 0
    println(environment.value_or("GUIDE_NOT_SET", "default"));   // default
    println(environment.has("GUIDE_NOT_SET"));          // false
    environment.put("GUIDE_DEMO", "42");
    println(environment.value("GUIDE_DEMO") ?: "none"); // 42
    environment.remove("GUIDE_DEMO");

    result := process.run("echo hello");
    println(result.succeeded());                        // true
    println(result.output_trimmed());                   // hello
    println(result.exit_code());                        // 0

    parser := new args_parser("copytool", "Copies files.");
    parser.add_flag("verbose", 'v', "print what is being done");
    parser.add_option("jobs", 'j', "N", "how many at once", "4");
    parser.add_positional("source", "the file to copy", true);
    parser.parse(new string[] { "-v", "--jobs=8", "a.txt" });
    println(parser.flag("verbose"));                    // true
    println(parser.number("jobs"));                     // 8
    println(parser.value("source"));                    // a.txt

    try {
        p2 := new args_parser("t", "d");
        p2.add_positional("source", "the file", true);
        p2.parse(new string[0]);
    } catch(e: args_exception) {
        println("args_exception: " + e.get_message());  // args_exception: missing required argument <source>
    }

    program.on_exit { println("exiting with code " + it.code); };
    exit(3);                                            // prints: exiting with code 3
}
```

`args_parser` takes `-v`, `--verbose`, `-j 8`, `--jobs 8`, `--jobs=8`, `-abc` (several flags), `--` (the rest is positional). Also `add_required_option(name, letter, value_name, description)`, `add_optional_option`, `allow_extra(name, description)`, `values(name)`, `count(name)`, `has(name)`, `value_or(name, fallback)`, `whole_number(name)`, `rest()`, `help_requested()` (`-h`/`--help`), `usage()`, `help()`.

### 4.10 `std.math` and number text

`import ( std.math )`. Functions take plain numbers (`double`) and give a `double`; `println` prints a whole `double` without a fraction.

| Group | Names |
|---|---|
| constants | `PI`, `E`, `POSITIVE_INFINITY`, `NEGATIVE_INFINITY`, `NaN`; `is_nan(v)`, `is_infinite(v)`, `is_finite(v)`, `is_whole(v)` |
| basic | `sqrt`, `pow(base, exponent)`, `abs`, `floor`, `ceil`, `round` (ties away from zero), `trunc`, `fract`, `sign`, `min(a, b)`, `max(a, b)` (also with 3 arguments), `min_of(array)`, `max_of(array)`, `clamp(v, low, high)`, `square`, `cube`, `cbrt`, `hypot(x, y)`, `nth_root`, `isqrt`, `int_pow`, `exp`, `log`, `log10`, `log2`, `log_base(v, base)` |
| rounding | `round_to(v, decimals)`, `floor_to`, `ceil_to`, `round_to_multiple`, `round_half_even`, `floor_div`, `floor_mod`, `ceil_div`, `int_div`, `int_rem` |
| trigonometry | `sin`, `cos`, `tan`, `asin`, `acos`, `atan`, `atan2(y, x)`, `sinh` ..., `to_radians`, `to_degrees` |
| numbers | `gcd`, `lcm`, `factorial`, `binomial`, `is_prime`, `next_prime`, `prime_factors`, `fibonacci`, `mod_pow`, `is_even`, `is_odd`, `digit_sum`, `digit_count` |
| mapping | `lerp(a, b, t)`, `inverse_lerp`, `map_range`, `smoothstep`, `wrap` |
| classes | `statistics` (`mean`, `median`, `mode`, `variance`, `std_dev`, `percentile`, `correlation` ... on `double[]`, `list<double>` or `list<long>`), `bits` (`count_ones`, `bit_length`, `test_bit`, `rotate_left` ...), `big_integer`, `big_decimal`, `fraction`, `complex`, `matrix`, `vector2`, `vector3` |

```sharp
mod app;

import ( std.math, std.text )

def main() {
    println(sqrt(16));                       // 4
    println(pow(2, 10));                     // 1024
    println(floor(7.9));                     // 7
    println(ceil(7.1));                      // 8
    println(round(2.5));                     // 3
    println(abs(-3));                        // 3
    println(clamp(15, 0, 10));               // 10
    println(PI);                             // 3.141592653589793
    println(to_degrees(PI));                 // 180
    println(round_to(3.14159, 2));           // 3.14
    println(hypot(3, 4));                    // 5
    println(gcd(12, 18));                    // 6
    println(is_prime(97));                   // true
    println(factorial(5));                   // 120
    println(lerp(0, 10, 0.25));              // 2.5
    println(7 % 3);                          // 1
    println(is_nan(0.0 / 0.0));              // true
    println(statistics.mean(list_of<double>(1, 2, 3, 4)));    // 2.5
    println(number_format.fixed(3.14159, 2));        // 3.14
    println(number_format.grouped(1234567.891, 2));  // 1,234,567.89
    println(number_format.padded(7, 3));             // 007
    println(number_format.hex(255));                 // ff
    println(number_format.percent(0.256, 1));        // 25.6%
    println(number_format.bytes(1536));              // 1.5 KB
    println(new int_ref(5).abs());                   // 5
    try {
        z := 0;
        println(5 / z);
    } catch(e: invalid_operation_exception) {
        println("division by zero");
    }
}
```

`number_format` (`std.text`, all static, takes a `double`): `fixed(n, decimals)`, `trimmed(n, max_decimals)`, `grouped(n, decimals)`, `padded(n, width)`, `hex(n)`, `hex(n, width)`, `binary(n, width)`, `octal`, `to_radix(n, radix)`, `percent(n, decimals)`, `scientific(n, decimals)`, `ordinal(n)` (`22nd`), `bytes(n)` (`1.5 KB`), `roman(n)`. Plain numbers have no members (`n.abs()` is `E0405`); use the functions above, or the number classes (`new int_ref(n).abs()`, `.is_even()`, `.coerce_in(low, high)`, `.to_hex_string()`; `int_ref.parse_or_null(text)`).

### 4.11 `std.time`

`import ( std.time )`. A java.time-style library; **all values are immutable** and every `plus_` / `minus_` / `with_` returns a new one. Whole numbers are `long`.

| Class | What it is | Main calls |
|---|---|---|
| `date` | year-month-day | `date.of(y, m, d)`, `date.today()`, `date.parse("2025-01-31")`, `year()`, `month_value()`, `day()`, `day_of_week()`, `day_of_year()`, `plus_days/weeks/months/years(n)`, `minus_...`, `with_day(n)`, `first_day_of_month()`, `last_day_of_month()`, `next(day_of_week)`, `days_until(other)`, `until(other) : period`, `is_before`, `is_after`, `date.is_leap_year(y)`, `format(pattern)`, `at_time(...)`, `<`, `>`, `==` |
| `time_of_day` | hour-minute-second-nano | `time_of_day.of(14, 30)`, `now()`, `hour()`, `minute()`, `second()`, `plus_minutes(n)`, `plus_hours(n)`, `format(pattern)`, `parse(text)` |
| `date_time` | date and time, no zone | `date_time.of(y, m, d, h, mi)` (also `, s` and `, s, nano`), `date_time.now()`, `parse(text)`, `to_date()`, `to_time()`, `plus_days/hours/minutes/seconds(n)`, `plus(duration)`, `plus(period)`, `a - b : duration`, `at_zone(zone_id)`, `format(pattern)` |
| `instant` | a moment on the time line | `instant.now()`, `instant.of_epoch_second(n)`, `of_epoch_milli(n)`, `epoch_second()`, `to_epoch_milli()`, `plus(duration)`, `at_zone(zone)`, `a - b : duration` |
| `duration` | an amount of seconds | `duration.of(days: 0, hours: 0, minutes: 0, seconds: 0 ...)` (named arguments), `of_seconds(n)`, `of_mills(n)`, `of_minutes`, `of_hours`, `of_days`, `between(a, b)`, `plus`, `minus`, `*`, `/`, `to_mills()`, `to_seconds()`, `to_minutes()`, `to_hours()`, `to_fractional_seconds()` |
| `period` | years-months-days | `period.of(y, m, d)`, `of_days(n)`, `between(date, date)`, `years()`, `months()`, `days()` |
| `month`, `day_of_week` | names | `month.of(n)`, `name()`, `day_of_week.of(n)`, `name()`, `is_weekend()` |
| `zone_id`, `zoned_date_time` | real time zones (IANA names, history, daylight saving; the tz database is bundled, never read from the system) | `zone_id.of("America/New_York")`, `zone_id.system_default()`, `zoned_date_time.of(date_time, zone)`, `plus_days(n)` (same local time), `plus_hours(n)` (real elapsed time), `with_zone_same_instant(zone)`, `format(pattern)` |
| clocks | | `clock` (`now() : instant`), `system_clock`, `manual_clock`, `fixed_clock` (for tests), `stopwatch.started()` / `elapsed()` / `elapsed_mills()` / `lap()`, `measure_time { }`, `measure_mills { }`, `deadline.after(duration)` with `has_passed()` and `remaining()`, `rate_limiter`, `interval_timer` |

Pattern letters (`format`, `parse`): `yyyy` `yy`, `M` `MM` `MMM` `MMMM`, `d` `dd`, `E`/`EEE` `EEEE`, `H` `HH`, `h` `hh`, `a`, `m` `mm`, `s` `ss`, `S`..`SSSSSSSSS`, `X` `XXX` (offset), `VV` (zone id), `z` (zone name), `'T'` literal text. Date arithmetic follows java.time: a local time that does not exist (spring-forward gap) moves forward by the gap; one that exists twice (fall back) takes the earlier offset.

```sharp
mod app;

import ( std.time, std.io )

def main() {
    d := date.of(2024, 3, 9);
    println(d);                                   // 2024-03-09
    println(d.plus_days(1));                      // 2024-03-10
    println(d.plus_months(1).day_of_week());      // Tuesday
    println(date.is_leap_year(2024));             // true
    println(d.format("EEEE, d MMMM yyyy"));       // Saturday, 9 March 2024
    println(date.parse("2025-01-31").plus_months(1));   // 2025-02-28
    println(d < date.of(2025, 1, 1));             // true

    t := time_of_day.of(14, 30);
    println(t);                                   // 14:30:00
    println(t.plus_minutes(45));                  // 15:15:00

    dt := date_time.of(2024, 3, 9, 12, 0);
    println(dt);                                  // 2024-03-09T12:00:00
    println(dt.plus_hours(30));                   // 2024-03-10T18:00:00
    println(dt.format("yyyy-MM-dd HH:mm"));       // 2024-03-09 12:00

    dur := duration.of(hours: 1, minutes: 30);
    println(dur);                                 // 1h 30m
    println(dur.to_minutes());                    // 90
    println(duration.of_seconds(90).plus(duration.of_mills(500)));   // 1m 30.5s
    println(dt.plus(dur));                        // 2024-03-09T13:30:00
    println(dt.plus_days(10) - dt);               // 10d
    println(period.between(date.of(2020, 1, 15), date.of(2024, 3, 9)));   // P4Y1M23D

    ny := zone_id.of("America/New_York");
    a := zoned_date_time.of(date_time.of(2024, 3, 9, 12, 0), ny);
    println(a);                                   // 2024-03-09T12:00:00-05:00[America/New_York]
    println(a.plus_days(1));                      // 2024-03-10T12:00:00-04:00[America/New_York]
    println(a.plus_hours(24));                    // 2024-03-10T13:00:00-04:00[America/New_York]
    println(a.with_zone_same_instant(zone_id.of("Europe/Paris")));   // 2024-03-09T18:00:00+01:00[Europe/Paris]

    i := instant.of_epoch_second(1700000000);
    println(i);                                   // 2023-11-14T22:13:20Z
    println(i.at_zone(zone_id.of("Asia/Tokyo")));  // 2023-11-15T07:13:20+09:00[Asia/Tokyo]
    println(i.to_epoch_milli());                  // 1700000000000

    watch := stopwatch.started();
    thread.sleep(20);
    println(watch.elapsed_mills() >= 20);         // true
    took := measure_mills { thread.sleep(5); };
    println(took >= 5);                           // true
    println(utc_mills() > 0);                     // true: milliseconds since 1970 (no import needed)
}
```

Code that needs "now" should take a `clock` parameter instead of calling `instant.now()`, so a test can pass a `manual_clock`. Mistakes: months are 1 to 12 (`date.of(2024, 3, 9)` is March); `date` arithmetic never mutates; `dt.plus_months(1)` on Jan 31 clamps to the last day of the month (`2025-02-28` above).

### 4.12 Random numbers

No import for `rand()` (a `double`, 0 up to 1), `rand_int(min, max)` (a `long`, both included), `rand_double(min, max)`, `rand_int()`, `rand_double()`, `set_seed(n)`. The convenience functions in `random_functions.sharp` are in module `std` too (no import was needed for the program below): `rand_range(low, high)` (both included), `rand_bool()`, `rand_bool(probability)`, `rand_index(size)`, `rand_gaussian()`, `rand_gaussian(mean, deviation)`, `rand_pick(array_or_list)`, `rand_shuffle(array_or_list)`, `rand_permutation(n)`, `rand_string(length)`, `rand_string(length, alphabet)`. These use the runtime generator, seeded from the clock unless `set_seed` is called; they are not secure (`std.crypto` has `secure_random`). For a generator that gives the same sequence on every machine (tests, simulations) use `seeded_random`: `new seeded_random(42)` with `next_int(low, high)`, `next_int(bound)`, `next_double()`, `next_bool()`, `next_gaussian()`, `pick(list)`, `shuffle(list)`, `next_string(length)`; give each thread its own. Inside a test the numbers can be decided by the test (`test_random()` in `std.testing`).

```sharp
mod app;

def main() {
    set_seed(42);
    a := rand_int(1, 6);
    println(a >= 1 && a <= 6);               // true
    println(rand() < 1);                     // true
    println(rand_range(10, 20) >= 10);       // true
    println(rand_string(8).size());          // 8
    cards := list_of(1, 2, 3, 4, 5);
    rand_shuffle(cards);
    println(cards.size());                   // 5
    println(rand_pick(cards) > 0);           // true

    rng := new seeded_random(42);
    first := rng.next_int(1, 100);
    again := new seeded_random(42);
    println(first == again.next_int(1, 100)); // true: same seed, same numbers
}
```

### 4.13 `std.text`: regular expressions and text tools

`import ( std.text )`.

**`regex`** (PCRE2: lookahead, named groups, lazy quantifiers, `(?i)` and the rest of Perl syntax). **A backslash in a pattern is written twice in a string literal** (`"\\d+"`). `new regex(pattern)` compiles once; keep it in a field when used often. `matches(text)` is true when ALL of the text fits, `contains(text)` when it occurs anywhere, `find(text) : regex_match?` (the first occurrence or null), `find(text, start)`, `find_all(text) : regex_match[]` (an array), `count(text)`, `index_of(text)`, `replace_all(text, replacement)` (`\\1`, `\\2` in the replacement are groups), `replace_first`, `split(text) : string[]`, `group_count()`, and statics `regex.is_match(pattern, text)`, `regex.matches(pattern, text)`, `regex.escape(text)`. A `regex_match` has `value()`, `start()`, `end()`, `length()`, `group(n)` (0 is the whole match), `has_group(n)`, `group_start(n)`, `group_end(n)`, `groups_array()`.

**Other classes.** `template("Dear {name}")` with `put("name", v)`, `put_int`, `render()` (an unfilled `{day}` stays as written, or `set_strict(true)`); `scanner` (`next()`, `next_int()`, `next_double()`, `next_line()`, `has_next_int()`); `string_joiner(sep, prefix, suffix)` with `add(text)` and `build()`; `string_tokenizer(text, delimiters)` (`has_more_tokens()`, `next_token()`, empty pieces skipped); `string_reader` (a cursor for hand-written parsers: `peek`, `next`, `read_identifier`, `read_digits`, `expect`); `text_table(headers)` with `add_row(string[])`, `align(column, text_table.right)`, `render()`; `text_wrap` (`wrap`, `fill`, `indent`, `dedent`); `text_align` (`left`, `right`, `center`, `fit`); `case_format` (`to_snake`, `to_camel`, `to_pascal`, `to_kebab`, `to_screaming_snake`, `to_title`); `glob` (`glob.matches("*.sharp", "main.sharp")`, `**` crosses folders, `{a,b}`); `text_pattern` (a simple wildcard match); `string_similarity` (`levenshtein`, `jaro_winkler`, `similarity`, `hamming`); `text_diff` (`lines(old, new)`, `unified(...)`, `apply(text, patch)`); `html` (escape and tags), `html_template`, `mime`, `idna`, `unicode_text`, `utf8`, `ascii`, `char_sets`.

```sharp
mod app;

import ( std.text )

def main() {
    r := new regex("(\\d+)-(\\d+)");
    println(r.matches("10-20"));                         // true
    println(r.contains("from 10-20 to 30-40"));          // true
    m := r.find("from 10-20 to 30-40");                  // regex_match?  (null when absent)
    with(m) as hit {
        println(hit.value() + " " + hit.group(1) + " " + hit.start());   // 10-20 10 5
    }
    println(sizeof(r.find_all("from 10-20 to 30-40")));  // 2
    println(r.replace_all("10-20", "\\2-\\1"));          // 20-10
    println(list_of(new regex(",\\s*").split("a, b,c"))); // [a, b, c]
    println(regex.is_match("^a+$", "aaa"));              // true
    println(r.find("nothing here") == null);             // true
    named := new regex("(?<year>\\d+)-(?<mon>\\d+)").find("on 2024-05");
    println(named!!.group(1));                           // 2024

    t := new template("Dear {name}, order {id} ships {day}.");
    t.put("name", "Ada").put_int("id", 1042);
    println(t.render());                                 // Dear Ada, order 1042 ships {day}.

    input := new scanner("width 42 3.5\nsecond line");
    println(input.next());                               // width
    println(input.next_int() + 1);                       // 43
    println(input.next_double());                        // 3.5
    println("[" + input.next_line() + "]");              // []
    println(input.next_line());                          // second line

    j := new string_joiner(", ", "[", "]");
    j.add("a").add("b");
    println(j.build());                                  // [a, b]

    tab := new text_table(new string[] { "item", "qty" });
    tab.align(1, text_table.right);
    tab.add_row(new string[] { "pear", "3" });
    tab.add_row(new string[] { "melon", "12" });
    println(tab.render());

    println(case_format.to_snake("parseHttpRequest"));   // parse_http_request
    println(case_format.to_camel("parse_http_request")); // parseHttpRequest
    println(glob.matches("*.sharp", "main.sharp"));      // true
    println(text_wrap.fill("the quick brown fox jumps", 10));   // the quick / brown fox / jumps (three lines)
    println(string_similarity.levenshtein("kitten", "sitting")); // 3
    println(text_align.right("abc", 7) + "|");           //     abc|
}
```

The table printed:

```
+-------+-----+
| item  | qty |
+-------+-----+
| pear  |   3 |
| melon |  12 |
+-------+-----+
```

(followed by one empty line: `render()` ends with a line end and `println` adds one.) `r.find(...)` returns a nullable `regex_match?`: a plain `if(m != null) { m.value() }` is **error E0722 `m may be null`**; use `with(m) as hit { ... }`, `m!!.value()` or `m?.value()`.

Data formats live in `std.data` (see also the section on data formats): `base64.encode("hello")` is `aGVsbG8=`, `base64.decode(text)`, `hex.encode("AB")` is `4142`, `url_codec.encode("a b&c")` is `a%20b%26c`, `csv.read<t>(file)` makes a list of `t` from a file with a header row (`csv.read<row_item>(f)` filled `name` and `qty` fields), `csv.write<t>(file, items)`, `xml_document`, `toml`, `msgpack`, `cbor`, `proto`, `ini_file`, `env_file`.

### 4.14 `std.util`, `result`, tuples

`import ( std.util )`. Small value types; most are immutable.

| Class | Use |
|---|---|
| `optional<T>` | `optional<string>.of("x")`, `.empty()`, `is_present()`, `is_empty()`, `value()` (throws when empty), `or_else(fallback)`, `or_else_get { }`, `or_null()`, `or_throw(message)`, `if_present { }`, `map { }`, `filter { }`, `or(other)`. `T` must be an object type (`optional<long_ref>`, not `optional<long>`). In new code prefer `T?`. |
| `either<L, R>` | `either<string, long_ref>.left("empty")`, `.right(new long_ref(8080))`, `is_left()`, `is_right()`, `left_value()`, `right_value()`, `left_or(f)`, `right_or(f)`, `swap()`, `map_right { }`, `if_left { }`, `if_right { }`, `to_optional()` |
| `result<T, E>` (module `std`) | `new result<double_ref, string>(value, error_or_null)`: fields `data` and `error : E?`, and `is_success`. A function returns it for "a value or an error description" |
| `lazy<T>` | `new lazy<string>({ -> (string) return build(); })`; `value()` runs the block once, `is_initialized()`, `reset()` |
| `counter` | a number in an object: `increment()`, `decrement()`, `add(n)`, `value` (a field); for a lambda that must count (a lambda cannot assign an outer plain variable) |
| `ref<T>` | a mutable holder: `new ref<string>("")`, `.value`, `replace(v)`, `update { old -> new }`, `swap(other)` |
| `range` | `new range(1, 4)` (1 2 3 4, last included), `new range(10, 1, -3)`, `range.until(0, 3)` (0 1 2), `range.down_to(5, 1)`, `contains(n)`, `size()`, `reversed()`, `stepped(n)`, `sum()`, `to_array()`, loopable |
| `comparator<T>` | `comparator<person>.by_key({ p: person -> (double) return p.age; })`, `by_text`, `reversed()`, `then_by(other)`, `then_by_key`, `then_by_text`, `sort(array_or_list)`, `min_of(array)`, `max_of(array)`; `comparators.strings()`, `comparators.ints()` ... |
| `uuid` | `uuid.random()`, `uuid.parse(text)`, `parse_or_null`, `is_valid(text)`, `to_string()` (36 characters), `==` |
| `ulid` | sortable id: `ulid.random()`, `parse`, `time()` |
| `version` | semantic version: `version.parse("1.9.0")`, `<`, `next_minor()`, `next_major()`, `is_pre_release()` (compares numbers, not text: 1.9.0 < 1.10.0) |
| `data_size` | `data_size.of_gigabytes(2).megabytes()`, `data_size.parse("1.5 GB").bytes()`, units are 1024 apart |
| `preconditions` | `require(cond, message)` (throws `illegal_argument_exception`), `check(cond, message)` (`illegal_state_exception`), `require_not_null`, `require_index(i, size)`, `require_not_empty`, `error(message)`, `todo()` |
| `id_generator` | `new id_generator()`, `next_id()` (1, 2, 3 ...), `new id_generator("T-", 1000).next_text()` |
| `hashing` | `fnv1a(text)`, `crc32(text)`, `djb2`, `adler32`, `combine(a, b)`, `to_hex(n)` (not cryptographic) |
| `bit_flags`, `double_range`, `version_range` | flag sets and ranges |

```sharp
mod app;

import ( std.util, std.collections )

class person {
    name : string;
    age : long;
    person(name: string, age: long) { self->name = name; self->age = age; }
}

def find_user(id: long) : optional<string> {
    if(id == 1) return optional<string>.of("ada");
    return optional<string>.empty();
}

def parse_port(text: string) : either<string, long_ref> {
    if(text.is_empty()) return either<string, long_ref>.left("empty");
    return either<string, long_ref>.right(new long_ref(8080));
}

def divide(a: double, b: double) : result<double_ref, string> {
    if(b == 0) return new result<double_ref, string>(0, "divide by zero");
    return new result<double_ref, string>(a / b, null);
}

def main() {
    println(find_user(7).or_else("nobody"));     // nobody
    found := find_user(1);
    println(found.is_present());                 // true
    println(found.value());                      // ada
    println(parse_port("").is_left());           // true
    println(parse_port("x").right_value());      // 8080

    r := divide(1, 0);
    println(r.is_success);                       // false
    println(r.error ?: "no error");              // divide by zero
    println(divide(6, 3).data);                  // 2

    table := new lazy<string>({ -> (string) println("building"); return "big table"; });
    println(table.value());                      // building, then big table
    println(table.value());                      // big table (the block does not run again)

    foreach(i in new range(1, 4)) print("" + i + " ");   // 1 2 3 4
    println("");
    foreach(i in range.until(0, 3)) print("" + i + " ");  // 0 1 2
    println("");
    println(new range(1, 10).contains(7));       // true

    seen := new counter();
    list_of(1, 2, 3).for_each { seen.increment(); };
    println(seen.value);                         // 3

    longest := new ref<string>("");
    list_of("a", "ccc", "bb").for_each { if(it.size() > longest.value.size()) longest.value = it; };
    println(longest.value);                      // ccc

    try {
        preconditions.require(1 > 2, "one is not more than two");
    } catch(e: illegal_argument_exception) {
        println(e.get_message());                // one is not more than two
    }

    println(uuid.random().to_string()!!.size()); // 36
    println(uuid.parse("123e4567-e89b-42d3-a456-426614174000"));
    println(version.parse("1.9.0") < version.parse("1.10.0"));   // true
    println(version.parse("1.2.3").next_minor());                // 1.3.0
    println(data_size.of_gigabytes(2).megabytes());              // 2048
    println(data_size.parse("1.5 GB").bytes());                  // 1610612736

    people := new person[] { new person("bob", 30), new person("ann", 30), new person("cy", 20) };
    by_age := comparator<person>.by_key({ p: person -> (double) return p.age; });
    by_name := comparator<person>.by_text({ p: person -> (string) return p.name; });
    by_age.then_by(by_name).sort(people);
    foreach(p in people) print(p.name + " ");    // cy ann bob
    println("");
}
```

Notes: `to_string()` of an object returns `string?`, so `x.to_string().size()` is `E0722`; write `x.to_string()!!.size()` or `"" + x`. The `result` class has no `ok`/`err` constructors: you build it with `new result<T, E>(data, error_or_null)`; in new code, prefer returning `T?` or throwing.

### 4.15 Reflection, JSON, serialization

**`@json`** (`import ( std.json )`; the value types are in `std.data`): the compiler writes the JSON functions of an annotated class while the program is compiled (no reflection at run time). The class needs a constructor without parameters (or none written). `to_json()`, `to_json(true)` (pretty), `static from_json(text)`, `to_json_value()`, `static from_json(json_value)`, `static json_schema()`. Field annotations: `@key("name_in_text")`, `@format("dd/MM/yyyy")` (for dates), and rules checked when the object is READ: `@required`, `@min(n)`, `@max(n)`, `@min_length(n)`, `@max_length(n)`, `@pattern("regex")`; a broken rule throws `json_exception`. `@json(strict: true)` also refuses members the class does not have and `null` for a field without `?`. A field may be text, bool, a number, an enum (as its name), another `@json` class, a date or time class of `std.time`, a `list` or `map` of those, each also with `?`. `from_json` makes the object with its parameterless constructor and sets what the text has; fields not in the text keep their constructor values.

**Without annotations** (`std.data`, uses reflection): `json.to<t>(text)` fills a class by field names (`photo_url` also matches `photoUrl`), `json.of(object)` gives text, `json.pretty(object)`, `json.value_of(object)`; `json.parse(text)` gives a `json_value`. **A `json_value`** is a dynamic tree: `doc["name"].as_string()`, `doc["tags"][1]`, `as_long()`, `as_number()`, `as_bool()`, `find("k") : json_value?` (null when absent), `member("k")` (throws), `string_or(name, fallback)`, `long_or`, `number_or`, `bool_or`, `has(name)`, `keys()`, `size()`, `at(i)`, `is_object()`/`is_array()`/..., `json_value.new_object()` with `put_string(name, v)`, `put_number`, `put_bool`, `put(name, json_value)`, `json_value.new_array()` with `add_string` ..., `to_string()` (compact), `to_pretty_string()`. `json_parser.parse(text)` and `json_parser.is_valid(text)`; `json_writer.to_pretty(value)`. The functions of 4.4 work on a `json_value` array.

**`reflect`** (`import ( std.reflect )`): `reflect.of<t>()` or `reflect.of(object)` gives a `class_info` with `name`, `fields() : list<field_info>` (`f.name`, `f.type.name` such as `list<string>`, `read(target)`, `number(target)`, `text(target)`, `write(target, value)`), `functions()`, `function(name)` (`call(target, args ...)`), `constructors()`, `create(...)`, `base_class()`, `interfaces()`, `find<annotation>()`, `values()` for enums; `reflect.create<t>(args)`, `reflect.find("module#class")`, `reflect.on(object)` (an `object_view`: `read("home.city")`, `write("age", 33)`, `to_text()`). Only what the program's code uses stays in the executable: say what you need by name with `reflect.of<t>()` or `reflects<t>()`.

**`std.export`**: `serialize(object) : char_array` turns an object and everything it refers to into bytes (the binary format of the VM, not JSON); `deserialize(bytes.to_string())` builds it again (cast it: `as plain`). The copy is a new object that equals the original field by field, including shared and circular references.

```sharp
mod app;

import ( std.json, std.data, std.export, std.reflect )

@json
class address {
    street : string = "";
    city : string = "";
}

@json
class user {
    @key("user_id") id : long = 0;
    name : string = "";
    tags : list<string> = new list<string>();
    home : address? = null;
    @min(0) age : long = 0;
}

class plain {
    name : string = "";
    count : long = 0;
    tags : list<string> = new list<string>();
}

def main() {
    u := new user();
    u.id = 7;
    u.name = "ana";
    u.tags.add("a");
    u.home = new address();
    u.home!!.city = "Oslo";
    text := u.to_json();
    println(text);
    back := user.from_json(text);
    println(back.name + " " + back.id + " " + back.home!!.city);    // ana 7 Oslo

    try {
        user.from_json("{\"age\": -5}");
    } catch(e: json_exception) {
        println("json_exception: " + e.get_message());
    }

    doc := json.parse("{\"name\": \"Ada\", \"tags\": [\"a\", \"b\"], \"age\": 36}");
    println(doc["name"].as_string());            // Ada
    println(doc["tags"][1].as_string());         // b
    println(doc.long_or("age", 0));              // 36
    println(doc.find("email") == null);          // true
    obj := json_value.new_object();
    obj.put_string("k", "v").put_number("n", 1);
    println(obj);                                // {"k":"v","n":1}

    p := json.to<plain>("{\"name\":\"x\",\"count\":3,\"tags\":[\"t\"]}");
    println(p.name + p.count);                   // x3
    println(json.of(p));                         // {"name":"x","count":3,"tags":["t"]}

    shape := reflect.of<plain>();
    foreach(f in shape.fields()) {
        println(f.name + " : " + f.type.name);
    }

    bytes := serialize(p);
    copy := deserialize(bytes.to_string()) as plain;
    println(copy.name + " " + copy.count);       // x 3
}
```

Output of that program:

```
{"user_id":7,"name":"ana","tags":["a"],"home":{"street":"","city":"Oslo"},"age":0}
ana 7 Oslo
json_exception: `age` must be at least 0: it is -5
Ada
b
36
true
{"k":"v","n":1}
x3
{"name":"x","count":3,"tags":["t"]}
name : string
count : long
tags : list<string>
x 3
```

`u.to_json(true)` writes the same object over several lines with two-space indentation.

### 4.16 Which module do I import for ...?

| I want to ... | Import | Names |
|---|---|---|
| print, read a line, exit | nothing | `println`, `print`, `eprintln`, `read_line`, `console`, `exit` |
| a list, a map, a dictionary | nothing | `list`, `list_of`, `hash_map`, `dictionary`, `flat_hash_map`, `map_of`, `pair` |
| a set, queue, stack, deque, tree map, sorted set, linked list, priority queue | `std.collections` | `hash_set`, `set_of` (no import to call it), `queue`, `stack`, `deque`, `tree_map`, `tree_set`, `linked_list`, `priority_queue`, `linked_hash_map`, `bit_set`, `arrays`, `var_arrays`, `collections` |
| filter / map / sort / group a collection | nothing | `filter`, `map`, `sorted_by`, `group_by`, `fold`, `join` ... (4.4) |
| manipulate text | nothing | the methods of `string`, `string_builder`, `character` |
| regular expressions, templates, tables, wrapping | `std.text` | `regex`, `template`, `scanner`, `text_table`, `text_wrap`, `glob`, `number_format`, `case_format`, `unicode_text` |
| read and write files, paths, temp files | `std.io` | `file`, `path`, `temp_files`, `file_stream` |
| bytes, streams, binary data | `std.io` | `byte_reader`, `byte_writer`, `streams`, `byte_buffer`, `binary_writer`, `binary_reader`, `string_writer`, `string_text_reader` |
| sleep, start a thread | `std.io` | `thread.sleep(ms)`, `thread` (threads are another section) |
| arguments, environment variables, run a program, platform facts, Ctrl+C hooks | `std.system` | `environment`, `process`, `subprocess`, `args_parser`, `platform_info`, `signals`, `program` |
| sqrt, pow, floor, PI, gcd, statistics | `std.math` | and `big_integer`, `big_decimal`, `fraction`, `matrix` |
| dates, times, durations, time zones, stopwatch | `std.time` | `date`, `date_time`, `instant`, `duration`, `zone_id`, `zoned_date_time`, `stopwatch` |
| random numbers | nothing (`rand`, `rand_int`, `rand_range`, `rand_pick`) | `seeded_random` for repeatable sequences |
| optional, either, lazy, range, version, uuid, comparator, data size | `std.util` | |
| JSON for a class, `@json` | `std.json` (and `std.data` for `json_value`, `json`, `json_exception`) | |
| CSV, base64, hex, URL encoding, XML, TOML, MessagePack, CBOR, protobuf, INI, .env | `std.data` | `csv`, `base64`, `hex`, `url_codec`, `xml_document`, `toml`, `msgpack`, `cbor`, `proto`, `ini_file`, `env_file` |
| serialize any object to bytes | `std.export` | `serialize`, `deserialize` |
| look at classes at run time | `std.reflect` | `reflect`, `class_info`, `field_info` |
| tests, mocks, expectations | `std.testing` | another section |
| dependency injection | `std.di` | another section |
| logging, metrics, tracing | `std.log`, `std.metrics`, `std.trace` | |
| HTTP, TCP, sockets, DNS, mail, REST APIs | `std.net`, `std.net.api` | |
| threads, channels, locks, coroutines | `std.io`, `std.sync`, `std.io.coroutines` | |
| hashing, encryption, keys, certificates | `std.crypto`, `std.pki` | |
| compress, zip, tar | `std.compress` | |
| SQL, SQLite | `std.sql`, `std.keystone` | |
| images | `std.image` | |
| windows, widgets, 3D, charts | `std.guikit` and its sub modules | |

### 4.17 Mistakes models make in this library

* Importing nothing and using `hash_set`, `queue`, `file`, `sqrt`, `regex`: each needs its module (4.1); the compiler's error names the import.
* `list<long>.sum()` / `.max()` / `.sorted()`: do not exist. Use `sum_of { it }`, `max_of { it }`, `sorted_by { it }`.
* `foreach(e in hash_map)`: not allowed; use `.entries()`, `.keys()`, `.values()`. `for(x in list)` is also an error; `foreach(x in list)`.
* `map[key]` throws `no_such_element_exception` when the key is missing; `map.at(key)` is `v?`; `map.get_or(key, fallback)` is the safe read.
* `println` of a nullable number, of an array of strings, of a `char` (prints its code): see 4.2.
* `string_builder.append(42)` appends the character `*`; use `append_int(42)` or `append("" + 42)`.
* `"abc".size` (no parentheses) and `arr.size()` (arrays only have `sizeof(arr)`).
* `split` returns an array; `list_of(parts)` makes it a list.
* `regex.find` can return null; `if(m != null) m.value()` is refused: use `with(m) as hit { }`, `m!!` or `m?.`.
* Plain numbers and chars have no members: `x.abs()`, `c.is_letter()` are `E0405`; use `abs(x)`, `character.is_letter(c)`.
* `7 / 2` is `3`; division by zero throws `invalid_operation_exception`.
* Sorting blocks give a `double`: `{ a: long, b: long -> (double) return a - b; }`, and a block for `sum_of`/`sorted_by` must not give an `int_ref` (`it.second.value`).
* `optional<long>` is not allowed (`optional<long_ref>`); prefer `long?`.
* A `Thread` class does not exist: it is `thread` (lower case), in `std.io`.
* Strings are bytes: `size()` of `"café"` is 5; use `unicode_text` for characters as people see them.
* `file` functions throw `io_exception`; check `exists()` first or catch it. `new file("")` throws `nullptr_exception`.

## 5. Dependency injection, mocks and tests

Sharp has dependency injection and a test framework built into the language and the standard library. A class asks for the objects it needs with `inject`; a `component` says how those objects are made (`single` = one for the whole program, `factory` = a new one each time). Tests are declarations (`tests "group" { test "name" { } }`), not classes with annotations; they live in the same files as the code or in a `tests/` folder, and they are compiled only by `sharpc -tests`. Inside a test, `mock<t>()` makes a stand-in for an interface or a class, `given { }` says what a call answers, `verify { }` checks how often a call was made, `subject<t>()` makes the class under test with a mock in every field it injects, and one-line helpers (`test_files()`, `test_time()`, `test_network()` ...) take over the disk, the clock, the network and the rest of the system for the length of one test. Everything below was compiled and run.

Not like JUnit/Kotest/pytest: there is no test class, no `@Test`, no `assert*`, no `main`. Not like Spring/Dagger/Koin: DI is resolved by the COMPILER; a missing definition is a compile error, and nothing can be rewired at run time except through `replaceable` (below).

### 5.1 Dependency injection

#### The forms

| Form | Meaning |
|---|---|
| `component name { ... }` | a set of definitions; `component { ... }` (no name) is the "main" component; several blocks may share it |
| `single { expr }` | one object for the whole program, made the first time it is asked for (not at start-up) |
| `factory { expr }` | a new object every time it is asked for |
| `single("n") { expr }`, `factory("n") { expr }` | the same, found by name (any type: a number, a text, a lambda) |
| `inject x : t;` | field, static field (`static inject x : t;`), global (`inject x : t;` at top level) or local: the value comes from the components |
| `inject(comp) x : t;` | the value comes from that component only |
| `inject x : t?;` | a nullable request is answered by a definition of `t` |
| `get<t>()` | an expression: the object a component provides for type `t` |
| `get<t>(comp)`, `get<t>("n")`, `get<t>("n", comp)`, `get("n", comp)` | by component, by name, by both; the type may be left out only when name AND component are written |
| `get()` inside a `single`/`factory` body | the object for the type the surrounding constructor parameter wants |

Each definition body is ONE expression with no `;`. A definition is found by the type of its expression (its exact type: a definition of `dog` does not answer a request for `animal`). To answer an `inject out : sender;` with a class that implements `sender`, write the interface in the definition: `single { new email_sender() as sender }`. Without `as sender` the compiler stops with "this provides a `email_sender`, not a `sender`" and prints that fix. To test a class that uses `inject`, build it with `subject<notifier>()`: every injected field is a mock (assigning to an `inject` field is E0715).

```sharp
mod app;

import ( std.di )

class database {
    name : string;
    database(n: string) { name = n; println("database " + n + " made"); }
}

class logger { }

class worker {
    db : database;
    label : string;
    worker(d: database, l: string) { db = d; label = l; }
}

component app {
    single { new database("main") }                       // one for the whole program, found by its type
    factory { new logger() }                               // a new one every time it is asked for
    single("port") { 8080 }                                // a number, found by name
    single("greeting") { "hello" }
    factory("worker") { new worker(get(), "w") }           // get() inside a definition: the parameter's type
}

component backup {
    single { new database("backup") }                      // another database, in another component
}

class service {
    inject db : database;                                  // the main component's (app is declared first)
    inject(backup) spare : database;                       // from the named component only
    inject log : logger;

    def show() { println(db.name + " " + spare.name); }
}

def main() {
    s := new service();
    s.show();
    t := new service();
    println(s.db == t.db);               // true: single
    println(s.log == t.log);             // false: factory

    a := get<database>(app);
    b := get<worker>("worker");
    p := get<int>("port");
    g := get<string>("greeting");
    println(a.name + " " + b.label + " " + p + " " + g);
    println(get<database>(backup).name);
}
```

Output (a compiler warning W1013 is printed at build time for `inject db : database;` because two components provide a `database`; the first declared wins; write `inject(app) db : database;` to silence it):

```
database main made
database backup made
main backup
true
false
main w 8080 hello
backup
```

Rules and differences:

- A `single` is lazy: "database main made" is printed when the first `service` is built, not at program start.
- `inject` fields are filled when the object is set up (constructor or `new`), including objects made with the short form `service()` (no `new` needed). A field of a generic class is filled per instance.
- There are only two lifetimes, `single` and `factory`. There is no request scope or session scope in `std.di`; do not invent `scoped`, `@Inject`, `@Component`, `@Singleton`.
- An injected field, static field, global or local is NEVER assigned: `pay = new gateway();` is `E0715`, anywhere (constructor, other function, from outside). Changing the object it holds (`pay.limit = 6;`) is fine.
- Components are searched in the order they are declared; the unnamed `component { }` blocks count as one component.
- `std.di` itself only holds `replaceable` and the machinery behind it; `component`, `single`, `factory`, `inject` and `get` are language words.

Compile errors a model will see (the compiler refuses the program):

| Code | Cause |
|---|---|
| `E0906` | `inject c : cache;` and no component provides a `cache` (also: provided only under a name; named component does not have it) |
| `E0903` | `get<cache>()` with no definition for it (also: only provided under a name; wrong name) |
| `E0902` | `get()` with nothing to say what is wanted (no type, or a name alone, or a component alone) |
| `E0901` | two unnamed definitions of one type in one component, or the same name twice |
| `E0900` | a component name declared twice |
| `E0905` | a definition that provides nothing (`single { nothing() }`, `single { null }`) |
| `E0908` | definitions that need each other in a circle (`engine` needs `car`, `car` needs `engine`), or one that asks for itself. A lambda in a definition may ask later (it asks when called) |
| `E0909` | `inject(nowhere)`: no such component |
| `E0715` | assigning to an injected variable |

A chain in dependency order is fine: `single { new config() }`, `single { new repository(get()) }`, `factory { new service(get()) }`.

#### `replaceable` and `provide`: swapping a definition in a test

Components are tied to their definitions while the program is COMPILED. A test cannot rewire them, unless the definition itself asks "has a test given me a replacement?". That is `replaceable<t>() { ... }` (std.di), written as the value of a `single` or `factory`. In a normal run it just runs its block. In a test, `provide<t>() { return stand_in; };` puts a stand-in in its place for that one test; the real definition is back for the next test.

```sharp
mod app;

import ( std.di, std.testing )

interface clock { def now() : string; }

class system_clock : clock {
    override def now() : string { return "12:00"; }     // `override` is REQUIRED when a class implements an interface function
}

class fixed_clock : clock {
    at : string;
    fixed_clock(t: string) { at = t; }
    override def now() : string { return at; }
}

component app {
    single { replaceable<clock>() { new system_clock() } }
}

class greeter {
    inject time : clock;
    def greet() : string { return "It is " + time.now(); }
}

def main() {
    println(new greeter().greet());                    // It is 12:00
}

tests "greeter" {
    test "the real clock outside provide" {
        expect(new greeter().greet()).should_be("It is 12:00");
    }

    test "the greeting has the time in it" {
        provide<clock>() { return new fixed_clock("09:30"); };
        expect(new greeter().greet()).should_be("It is 09:30");
    }

    test "the stand-in is gone again" {
        expect(new greeter().greet()).should_be("It is 12:00");
    }
}
```

Built with `-tests`: all 3 pass. Built normally it prints `It is 12:00`.

- A definition is asked by the type it is written with: `replaceable<reader>()` and `replaceable<writer>()` are two definitions even when both make a `disk`; `provide<reader>()` replaces only the reader.
- `provide<t>() { ... };` is only valid inside a test (or its `before_each`); written in `before_each` it holds for every test of the group.
- `replacements.forget_kept()` makes a replaceable `single` build a fresh real object on its next request (the real object is otherwise kept across tests).
- Make the EDGES of the program replaceable (clock, files, network, database). `subject<t>()` (5.4) needs no `replaceable` at all.

### 5.2 Tests as declarations

```sharp
mod app;

import ( std.testing )

class basket {
    private items : list<string> = new list<string>();

    def add(item: string) { items.add(item); }
    def count() : long { return items.size(); }

    def take() : string {
        if(count() == 0) { throw new illegal_state_exception("the basket is empty"); }
        last := items.at(count() - 1);
        items.remove_at(count() - 1);
        return last;
    }
}

tests "basket" {
    test "a new basket is empty" {
        b := basket();
        expect(b.count() == 0);
    }

    test "take gives back the last item" {
        b := basket();
        b.add("milk");
        b.add("bread");
        expect(b.take()).should_be("bread");
        expect(b.count() == 1);
    }

    test "an empty basket has nothing to take" {
        b := basket();
        expect_throws<illegal_state_exception>() { b.take(); };
    }
}
```

Output:

```
basket
  ok    a new basket is empty
  ok    take gives back the last item
  ok    an empty basket has nothing to take

all 3 tests passed
```

The words:

| Written | Meaning |
|---|---|
| `tests "name" { ... }` | a group. No parentheses, no `;` after the `}` (a `;` is `E0119`). The name is ONE word of letters, digits and `_` |
| `test "a sentence" { ... }` | one test; the name is a sentence (not empty, no tab or line break, no space at its ends) |
| `before_each { }` / `after_each { }` | in a group: run around every test of the group (and of the groups inside it; the outermost `before_each` first). `after_each` runs also when the test failed |
| `before_all { }` / `after_all { }` | in a group: once, before the first test that runs / when the group closes |
| group variable `log : list<string>;` | a variable written among a group's lines is shared by its tests and is NOT reset between them: assign it in `before_each` |
| `skip_test("why")` | leave the test here; counted as skipped, not failed |
| `fail_test("why")` | fail with your own words |
| `note("text")`, `note("name", value)` | a line printed under the test (value: text, number, bool) |
| `current_test()`, `current_group()`, `find_group("a.b")` | information about the running test/group, including its annotations |
| `test_run.at_end_of_test { ... }` | run this when the current test ends (library authors) |

Not like other frameworks:

- `test` and `tests` are NOT keywords: they start a declaration only directly in front of a string literal. `before_each` etc. are declarations only in front of a `{` inside a group.
- A test is not a function; do not write `def test_x()`, `@Test`, or `class ... : test_case`.
- A test inside another test is `E0105`; a test or group inside a class, function, `if`, `when` or `try` is an error (`E0104`/`E0105`). To skip, call `skip_test("why")` at the start of the test.
- A test or group written outside every group is allowed: loose tests of a file form a group named after the file (`basket_tests.sharp` gives `basket_tests`). Tests may use `std.testing` words anywhere that compiles.
- A test fails when a check does not hold OR when it throws anything. A failed `expect` ends the test at that line; later lines do not run.
- `main` is NOT called in a tests build. A program file may hold `main` and tests together.

#### One test per behaviour; tables of inputs

Use ONE test per behaviour, not one per input value. For a table of inputs, make one test with a name on each check:

```sharp
tests "tables" {
    test "gcd" {
        expect(gcd(12, 18)).named("gcd(12, 18)").should_be(6);
        expect(gcd(7, 5)).named("gcd(7, 5)").should_be(1);
    }
}
```

A test name may be computed ONLY for a `test` inside a loop written directly in a group, with `$` interpolation; every test of such a loop needs it:

```sharp
tests "tables" {
    for(i : long = 0; i < 2; i++) {
        test "row $i" { expect(i < 5); }
    }
}
```

This produced `ok    row 0` and `ok    row 1`. (`test "row " + i { }` is a syntax error: the name is a string literal, possibly with `$`.)

#### Nested groups, set-up and the report

```sharp
tests "lifecycle" {
    log : list<string>;                          // the group's own variable, shared by its tests

    before_all { println("before_all"); }
    before_each { log = new list<string>(); log.add("setup"); }   // a fresh one for every test
    after_each { println("after_each, log has " + log.size()); }
    after_all { println("after_all"); }

    test "first" { expect(log.size()).should_be(1); }

    tests "inner" {
        before_each { log.add("inner setup"); }   // the parent's before_each ran first
        test "second" {
            note("log", log.size());
            expect(log.size()).should_be(2);
        }
    }
}
```

Output (note how the groups are indented, `note` lines are under the test, and `println` from set-up code is plain output between the lines):

```
lifecycle
before_all
after_each, log has 1
  ok    first

  inner
after_each, log has 2
    ok    second
            - log: 2
after_all
```

#### Groups in folders and files

A group name at the top of a file may be dotted: `tests "ui.login" { }` is the group `login` inside the group `ui`, and `ui` must be declared somewhere in the build (`E0942` otherwise), at the top of a file (`E0944`), and not be a file's group of loose tests (`E0943`). Each full name may be declared once in the whole build (`E0941`). A parent's variables are not visible in another file's group. Files run in the order of their paths.

A project (a folder with `settings.json`) keeps its tests in `tests/`:

```
shop/
    settings.json            { "name": "shop", "output": "shop" }
    src/main.sharp           the program (has main)
    tests/basket_tests.sharp tests "basket" { ... }  and a loose test
    tests/ui/login.sharp     tests "ui" { }
    tests/ui/screens.sharp   tests "ui.login" { test "the form shows" { ... } }
```

```
sharpc -P shop                   the PROGRAM: every test declaration is left out
sharpc -P shop -tests -run       build the tests and run them
```

A test file begins with `mod <name>;` and `import ( std.testing, shop )` (the module of the code under test). Run on that project, the output was:

```
basket
  ok    a new basket is empty
  ok    add puts it in

basket_tests
  ok    a loose test is in the group named after the file

ui

  login
    ok    the form shows

all 4 tests passed
RESULT PASS shop (4 tests)
```

A file with test declarations outside the tests folder gets warning `W1047` (they still run); a `main` inside the tests folder is never called (`W1046`). A tests build with no test declaration at all is `E0933`.

### 5.3 Checks: `expect` and friends

`expect(value)` returns an object that knows the value; the next call says what it should be. All are in `std.testing`.

| Call | Holds when |
|---|---|
| `expect(n).should_be(x)` | numbers equal (any number type; compared as a decimal) |
| `expect(n).should_not_be(x)` | not equal |
| `.should_be_above(x)`, `.should_be_below(x)` | `>`, `<` |
| `.should_be_at_least(x)`, `.should_be_at_most(x)` | `>=`, `<=` |
| `.should_be_between(low, high)` | inclusive range |
| `.should_be_near(x, slack)` | within `slack` (for decimals) |
| `expect(s).should_be(t)` / `.should_not_be(t)` | texts equal |
| `.should_be_empty()` / `.should_not_be_empty()` | text |
| `.should_contain(piece)`, `.should_start_with(piece)` | text (there is no `should_end_with`) |
| `expect(list_or_array_or_object).should_be(wanted)` / `.should_not_be(...)` | compared by CONTENT: list/array item by item, object field by field, as deep as it goes (what `json` would write; a `hash_map` inside is not looked into) |
| `.named("words")` | on any of the above: words shown in front of a failure |
| `expect(cond)` | the bool must be true; nothing follows it |
| `expect(cond, "words")` | the same with your own words |
| `expect_true(cond)`, `expect_false(cond)`, `expect_false(cond, "words")` | |
| `expect_same(a, b)` | the very same object (reference equality) |
| `expect_null(x)`, `expect_not_null(x)` | objects and nullable numbers (`long?`, `double?`, `bool?`) |
| `expect_throws<e>() { ... };` | the block must throw an `e` (or a class below it); nothing thrown, or another kind, fails |
| `fail_test("why")`, `skip_test("why")` | |

```sharp
class receipt {
    size : string;
    cost : long;
    receipt(s: string, c: long) { size = s; cost = c; }
}

tests "matchers" {
    test "numbers" {
        expect(3).should_be(3);
        expect(5).should_be_between(1, 10);
        expect(9.99).should_be_near(10.0, 0.05);
        expect(2 + 2).named("two and two").should_be(4);
    }

    test "text" {
        expect("hello world").should_contain("o w");
        expect("hello world").should_start_with("hello");
        expect("").should_be_empty();
    }

    test "yes or no" {
        expect(1 < 2);
        expect(1 + 1 == 2, "arithmetic works");
        expect_false(1 > 2, "one is not above two");
    }

    test "objects" {
        a := new receipt("large", 18);
        expect_same(a, a);
        n : long? = 4;
        expect_not_null(n);
    }

    test "lists and objects by content" {
        expect({ "milk", "bread" }).should_be({ "milk", "bread" });
        expect(new receipt("large", 18)).should_be(new receipt("large", 18));
        expect(new receipt("large", 18)).should_not_be(new receipt("large", 19));
    }

    test "exceptions" {
        expect_throws<illegal_state_exception>() { throw new illegal_state_exception("no"); };
    }
}
```

All pass. Mistakes:

- `expect(some_bool).should_be(false)` does NOT compile (`E0405`: a bool has no `should_be`). Use `expect_false(b)` / `expect_true(b)` / `expect(b)`.
- `expect(a == b)` on two lists or two objects asks whether they are the SAME object. Use `expect(a).should_be(b)` to compare contents.
- `expect_throws<e>() { ... };` needs the `()` before the block and a `;` after it.
- Do not write `assert...`, `assertEquals(expected, actual)`; there are none.

What failures look like (each test shown with its line, the failing check's text, and where):

```
failures
  FAIL  a number
        expected 3
        but was  2
        at prog.sharp, line 12
  FAIL  text
        expected "abd"
        but was  "abc"
  FAIL  a list
        expected ["a","b","x"]
        but was  ["a","b","c"]
        they differ at [2]: expected "x", but was "c"
  FAIL  an object
        expected {"size":"l","cost":19}
        but was  {"size":"l","cost":18}
        they differ at cost: expected 19, but was 18
  FAIL  nothing thrown
        expected the block to throw an exception
        but it threw nothing
  FAIL  an exception that was not expected
        Unhandled exception in this test (most recent call last):
        	Source "prog.sharp", line 19, in ...
        illegal_state_exception: boom
  skip  skipped   (not on this system)

failed:
  failures > a number
  ...

9 failed, 0 passed (9 tests), 1 skipped
RESULT FAIL prog (9 of 9 tests failed)
```

(The `at ...` lines and some blocks are shortened here.) `expect(n == 100)` with two non-constant numbers, bools or texts shows both sides: `expected left == right` / `left:   4` / `right:  100`. With constant operands, or any other bool, it can only say `expected true` / `but was  false`.

### 5.4 Mocks

`mock<t>()` makes a stand-in for the interface or class `t`. The compiler writes the class; there is nothing to declare. Mocks work ONLY inside tests (in a test, or in a group's own lines/`before_each`); in the program's own code they throw `illegal_state_exception`.

```sharp
mod app;

import ( std.testing )

interface mailer {
    def send(to: string, message: string) : bool;
}

def welcome(mail: mailer, name: string) : string {
    if(mail.send(name, "Welcome, $name!")) { return "sent"; }
    return "not sent";
}

tests "signing_up" {
    test "a new member gets one welcome" {
        mail := mock<mailer>();
        given { mail.send("ada", any_text()); }.returns(true);

        expect(welcome(mail, "ada")).should_be("sent");
        verify { mail.send("ada", "Welcome, ada!"); }.once();
    }
}
```

Output: `ok    a new member gets one welcome`, `all 1 tests passed`.

#### What an unset-up call answers

A function nobody set up still works: it records the call and returns `0`, `false`, `""`, an empty list or map, `null` for a nullable type, nothing for no result. A function that must return some OTHER object (a `person`) has no harmless answer: calling it without a `given` FAILS the test with:

```
the mock's `owner(...)` was called, and nothing says what it gives back
it returns a person, which has no harmless default
set it up first:  given { the_mock.owner(...); }.returns(<a person>);
```

#### `given { ONE CALL }`

The block must make exactly ONE call on a mock (real call syntax: the compiler checks names and argument types). Inside it the mock does not act; it only notes which call. Other code in the block (building an argument) is fine. When several `given`s fit a call, the one written LAST wins.

| Written | Effect |
|---|---|
| `.returns(value)` | number, bool, text, or object |
| `.throws(exception_object)` | the call throws it |
| `.with_any_arguments()` | in front of `returns`/`throws`/`does`: ignore the arguments in the block |
| `.does { ... }` | run the block at each call (functions with no result); `it` is the call |
| `.returns_integer { ... }`, `.returns_decimal`, `.returns_text`, `.returns_bool`, `.returns_object` | work the answer out at the call; `it` is the call |
| `any_text()` | in an argument position: any text |
| `any_number()` | in an argument position: ANY number (whole numbers compared as whole). Must stand as the argument itself, once for each number argument |

`it` has `it.integer_at(i)`, `it.decimal_at(i)`, `it.text_at(i)`, `it.bool_at(i)`, `it.object_at(i)`, `it.count()`.

```sharp
interface store {
    def find(name: string) : long;
    def save(name: string, count: long);
    def load() : string;
    def names() : list<string>;
}

tests "mocks" {
    test "nothing set up answers 0, empty text, empty list" {
        s := mock<store>();
        expect(s.find("milk")).should_be(0);
        expect(s.load()).should_be("");
        expect(s.names().size()).should_be(0);
    }

    test "returns, per argument and for any" {
        s := mock<store>();
        given { s.find("milk"); }.returns(5);
        given { s.find(any_text()); }.returns(1);        // the one written last wins
        given { s.find("milk"); }.returns(7);
        expect(s.find("milk")).should_be(7);
        expect(s.find("eggs")).should_be(1);
    }

    test "throws" {
        s := mock<store>();
        given { s.save(any_text(), any_number()); }.throws(new io_exception("disk is full"));
        expect_throws<io_exception>() { s.save("a", 3); };
        given { s.save("x", 0); }.with_any_arguments().throws(new illegal_state_exception("closed"));
        expect_throws<illegal_state_exception>() { s.save("zzz", 99); };
    }

    test "does and returns_integer: a fake that remembers" {
        s := mock<store>();
        shelf := new hash_map<string, long>();
        given { s.save(any_text(), any_number()); }.does { shelf.put(it.text_at(0), it.integer_at(1)); };
        given { s.find(any_text()); }.returns_integer { return shelf.get_or(it.text_at(0), 0); };
        s.save("tea", 4);
        expect(s.find("tea")).should_be(4);
        expect(s.find("coffee")).should_be(0);
        given { s.load(); }.returns_text { return "loaded"; };
        expect(s.load()).should_be("loaded");
    }
}
```

(The file imports `std.testing` and `std.io`; all four pass.)

#### `verify { ONE CALL }`

| Written | Holds when the call (arguments compared as in `given`) was made |
|---|---|
| `.once()` | exactly once |
| `.times(n)` | exactly n times |
| `.never()` | never |
| `.at_least(n)` | n or more times |
| `.with_any_arguments()` | (before the count) with any arguments |
| `verify_order { a.x(); }.then { b.y(); }.then { a.z(); };` | in this order; other calls may lie between; mocks may differ |
| `verify_nothing_else(mock)` | no call was made that no `verify` covered |

```sharp
    test "verify" {
        s := mock<store>();
        s.save("a", 1);
        s.save("a", 1);
        s.save("b", 2);
        verify { s.save("a", 1); }.times(2);
        verify { s.save("b", 2); }.once();
        verify { s.save("c", 3); }.never();
        verify { s.save("a", 1); }.at_least(1);
        verify { s.save(any_text(), any_number()); }.times(3);
        verify { s.save("a", 1); }.with_any_arguments().times(3);
    }

    test "order across mocks" {
        d := mock<door>();
        a := mock<alarm>();
        d.unlock();
        a.off();
        d.open();
        verify_order { d.unlock(); }.then { a.off(); }.then { d.open(); };
    }
```

(with `interface door { def unlock(); def open(); }` and `interface alarm { def off(); }`; both pass.) Failure messages:

```
FAIL  verify never made
      expected save("a") to be called once
      but it was called 0 time(s)
      the mock was asked: nothing was called
FAIL  verify too often
      expected save("a") to be called once
      but it was called 2 time(s)
      the mock was asked: save("a"), save("a")
FAIL  nothing else
      expected nothing else to be asked of the mock
      but it was also asked: save("zz")
```

#### Mocking a class

`mock<printer>()` of an ordinary class makes a class BELOW it that stands in for every function that outside code can call. The object is made WITHOUT the class's constructor: nothing of the class runs (no output, nothing it injects is built), fields hold 0/null. `static` functions, operators and property getters/setters are NOT stood in for and run as written. A function with its own type parameters (`def pick<t>()`) cannot be mocked (the compiler says so). A generic type is mocked with arguments: `mock<store<order>>()`.

```sharp
mod app;

import ( std.testing )

class printer {
    printer() { println("warming up the printer"); }

    def print(page: string) : bool {
        println("printing $page");
        return true;
    }
}

def report(out: printer) : string {
    if(out.print("sales")) { return "printed"; }
    return "out of paper";
}

tests "report" {
    test "the page is printed" {
        out := mock<printer>();
        given { out.print("sales"); }.returns(true);

        expect(report(out)).should_be("printed");
    }

    test "the printer is out of paper" {
        out := mock<printer>();             // print(...) answers false until told otherwise

        expect(report(out)).should_be("out of paper");
        verify { out.print("sales"); }.once();
    }
}
```

Output: both `ok`, and neither "warming up the printer" nor "printing sales" is printed.

#### `subject<t>(args)`: the class under test

`subject<t>(constructor arguments)` makes a `t` with its REAL constructor and every field it `inject`s starts as its own mock (every field has its own, also two fields of one type). No `mock<>()` per field, no `provide`, and the component's definitions need not be `replaceable`. The field itself is the handle in `given`/`verify`.

```sharp
mod app;

import ( std.testing, std.di )

class payment_gateway {
    def charge(amount: long) : bool { return true; }     // talks to the bank
}

class mailer {
    def receipt(to: string, amount: long) { }             // sends a mail
}

class checkout {
    inject gateway : payment_gateway;
    inject mail : mailer;

    def sell(to: string, amount: long) : bool {
        if(!gateway.charge(amount)) { return false; }
        mail.receipt(to, amount);
        return true;
    }
}

component app {
    factory { new payment_gateway() }
    factory { new mailer() }
}

tests "checkout" {
    test "a sale that is paid sends a receipt" {
        desk := subject<checkout>();                    // gateway and mail are mocks
        given { desk.gateway.charge(30); }.returns(true);

        expect_true(desk.sell("ada", 30));
        verify { desk.mail.receipt("ada", 30); }.once();
    }

    test "a payment that fails sends nothing" {
        desk := subject<checkout>();                    // charge(...) answers false until told otherwise

        expect_false(desk.sell("ada", 30));
        verify { desk.mail.receipt("ada", 30); }.never();
    }
}
```

Output: both `ok`, `all 2 tests passed`.

- A `private inject` field is mocked too, but the test cannot name it: `mocked<wheel_set>(c)` (by type) or `mocked<wheel_set>(c, "rear")` (by type and field name) returns the mock:

```sharp
class wheel_set {
    def grip() : double { println("real grip"); return 1.0; }
}

class car {
    inject front : wheel_set;
    private inject rear : wheel_set;
    colour : string;
    car(c: string) { colour = c; }
    def corner() : bool { return front.grip() > 0.5 && rear.grip() > 0.5; }
}

component garage {
    factory { new wheel_set() }
}

tests "subject" {
    test "private field by type and by name" {
        c := subject<car>("blue");                          // the constructor argument
        given { c.front.grip(); }.returns(0.9);
        given { mocked<wheel_set>(c, "rear").grip(); }.returns(0.2);
        expect_false(c.corner());
        expect(c.colour).should_be("blue");
        verify { mocked<wheel_set>(c, "rear").grip(); }.once();
    }

    test "an ordinary car is made from the component" {
        c := car("red");              // NOT a subject: its fields are the real wheel_sets, "real grip" is printed
        expect(c.corner());
    }
}
```

Both pass. Not mocked in a subject: values (every type of module `std`: text, number classes, `list`, `hash_map`), enums, arrays and function values; they keep what the component gives.

### 5.5 Taking over the system for one test

A line in a test (or in `before_each`, for the whole group) replaces a part of the outside world until the test ends. The program's own code does not change: it still calls `new file(...)`, `utc_mills()`, `rand_int(...)`, `environment.value(...)`, `process.run(...)`, `http_service`. Calling these outside a test throws `illegal_state_exception`. A thing the test said nothing about (a command, an HTTP route) FAILS the test.

| Call | What the program gets | Object returned (use it to set up and look) |
|---|---|---|
| `test_files()` | every `file` lives in memory; nothing touches the disk | `.put(path, text)`, `.text(path)`, `.has(path)`, `.has_folder(path)`, `.paths()`, `.put_folder(path)`, `.fail_writes()`, `.fail_reads()` (reads give nothing), `.stop_failing()` |
| `test_time()` / `test_time(mills)` | the time is 2000-01-01T00:00:00Z (or `mills`) and stands still; `thread sleep`, coroutine `delay` and retry waits end at once and move the time | `.set_mills(ms)`, `.advance_mills/seconds/minutes/hours/days(n)`, `.sleeps()` (every sleep written down); `wait_for_delays(n)` waits until n coroutines are in a `delay` |
| `test_random()`, `test_random(value)`, `test_random({ 1, 2, 3 })` | `rand_int` etc. give the test's numbers | `.always(v)`, `.sequence(...)`, `.asked()` |
| `test_environment()` | only the variables the test sets | `.put(name, value)`, `.inherit()`, `.names()` |
| `test_programs()` | a command run to its end (`process.run`) is answered, nothing is started | `.command("line").prints(text).prints_error(text).exits(code)`, `.commands_starting("git")`, `.any_other()`, `.ran()`, `.was_run(cmd)`, `.input_of(cmd)` |
| `test_network()` | no request leaves the program; the test plays the servers | `.server(url)` then `.GET/.POST/.PUT/.PATCH/.DELETE(route) { it.request..., it.respond... }`, `.socket(route)`, `.tcp(host, port)`, `.udp(host, port)`, `.offline()`, `.online()`, `.requests()`, `.last()` |
| `test_console()` | what `println`/`eprintln` print is kept; `read_line()` reads what the test gave | `.out_text()`, `.err_text()`, `.out_lines()`, `.err_lines()`, `.input(text)`, `.clear()` |

Also in `std.testing` (listed in its documentation; not run for this guide): `test_signals()` (Ctrl+C when the test says so), `test_processes()` (`@child_process` classes run inside the test), `test_ipc()`, `test_dispatchers()` (`io()`/`default_pool()` hold their work until the test runs it), `test_keystone()` (Keystone databases in memory).

```sharp
mod app;

import ( std.testing, std.io, std.time )

// the program: it reads the clock and writes a file
def write_diary(words: string) {
    new file("diary.txt").append_line("${date_time.now().year()}: $words");
}

tests "diary" {
    test "a line starts with the year" {
        files := test_files();                  // every file lives in memory
        test_time(1764547200000);               // the time stands still: 1 December 2025

        write_diary("first snow");

        expect(files.text("diary.txt")).should_be("2025: first snow\n");
    }

    test "a full disk" {
        files := test_files();
        files.fail_writes();

        expect_throws<io_exception>() { write_diary("lost"); };
    }
}
```

Output: both `ok`.

```sharp
mod app;

import ( std.testing, std.system )

// the program: dice, an environment variable, another program
def roll_two() : long { return rand_int(1, 6) + rand_int(1, 6); }

def home() : string { return environment.value_or("HOME", "nowhere"); }

def branch() : string { return process.run("git branch --show-current").output(); }

tests "system" {
    test "two sixes" {
        test_random({ 6, 6 });
        expect(roll_two() == 12);
    }

    test "home is what the test says" {
        vars := test_environment();
        expect(home()).should_be("nowhere");

        vars.put("HOME", "/home/ada");
        expect(home()).should_be("/home/ada");
    }

    test "git is not started" {
        programs := test_programs();
        programs.command("git branch --show-current").prints("develop").exits(0);

        expect(branch()).should_be("develop");
    }
}
```

Output: all three `ok`.

```sharp
mod app;

import ( std.testing, std.net )

class rate { value : double = 0; }

// the program: it asks a server
class exchange_rates base http_service {
    exchange_rates() { base_url("https://api.rates.example"); }

    def euro() : double { return GET<rate>("/latest/{code}") { path("code", "EUR"); }.value; }
}

tests "rates" {
    test "the rate comes from the server" {
        net := test_network();                  // no request leaves the program
        hub := net.server("https://api.rates.example");
        hub.GET("/latest/{code}") {
            note("asked for", it.request.path("code"));
            answer := new rate();
            answer.value = 1.08;
            it.respond.json(answer);
        };

        expect(new exchange_rates().euro() == 1.08);
        expect(net.requests().size() == 1);
    }

    test "no network" {
        test_network().offline();

        expect_throws<http_exception>() { new exchange_rates().euro(); };
    }
}
```

Output:

```
rates
  ok    the rate comes from the server
          - asked for: EUR
  ok    no network
```

Console, time and more, all verified:

```sharp
def run_tool(args: list<string>) {
    if(args.size() == 0) { eprintln("usage: tool <name>"); return; }
    println("hello " + args.at(0));
    answer := read_line();
    println("you said " + answer);
}

tests "system" {
    test "console" {
        con := test_console();
        con.input("yes\n");
        run_tool({ "ada" });
        expect(con.out_lines()).should_be({ "hello ada", "you said yes" });
        run_tool(new list<string>());
        expect(con.err_text()).should_contain("usage");
    }

    test "time" {
        clock := test_time();                       // starts at 2000-01-01T00:00:00Z
        expect(utc_mills()).should_be(946684800000);
        clock.advance_minutes(5);
        expect(utc_mills()).should_be(946684800000 + 300000);
        clock.set_mills(1764547200000);
        expect(date_time.now().year()).should_be(2025);
    }

    test "files" {
        files := test_files();
        files.put("in.txt", "one\ntwo\n");
        expect(files.has("in.txt"));
        new file("out.txt").append_line("hi");
        expect(files.text("out.txt")).should_be("hi\n");
        expect(files.paths().size()).should_be(2);
    }

    test "programs" {
        programs := test_programs();
        programs.command("git status").prints("clean").exits(0);
        expect(process.run("git status").output()).should_be("clean");
        expect(programs.was_run("git status"));
    }
}
```

(imports: `std.testing, std.io, std.time, std.system`; all pass.) The mock disk behaves like a real one where it says no: writing into a folder that does not exist fails (make it with `file.mkdirs()` or `files.put_folder`); the folder a relative path starts from is `/memory`.

### 5.6 Flaky, slow and skipped tests

```sharp
tests "lifecycle" {
    tests "inner" {
        @flaky(2)
        test "an unreliable one" {
            fail_test("still failing");
        }
    }

    @slow("pretends to be slow")
    test "a slow one" { expect(true); }
}
```

- `@flaky` (or `@flaky(n)`: n MORE tries after a failure; each try is the whole test with the group's `before_each`/`after_each`) on a test or a group (a group makes every test in it and in groups inside it flaky; the nearest annotation decides the tries). A flaky test that fails is printed and counted apart, and the run still PASSES. Output of the file above:

```
    flaky an unreliable one   (failed all 3 tries: not counted)
            - try 1 of 3 failed: still failing
            - try 2 of 3 failed: still failing
        still failing

flaky tests that failed (not counted as failures):
  lifecycle.inner > an unreliable one

all 3 tests passed, 1 flaky failed
RESULT PASS prog (3 tests, 1 flaky failed)
```

- `@slow("why")` on a test or group: run normally, but left out of a FAST run (`-test-fast` argument or `SHARP_TEST_FAST=1`), shown as skipped and counted: `all 2 tests passed, 1 skipped as slow, 1 flaky failed`. Tag by measured time, not by feeling.
- `skip_test("why")` at the start of a test (`if(!on_windows()) { skip_test("only Windows has a tray"); }`); written among the lines of a group, it skips the rest of the group. Output: `skip  skipped   (not on this system)`.

### 5.7 Building and running tests, the output format

```
sharpc -tests a.sharp b.sharp -o t     build the tests declared in these files (and what they use) into the program `t`
sharp t                                run it
sharpc -P shop -tests -run             a project: build its src/ and tests/ together, then run
sharpc -P shop                         the project's PROGRAM: every `tests`/`test` is left out as if never written
```

- Only `-tests` builds collect test declarations. In any other build they are left out (not analysed). A normal build of a file with no `main` and only tests is `E0975` ("no main", with a note that declarations were left out).
- A tests build has no `main`: the compiler writes the entry point. Any `main` you wrote is just a function.
- The test program's arguments (given to the built program, e.g. `sharp t -only-failures`):

| Argument | Effect |
|---|---|
| `-only-failures` | print nothing for passing tests; failures, notes of failed tests and the summary only |
| `-test-only <which>` | run part: a group by name (with every group inside it; dotted `shop.basket`, or the END of its name such as `basket`) or one test as `"group > test sentence"`. May be repeated. The summary says only a part was run. A name that fits nothing (or several groups) FAILS the run: `-test-only: no such group or test:` ... `RESULT FAIL prog (0 tests run, none failed: a -test-only name fit no group or test, or several)` |
| `-test-fast` | leave out `@slow` tests (also `SHARP_TEST_FAST=1`) |

Output format, line by line:

```
basket                       a group: its full name at the left, nested groups indented
  ok    a new basket is empty    a passed test
  FAIL  the name                 a failed test, then the message, then `at <file>, line N`
  skip  the name   (why)         skipped (skip_test, or a slow test in a fast run)
  flaky the name   (...)         a flaky test that failed
          - a note line          note(...) lines and flaky try lines, under the test

failed:                      only when something failed: the full names, `group > test`
  basket > the name

all 3 tests passed           or: 2 failed, 5 passed (7 tests)  (`, 1 skipped` / `, 1 skipped as slow` / `, 1 flaky failed` may follow)
RESULT PASS prog (3 tests)   the LAST line: RESULT PASS|FAIL <name> (<n> tests)  or  (<k> of <n> tests failed)
```

The process exit code is 0 when every test passed (flaky failures and skips do not count), 1 otherwise. Output the program prints itself (a `println` in a `before_all`, in a test, or in code under test) is mixed into the report as plain lines where it happens.

### 5.8 How to write tests for the program (rules a model should follow)

- Put each behaviour in ONE test; a table of inputs is one test with `.named("...")` on each check (or computed names in a loop in a group, 5.2). Do not make a test per input value.
- Each test builds what it needs from scratch (`before_each` for shared set-up); tests must not depend on order. A group variable is shared and is not reset: assign it in `before_each`.
- Check behaviour with `expect(...)`; check collaborators with `mock<t>()` + `verify`; test a class that injects with `subject<t>()`.
- Make edges replaceable (`replaceable<t>() { ... }`), or take the system over with `test_files()`, `test_time()`, `test_network()` etc.; do not hit the real disk, clock or network in a test.
- A regression test is named after the bug and stays.

## 6. Concurrency

Sharp has four layers: operating-system **threads** (`std.io`), lightweight **fibers** that run on a thread, **coroutines** (`std.io.coroutines`: fibers with a parent/child structure, cancellation and a dispatcher), and **primitives** that work from both threads and coroutines (`lock`, atomics, `mutex`, `semaphore`, `channel`, and everything in `std.sync`). This section covers each layer with verified programs: threads, `lock` and atomics, coroutines and scopes, channels, `@async`, the `std.sync` toolbox, `synced_list`, schedulers and cron (`std.schedule`), retries and circuit breakers (`std.resilience`), cancellation, testing concurrent code, the rules for sharing data and how to find a deadlock. Not like Java, Kotlin or C#: there is no `async`/`await` keyword and no `synchronized` keyword. An "async call" is a `deferred { }` block (or the `@async` annotation) that you wait for with `.await()`; mutual exclusion is the statement `lock(obj) { }`.

### 6.1 Which tool for what

| You want | Use |
|---|---|
| a function running beside the program on an OS thread | `thread.start { ... }` then `.join()` |
| many light tasks, structured, cancellable | `launch { }`, `deferred { }`, `run_blocking { }`, `coroutine_scope { }` |
| a value computed beside the program | `deferred { return x; }` then `.await()` |
| a counter or flag changed by many threads | `atomic_int`, `atomic_bool`, `atomic_decimal`, `atomic_ref<t>` |
| a few instructions kept exclusive | `lock(obj) { ... }` |
| exclusion held across `delay` or channel waits | `mutex` (coroutines), `rw_lock`, `keyed_mutex` |
| limit how many run at once | `semaphore`, `bulkhead`, `error_group.set_limit`, `object_pool.bounded` |
| send values between coroutines or threads | `channel<long_ref>` / `channel<string>`, `produce<t>.start` |
| wait for N things | `wait_group`, `count_down_latch`, `cyclic_barrier`, `event` |
| wait for the first of several things | `selector` with `select_channel` |
| run something later or regularly | `std.schedule` (`scheduler`, `cron_expression`, `@jobs`) |
| try again / stop calling a failing service | `std.resilience` (`retry`, `circuit_breaker`, `bulkhead`, `timeout_guard`, `hedge`) |

Imports: `std.io` (thread, atomics), `std.io.coroutines` (launch, deferred, delay, scopes, dispatchers), `std.io.coroutines.channels` (channel, produce), `std.io.coroutines.sync` (mutex, semaphore), `std.sync` (the rest), `std.schedule`, `std.resilience`, `std.time` (clocks), `std.testing`.

### 6.2 Threads

A thread runs a function beside the rest of the program. The long form takes a name and a function of type `(object[])(int)` (takes an argument array, returns an exit code); the short form `thread.start { }` takes a block. `join()` waits for the thread.

This is `examples/thread.sharp`. It runs a named function, a block, and a thread that dies with an exception that goes to an `uncaught_exception_handler`:

```sharp
mod main;

import (
    std.io
)

// called when a thread ends with an exception nobody caught
class report_it : uncaught_exception_handler {
    override def uncaught_exception(err: throwable) {
        println("a thread failed: " + err.get_message());
    }
}

def greet(args: object[]) : int {
    println("hello from a thread");
    return 0;
}

def fail(args: object[]) : int {
    throw new error("something went wrong");
}

/**
 * Threads: a function run beside the rest of the program. join() waits for
 * one to finish. (For most background work coroutines are lighter: see
 * coroutines.sharp.)
 */
def main() {
    first := new thread("greeter", greet);
    first.start();
    first.join();

    // a thread can be given a block instead of a named function
    second := new thread("block", { args -> (int)
        println("hello from a block");
        return 0;
    });
    second.start();
    second.join();

    // an exception that leaves a thread goes to its handler
    third := new thread("failing", fail);
    third.set_exception_handler(new report_it());
    third.start();
    third.join();

    println("all three are done");
}
```

Output:

```
hello from a thread
hello from a block
a thread failed: something went wrong
all three are done
```

The short form and `lock`: four threads add to one shared object. The same program shows that a variable declared inside a loop body is a fresh variable per round (`square`), also inside blocks run by another fiber:

```sharp
mod main;

import (
    std.io,
    std.io.coroutines
)

class counter {
    value : long = 0;
}

def main() {
    // thread.start with a block, and lock
    total := new counter();
    workers := new list<thread>();
    for(i : long = 0; i < 4; i++) {
        workers.add(thread.start(name: "worker") {
            for(n : long = 0; n < 1000; n++) {
                lock(total) { total.value++; }
            }
        });
    }
    foreach(w in workers) { w.join(); }
    println("total = " + total.value);

    // loop variable captured in a loop
    results := new list<long>();
    run_blocking({ ->
        jobs := new list<job>();
        for(i : long = 0; i < 3; i++) {
            square := i * i;
            jobs.add(launch({ -> delay(10); lock(results) { results.add(square); } }));
        }
        join_all(jobs);
    });
    results.sort({ a: long, b: long -> (double) return a - b; });
    println("squares = " + results);
}
```

Output:

```
total = 4000
squares = [0, 1, 4]
```

Thread API (class `thread`, `std.io`):

| Call | Meaning |
|---|---|
| `new thread(name, main)` | `main` is `(object[])(int)`; also `(name, daemon: long, main)`, `(name, main, stack_size)`, `(name, main, group)` and combinations |
| `t.start()` / `t.start(args: object[]?)` | start it; `args` arrive as the function's parameter; returns a `thread_result` (`result_ok`) |
| `thread.start(name: "thread", daemon: false) { block }` | make and start a thread running the block (static); the thread is returned; exit code 0 |
| `t.join()` | wait until it ended |
| `t.set_exception_handler(h)` | `h` implements `uncaught_exception_handler` (`override def uncaught_exception(err: throwable)`) |
| `t.get_name()`, `get_id()`, `is_started()`, `is_exited()`, `is_active()`, `is_daemon()`, `get_exit_code()` | state |
| `thread.current()`, `thread.yield()`, `thread.exit(code)` | statics |
| `thread.sleep(ms)` / `thread.sleep(duration)` | block the calling thread (in a test with `test_time()` it only moves the test clock) |
| `t.interrupt()` | kills the thread; it is not a cooperative flag like Java's |
| `t.suspend()` / `t.unsuspend()` | pause and resume a thread |
| `t.set_priority(min_priority \| norm_priority \| max_priority)` | |

Rules and traps for threads:

- Not like Java: when `main` returns the program ends, even if a non-daemon thread is still running (verified with a thread that was sleeping: it never printed). `join()` every thread you need to finish.
- Not like Java: `interrupt()` stops the thread; it does not ask. To ask a coroutine to stop use `job.cancel()` (6.5).
- A plain string literal put straight into an `object[]` argument array is stored as raw characters, not a `string` object; assign it to a `: string` variable first. Better: capture variables in a `thread.start { }` block.
- `single` is a reserved word (using it as a variable name is a compile error). Pick another name.
- A thread is an OS thread. For most background work coroutines are lighter.

### 6.3 Sharing data: `lock`, atomics and the rules

Rules for any data used by more than one thread or coroutine:

1. Plain fields and variables are NOT atomic. `count++` from two threads can lose updates. Protect with `lock`, or use an atomic.
2. `lock(obj) { ... }` is a statement; any object can be the lock. The same fiber may enter a lock it already holds (it is free again when the outermost block ends). An exception that leaves the block releases the lock, and so do `return`, `break` and `continue`; an exception caught inside the block does not.
3. Keep `lock` blocks to a few instructions. Do NOT `delay`, wait on a channel, join, or call unknown code inside `lock(obj)`: the fiber keeps everybody else out while it sleeps. For exclusion across waits use `mutex` (6.5).
4. Two thread-safe calls in a row are not atomic (`if(!m.contains_key(k)) m.put(k, v)` is a race). Use the single combined call (`put_if_absent`, `compute`, `compare_and_set`, `update`).
5. A block handed to another thread or coroutine sees the variables around it, including numbers. A variable declared inside a loop body is new in every round, so `mine := i * 10;` inside the loop is a per-round value (verified below on the default pool). A captured outer variable that a coroutine changes is changed for the caller too.
6. Hand results back through objects, atomics or channels, and read them after `join()` / `wait()`.

Rule 5, verified (coroutines on the default pool each saw their own value; three coroutines changed a captured local):

```sharp
mod main;

import (
    std.io,
    std.io.coroutines,
    std.sync
)

def main() {
    seen := new list<long>();
    group := new wait_group();
    for(i : long = 0; i < 5; i++) {
        mine := i * 10;
        group.go({ -> delay(20); lock(seen) { seen.add(mine); } });
    }
    group.wait();
    seen.sort({ a: long, b: long -> (double) return a - b; });
    println("each coroutine saw its own value: " + seen);

    shared := 0;
    for(i : long = 0; i < 3; i++) {
        launch({ -> delay(5); shared = shared + 1; });
    }
    delay(50);
    println("an outer local changed by the coroutines: " + shared);
}
```

Output:

```
each coroutine saw its own value: [0, 10, 20, 30, 40]
an outer local changed by the coroutines: 3
```

#### Atomics

`atomic_int` (a `long`), `atomic_decimal` (a `double`), `atomic_bool`, `atomic_ref<t>` (an object reference). Every call is one step no other thread can get into; no lock is taken.

| Call | Gives |
|---|---|
| `read()`, `write(v)` | the value / nothing |
| `exchange(v)` | the value from BEFORE |
| `compare_and_set(expected, v)` | `bool`: true when it was `expected` and is now `v` (references compared by identity) |
| `update { it * 2 }` | the NEW value; the block may run again if another thread changed the value meanwhile, so it must only compute |
| `add(n)`, `subtract(n)`, `increment()`, `decrement()` | the NEW value (numbers) |
| `raise_to(n)`, `lower_to(n)` | the NEW value: at least / at most `n` (numbers) |
| `toggle()` | the new value (`atomic_bool`) |

One rule for results: `exchange` gives the old value, every other changing call gives the new value. The operators `++ -- += -= == != < <= > >=`, `=` (a write) and `!flag` work on them. A declaration may take the value: `busy : atomic_bool = false;`.

`examples/atomic.sharp`:

```sharp
mod main;

import (
    std.io
)

count := new atomic_int();              // a number several threads may change at once

def count_up(args: object[]) : int {
    for(i : double = 0; i < 1000; i++) {
        count.increment();
    }
    return 0;
}

/**
 * Two threads add to the same number. With a plain number some additions
 * would be lost; an atomic_int makes each one whole, without a lock. (There
 * are atomic_decimal and atomic_bool too, and atomic_ref<t> for an object.)
 */
def main() {
    first := new thread("counter 1", count_up);
    second := new thread("counter 2", count_up);
    first.start();
    second.start();
    first.join();
    second.join();
    println("count = " + count.read());    // always 2000
}
```

Output: `count = 2000`

What each call returns:

```sharp
mod main;

import (
    std.io
)

class box {
    value : long = 0;
}

total := new atomic_int();
latest := new atomic_ref<box>(new box());
busy : atomic_bool = false;

def main() {
    println("increment gives the NEW value: " + total.increment());
    println("add gives the NEW value: " + total.add(10));
    println("exchange gives the OLD value: " + total.exchange(100));
    println("compare_and_set(5, 6): " + total.compare_and_set(5, 6) + ", compare_and_set(100, 7): " + total.compare_and_set(100, 7));
    println("update { it * 3 }: " + total.update { it * 3 });
    println("raise_to(10): " + total.raise_to(10) + ", lower_to(4): " + total.lower_to(4));
    total++;
    total += 5;
    println("with operators: " + total + ", total == 10: " + (total == 10));

    if(busy.compare_and_set(false, true)) { println("got in; second try: " + busy.compare_and_set(false, true)); }
    println("toggle: " + busy.toggle());

    fresh := new box();
    fresh.value = 9;
    latest.write(fresh);
    println("ref: " + latest.read().value);

    ratio := new atomic_decimal();
    ratio.add(0.5);
    ratio += 0.25;
    println("decimal: " + ratio.read());
}
```

Output:

```
increment gives the NEW value: 1
add gives the NEW value: 11
exchange gives the OLD value: 11
compare_and_set(5, 6): false, compare_and_set(100, 7): true
update { it * 3 }: 21
raise_to(10): 21, lower_to(4): 4
with operators: 10, total == 10: true
got in; second try: false
toggle: false
ref: 9
decimal: 0.75
```

(`toggle()` printed `false` because `busy` was `true` and became `false`.)

### 6.4 Coroutines

A coroutine is a fiber with a `job`. `launch { }` starts one and returns its `job`; `deferred { return v; }` starts one that gives a value; `delay(ms)` waits without holding a thread. A coroutine is only cancelled at a **cancellation point**: `delay`, `yield`, `ensure_active`, `join`, `await`, channel / mutex / semaphore waits, `selector`.

`examples/coroutines.sharp`:

```sharp
mod main;

import (
    std.io,
    std.io.coroutines
)

/**
 * Coroutines: light pieces of work that run beside the rest of the program.
 *
 *      launch { }          start one; gives a job
 *      job.join()          wait for it
 *      deferred { }        start one that gives a value back; await() waits for the value
 *      delay(ms)           wait without holding a thread
 */
def main() {
    // start one and wait for it
    job := launch { ->
        delay(50);
        println("the first piece of work is done");
    };
    job.join();

    // two at once, each giving a number back
    left := deferred { return slow_square(6); };
    right := deferred { return slow_square(7); };
    println("6 squared + 7 squared = " + (left.await() + right.await()));

    // a job can be cancelled
    endless := launch { ->
        while(true) { delay(10); }
    };
    endless.cancel_and_join();
    println("the endless one was cancelled: " + endless.is_cancelled());
}

def slow_square(n: int_ref) : int_ref {
    delay(50);
    return n * n;
}
```

Output:

```
the first piece of work is done
6 squared + 7 squared = 85
the endless one was cancelled: true
```

#### Builders

| Call | What it does |
|---|---|
| `launch(block)` | start a coroutine, return its `job` at once |
| `launch(state) { s -> ... }` | hand one object over explicitly (the parameter has the state's type); `launch(task)` takes a `coroutine_body`. Not needed for captured variables |
| `deferred(block)` | start one; the block's `return` value is the result; gives `deferred<t>` (which is a `job`) |
| `launch_on(dispatcher, block)`, `deferred_on(dispatcher, block)` | choose the dispatcher |
| `deferred_in(scope, block)` | child of a `coroutine_scope` object |
| `run_blocking(block)` | run the block in the CALLING fiber; returns when it and all coroutines started inside are done. The bridge from `main` or a thread into coroutines |
| `coroutine_scope(block)` | structured scope: returns after all children; a failing child cancels the others and the scope rethrows its exception |
| `supervisor_scope(block)` | like `coroutine_scope`, but a failing child does not cancel the others (its failure is reported to `coroutine_exceptions`) |
| `with_context(dispatcher, block)` | run the block on another dispatcher and wait |
| `with_timeout(ms, block)` | throws `timeout_cancellation_exception` when the block takes longer |
| `with_timeout_or_null(ms, block)` | the block returns `object` (`{ -> (object) ...; return x; }`); `null` on time out |
| `join_all(jobs)`, `await_all({a, b})` | wait for all; `await_all` gives a `list<t>` in the array's order |
| `delay(ms)`, `yield()`, `ensure_active()`, `current_job()`, `is_active()` | suspension points and queries |
| `global_scope.launch(block)` | a coroutine that belongs to nobody; the program does not wait for it |

Where a coroutine runs: `launch { }` at top level (outside any coroutine) runs on `dispatchers.default_pool()` (shared worker threads: parallel). `launch { }` inside `run_blocking` runs on the thread that called `run_blocking`, one at a time. `launch { }` inside a coroutine uses its parent's dispatcher.

| Dispatcher | Use |
|---|---|
| `dispatchers.default_pool()` | CPU work, a shared pool of threads |
| `dispatchers.io()` | work that waits (files, network, database); eight threads of its own |
| `dispatchers.current_thread()` | the thread that calls it, whenever that thread is free |
| `dispatchers.single_thread(name)` | a thread of its own; call `.close()` when done |
| `dispatchers.on_thread(t)`, `dispatchers.unconfined()` | a given thread / where it was resumed |

What a model will get wrong:

- No `async`/`await` keywords and no function "colors". Any function can call `delay`, `await`, `join`; code outside a coroutine simply blocks the thread (`delay` outside a coroutine is a plain sleep). `d.await()` and `job.join()` are calls on the result; `await_all({a, b})` is a function.
- A failed `deferred` throws from `await()` AND (as in Kotlin) cancels its parent scope unless that is a supervisor. Verified below: the exception also leaves `run_blocking`.
- `channel<long>` does not compile; channels need object types: `long_ref`, `int_ref`, `string`, classes (6.6).
- `yield()` is also a name in `std.io.fiber`; import only `std.io.coroutines` when you mean the coroutine one.
- Not like Kotlin: `run_blocking`, `coroutine_scope`, `supervisor_scope`, `with_timeout`, `with_timeout_or_null`, `mutex.with_lock` and `semaphore.with_permit` cannot be used directly inside themselves on one fiber (`illegal_state_exception`; a runtime limitation). Use a different scope function, or run the inner part as `launch { ... }.join()`.
- A body that only computes never reaches a cancellation point; call `ensure_active()` in long loops.
- An uncaught exception of a top-level coroutine is printed ("Unhandled exception in a coroutine"). `coroutine_exceptions.set_handler(h)` replaces that; `h` implements `coroutine_exception_handler` with `override def handle_exception(failed: job, error: throwable)`.
- A block with an explicit result type is written `{ -> (string) return "x"; }`; the type goes in parentheses after the arrow.

Deferred, scopes, failure and time outs:

```sharp
mod main;

import (
    std.io,
    std.io.coroutines
)

def square_later(n: long) : long {
    delay(20);
    return n * n;
}

def main() {
    run_blocking({ ->
        a := deferred { return square_later(3); };
        b := deferred { return square_later(4); };
        both := await_all({a, b});
        println("both: " + both);
    });

    // failure inside deferred: await() throws it, and the parent scope fails too
    try {
        run_blocking({ ->
            bad := deferred {
                if(true) { throw new illegal_state_exception("boom"); }
                return 1;
            };
            try {
                bad.await();
            } catch(e: illegal_state_exception) {
                println("await threw: " + e.get_message());
            }
        });
    } catch(e: illegal_state_exception) {
        println("run_blocking threw too: " + e.get_message());
    }

    try {
        coroutine_scope({ ->
            launch({ -> delay(1000); println("never printed"); });
            launch({ -> delay(10); throw new illegal_argument_exception("child failed"); });
        });
    } catch(e: illegal_argument_exception) {
        println("scope threw: " + e.get_message());
    }

    supervisor_scope({ ->
        launch({ -> throw new illegal_argument_exception("quiet failure"); });
        launch({ -> delay(30); println("the sibling still ran"); });
    });

    try {
        with_timeout(50, { -> delay(1000); });
    } catch(e: timeout_cancellation_exception) {
        println("with_timeout: " + e.get_message());
    }
    r := with_timeout_or_null(50, { -> (object) delay(1000); return "done"; });
    println("or_null on timeout is null: " + (r == null));
    r2 := with_timeout_or_null(500, { -> (object) return "done"; });
    println("or_null on time: " + (r2 as string));
}
```

Output (the failure inside `supervisor_scope` is also printed by the runtime as an "Unhandled exception in a coroutine" report with a stack trace, not shown here):

```
both: [9, 16]
await threw: boom
run_blocking threw too: boom
scope threw: child failed
the sibling still ran
with_timeout: timed out after 50 ms
or_null on timeout is null: true
or_null on time: done
```

Dispatchers and the exception handler:

```sharp
mod main;

import (
    std.io,
    std.io.coroutines
)

class tally {
    on : string = "";
}

def main() {
    pool_thread := new tally();
    db_thread := dispatchers.single_thread("db");
    j := launch_on(db_thread, { -> pool_thread.on = thread.current().get_name(); });
    j.join();
    println("ran on thread: " + pool_thread.on);
    db_thread.close();

    d := deferred_on(dispatchers.io(), { -> (string) return "read on the io pool"; });
    run_blocking({ -> println(d.await()); });

    // run_blocking's children run on the calling thread, one at a time
    order := new list<string>();
    run_blocking({ ->
        launch({ -> order.add("child"); });
        order.add("block");
    });
    println(order);

    // a failing top-level coroutine goes to the handler
    seen := new list<string>();
    coroutine_exceptions.set_handler(new quiet());
    launch({ -> throw new illegal_state_exception("lost?"); }).join();
    delay(50);
    println("handler calls: " + coroutine_exceptions.count());
    coroutine_exceptions.set_handler(null);
}

class quiet : coroutine_exception_handler {
    override def handle_exception(failed: job, error: throwable) {
        println("handler got: " + error.get_message());
    }
}
```

Output:

```
ran on thread: db
read on the io pool
[block, child]
handler got: lost?
handler calls: 1
```

### 6.5 Cancellation, `mutex` and `semaphore`

Cancellation is cooperative. `job.cancel()` marks the job; the coroutine throws `cancellation_exception` at its next cancellation point, children are cancelled with their parent, and `cancel_and_join()` waits until it really stopped. A cancellation is not a failure: it does not cancel the parent.

| `job` call | Meaning |
|---|---|
| `join()` | wait (a cancellation point) |
| `cancel()`, `cancel(reason)`, `cancel_and_join()`, `cancel_children()` | ask it to stop |
| `is_active()`, `is_completed()`, `is_cancelled()`, `is_failed()`, `get_failure()` | state |
| `invoke_on_completion({ d: job -> ... })` | runs when it ends (on a fiber of its own) |
| `children()`, `child_count()`, `get_parent()` | structure |

A `coroutine_scope` OBJECT owns coroutines for a life time (a connection, a window, a request): `scope.launch { }`, `scope.cancel_and_join()`, `scope.complete_and_join()`, `coroutine_scope.supervisor()`. (The function `coroutine_scope { }` and the class `coroutine_scope` share a name.)

`mutex` (`std.io.coroutines.sync`): `acquire()`, `try_acquire()`, `release()`, `with_lock({ -> ... })`, `is_locked()`. It may be held across suspension points, waiting for it can be cancelled, waiters are served first come first served, and it is NOT reentrant. `semaphore(n)`: `acquire()`, `acquire_for(ms)`, `try_acquire()`, `release()`, `with_permit({ -> ... })`, `available_permits()`. A semaphore with 0 permits is a signal.

```sharp
mod main;

import (
    std.io,
    std.io.coroutines,
    std.io.coroutines.sync
)

class bank {
    balance : long = 0;
}

def main() {
    guard := new mutex();
    account := new bank();
    group := new coroutine_scope();
    for(i : long = 0; i < 10; i++) {
        group.launch({ ->
            for(n : long = 0; n < 100; n++) {
                guard.with_lock({ -> account.balance++; });
                yield();
            }
        });
    }
    group.complete_and_join();
    println("balance = " + account.balance);

    limit := new semaphore(2);
    inside := new atomic_int();
    peak := new atomic_int();
    run_blocking({ ->
        for(i : long = 0; i < 6; i++) {
            launch_on(dispatchers.default_pool(), { ->
                limit.with_permit({ ->
                    peak.raise_to(inside.increment());
                    delay(10);
                    inside.decrement();
                });
            });
        }
    });
    println("peak inside = " + peak.read());

    // cancellation
    ticks := new atomic_int();
    ticker := launch({ ->
        while(true) { ticks.increment(); delay(5); }
    });
    delay(30);
    ticker.cancel_and_join();
    println("cancelled: " + ticker.is_cancelled() + ", completed: " + ticker.is_completed() + ", active: " + ticker.is_active());

    // cancel a coroutine that catches cancellation_exception
    j := launch({ ->
        try { delay(1000); }
        catch(e: cancellation_exception) { println("cleanup on cancel"); throw e; }
    });
    delay(10);
    j.cancel_and_join();

    // a CPU loop needs ensure_active
    spin := launch({ ->
        n : long = 0;
        while(true) { n++; ensure_active(); }
    });
    delay(10);
    spin.cancel_and_join();
    println("spin cancelled: " + spin.is_cancelled());

    done := new atomic_bool();
    k := launch({ -> delay(5); });
    k.invoke_on_completion({ d: job -> done.write(true); });
    k.join();
    delay(20);
    println("completion handler ran: " + done.read());
}
```

Output:

```
balance = 1000
peak inside = 2
cancelled: true, completed: true, active: false
cleanup on cancel
spin cancelled: true
completion handler ran: true
```

Rethrow `cancellation_exception` after cleanup (as above); swallowing it makes the coroutine look as if it ended normally.

The mutex is not reentrant (`try_acquire` on a held mutex is `false`; a second `acquire` waits for itself until the time out ends it):

```sharp
mod main;

import (
    std.io,
    std.io.coroutines,
    std.io.coroutines.sync
)

def main() {
    guard := new mutex();
    guard.acquire();
    println("try_acquire again: " + guard.try_acquire());
    guard.release();

    r := with_timeout_or_null(100, { -> (object)
        guard.acquire();
        guard.acquire();
        return "unreachable";
    });
    println("second acquire waits for itself; the timeout ended it: " + (r == null));
}
```

Output:

```
try_acquire again: false
second acquire waits for itself; the timeout ended it: true
```

### 6.6 Channels

`channel<t>` (`std.io.coroutines.channels`) is a queue between coroutines (and threads). `t` must be an OBJECT type: `channel<long_ref>`, `channel<int_ref>`, `channel<string>` or a class. `channel<long>` does not compile (the errors point into the library: "a plain number is not an object", `help: wrap it: new long_ref(value)`). Numbers sent to a `long_ref` channel are boxed for you; a received `long_ref?` is turned into a plain number with `n!!`.

Capacity (constructor argument): none or `0` = rendezvous (`send` waits for a receiver); `n > 0` = a buffer of n (`send` waits only when full); `channels.UNLIMITED` (never waits); `channels.CONFLATED` (keeps only the newest element).

| Call | Meaning |
|---|---|
| `send(v)` | suspends when full; throws `closed_channel_exception` on a closed channel |
| `try_send(v)` | `bool`, never waits |
| `receive()` | suspends when empty; throws `closed_channel_exception` when closed and empty |
| `receive_or_null()` | `null` when closed and empty |
| `try_receive()` | `null` when empty; never waits |
| `for_each({ n: long_ref -> ... })` | until the channel is closed |
| `to_list()` | collect until closed |
| `close()` | nothing more will be sent; what is in the channel can still be received |
| `cancel()` | close from the consumer side and throw away what is in it |
| `size()`, `is_empty()`, `get_capacity()`, `is_closed_for_send()`, `is_closed_for_receive()` | queries |
| `produce<t>.start({ out: send_channel<t> -> ... })` | start a producer coroutine; gives the `receive_channel<t>`; closed when the block ends. Also `start(capacity, block)` |

`send_channel<t>` and `receive_channel<t>` are the two interfaces `channel` implements; give a function only the end it needs. Elements of one sender arrive in order, each element is received exactly once, waiting senders and receivers are served first come first served.

```sharp
mod main;

import (
    std.io,
    std.io.coroutines,
    std.io.coroutines.channels
)

def main() {
    numbers := new channel<long_ref>(4);

    producer := launch({ ->
        for(i : long = 1; i <= 5; i++) { numbers.send(i); }
        numbers.close();
    });

    total : long = 0;
    for( ;; ) {
        n := numbers.receive_or_null();
        if(n == null) { break; }
        total += n!!;
    }
    producer.join();
    println("total = " + total);

    squares := produce<long_ref>.start({ out: send_channel<long_ref> ->
        for(i : long = 1; i <= 5; i++) { out.send(i * i); }
    });
    squares.for_each({ n: long_ref -> println("square " + n); });

    c := new channel<string>(channels.CONFLATED);
    c.send("a"); c.send("b"); c.send("c");
    println("conflated: " + c.receive());
    println("try_receive on empty: " + c.try_receive());
    c.close();
    try { c.send("x"); } catch(e: closed_channel_exception) { println("send on closed: closed_channel_exception"); }
}
```

Output:

```
total = 15
square 1
square 4
square 9
square 16
square 25
conflated: c
try_receive on empty: null
send on closed: closed_channel_exception
```

### 6.7 `@async` and `@retry`

`@async` in front of a function makes the companion `<name>_`, which returns at once with a `deferred<t>` (a `job` for a function that gives nothing). The function as written still waits. What went wrong is thrown by `await()`. The work runs on a coroutine of `dispatchers.io()`. Nothing is imported to write it. `@retry(times: 3, backoff: 100)` makes the companion try again (`backoff` is the first wait in ms and doubles up to `max_wait`; `fixed: true` waits the same each time; `on: { exception_class }` lists the exceptions worth another try). `@async` is always written FIRST (on top). It is an error of the build on a `@server` route, on an interface without `@api`, and on a class that is not a `@child_process`; on an `@api` interface the client's `<name>_` sends the request without waiting.

```sharp
mod main;

import (
    std.io,
    std.io.coroutines
)

class reports {
    tries : long = 0;

    @async
    def build(day: long) : string {
        delay(20);
        return "report for day " + day;
    }

    @async
    @retry(times: 3, backoff: 1)
    def shaky() : long {
        tries++;
        if(tries < 3) { throw new illegal_state_exception("not yet"); }
        return tries;
    }

    @async
    def clean_up() {
        delay(5);
        println("clean_up done");
    }
}

def main() {
    source := new reports();
    first := source.build_(1);        // returns at once: a deferred<string>
    second := source.build_(2);
    println("started both, now waiting");
    println(first.await());
    println(second.await());
    println("the plain function waits: " + source.build(3));
    println("shaky_ gives " + source.shaky_().await() + " after " + source.tries + " tries");
    source.clean_up_().join();       // a function that gives nothing: a job
}
```

Output:

```
started both, now waiting
report for day 1
report for day 2
the plain function waits: report for day 3
shaky_ gives 3 after 3 tries
clean_up done
```

### 6.8 `std.sync`: the toolbox

All of these work from coroutines (waits are cancellation points and do not hold a thread) and from plain threads. None spins. Every blocking call has a `_for(ms)` form (`acquire_read_for`, `wait_for`, `take_for`, `call_for`, `run_for`, `receive_for`, `send_for`...) that answers `false`, `null` or `-1` instead of hanging. None is reentrant.

| Class | Calls | Notes |
|---|---|---|
| `wait_group` | `add(n)`, `done()`, `go(block)` (add, start a coroutine, done at its end even if it throws), `wait()`, `wait_for(ms)`, `get_count()` | `add` before the work starts; `done()` below zero throws `illegal_state_exception`; reusable |
| `count_down_latch(n)` | `count_down()`, `wait()`, `wait_for(ms)`, `get_count()` | one shot |
| `event` | `fire()`, `wait()`, `wait_for(ms)`, `is_set()` | one-shot broadcast, cannot be reset; `new event(true)` starts set |
| `rw_lock` | `acquire_read()`, `release_read()`, `acquire_write()`, `release_write()`, `try_acquire_read()`, `try_acquire_write()`, `acquire_read_for(ms)`, `acquire_write_for(ms)`, `with_read(block)`, `with_write(block)`, `downgrade()`, `reader_count()`, `is_write_locked()` | writer-preferring; no upgrade from read to write |
| `once`, `once_value<t>` | `run(code)`, `run_for(ms, code)`, `value()`, `value_for(ms)`, `is_done()`; `once.retrying()`, `once_value<t>.retrying(f)` | when the code throws: `once` counts as done, `once_value` remembers the exception |
| `cyclic_barrier(parties[, action])` | `arrive_and_wait()`, `arrive_and_wait_for(ms)`, `reset()`, `is_broken()` | breaks (`barrier_broken_exception`) when a party times out or is cancelled |
| `context` | `context.background()`, `with_cancel(parent)`, `with_timeout(parent, ms)`, `with_deadline(parent, at)`, `with_value(parent, key, value)`; `cancel()`, `cancel(reason)`, `check()`, `is_done()`, `is_cancelled()`, `is_deadline_exceeded()`, `err()`, `done()` (an `event`), `value(key)`, `on_cancel(hook)`, `attach(job)`, `run(block)`, `remaining()` | like Go's; cooperative; cancel a context you made when the work ends |
| `error_group` | `error_group.with_context(ctx)`, `set_limit(n)`, `go(task)`, `go_with({ c: context -> })`, `try_go(task)`, `wait()`, `wait_result()`, `wait_for(ms)` | the first error cancels the rest and `wait()` throws it |
| `single_flight<t>` | `call(key, work)`, `call_for(key, ms, work)`, `forget(key)` | identical in-flight calls share one run; not a cache |
| `keyed_mutex` | `acquire(key)`, `release(key)`, `with_key(key, block)`, `with_keys(string[], block)`, `try_acquire(key)`, `acquire_for(key, ms)`, `key_count()` | `with_keys` sorts the keys, so crossing transfers cannot deadlock |
| `object_pool<t>` | `new object_pool<t>(maker, max_idle)`, `object_pool<t>.bounded(maker, size)`, `take()`, `take_for(ms)`, `give(x)`, `discard(x)`, `with_item({ x: t -> })`, `set_reset(f)`, `created_count()` | bounded = a connection pool |
| `sharded_map<k, v>` | `at(k)` (null when absent), `put`, `put_if_absent`, `remove`, `get_or_create(k, maker)`, `compute(k, { old: v? -> (v?) ... })`, `size`, `keys`, `entries`, `for_each` | `compute` and `get_or_create` run your block under the shard lock: short, no waiting, do not touch the same map inside |
| `selector` + `select_channel<t>` | `.receive(ch, { m: t? -> })`, `.send(ch, v, { -> })`, `.on_event(ev, block)`, `.on_done(ctx, block)`, `.after(ms, block)`, `.otherwise(block)`, `.run()` (the number of the case that ran), `.run_for(ms)` (-1 on time out) | Go's `select`; it works on `select_channel<t>`, NOT on the standard `channel<t>` |
| `batcher<t>(lanes, window_ms, most, work)` | `add(piece)`, `stop()`, `on_failure(handler)` | many small pieces done together by a few lanes |
| list `parallel_map { }`, `parallel_for_each { }` | the block runs for every item at once on the default pool; `parallel_map` keeps the order of the items; a block's exception is thrown after all have finished | needs `import std.sync` |

Not built: `sync.Cond` (a condition variable), a resettable event, `select` over the standard `channel`, reentrant locks, a read-to-write upgrade. `with_read`, `with_write`, `with_key(s)`, `once.run`, `with_item`, `selector.run`, `context.run`, `single_flight.call` and `sharded_map.compute` throw `illegal_state_exception` when used directly inside themselves on one fiber.

Waiting for work and for signals:

```sharp
mod main;

import (
    std.io,
    std.io.coroutines,
    std.sync
)

class settings {
    name : string = "";
}

load_count := new atomic_int();

def main() {
    // wait_group
    hits := new atomic_int();
    group := new wait_group();
    for(i : long = 0; i < 8; i++) {
        group.go({ -> delay(5); hits.increment(); });
    }
    group.wait();
    println("hits after wait = " + hits.read());

    // count_down_latch
    ready := new count_down_latch(3);
    for(i : long = 0; i < 3; i++) { launch({ -> ready.count_down(); }); }
    println("latch reached zero in time: " + ready.wait_for(1000));

    // event
    go_signal := new event();
    seen := new atomic_int();
    for(i : long = 0; i < 3; i++) { launch({ -> go_signal.wait(); seen.increment(); }); }
    delay(10);
    println("seen before fire = " + seen.read());
    go_signal.fire();
    delay(30);
    println("seen after fire = " + seen.read() + ", is_set = " + go_signal.is_set());

    // once, once_value
    setup := new once();
    for(i : long = 0; i < 5; i++) { setup.run({ -> load_count.increment(); }); }
    println("once ran " + load_count.read() + " time(s)");
    config := new once_value<settings>({ -> (settings) s := new settings(); s.name = "loaded"; return s; });
    println("config = " + config.value().name + ", same object: " + (config.value() == config.value()));

    // rw_lock
    table := new rw_lock();
    shared_value := new atomic_int();
    table.with_read({ -> println("reading " + shared_value.read()); });
    table.with_write({ -> shared_value.write(42); });
    table.acquire_read();
    println("try_acquire_write while a reader holds: " + table.try_acquire_write());
    println("readers = " + table.reader_count());
    table.release_read();
}
```

Output:

```
hits after wait = 8
latch reached zero in time: true
seen before fire = 0
seen after fire = 3, is_set = true
once ran 1 time(s)
config = loaded, same object: true
reading 0
try_acquire_write while a reader holds: false
readers = 1
```

Contexts, error groups, select and barriers:

```sharp
mod main;

import (
    std.io,
    std.io.coroutines,
    std.sync
)

def main() {
    // context
    root := context.background();
    request := context.with_timeout(root, 60);
    user := context.with_value(request, "app.user", "ana");
    println("user value = " + (user.value("app.user") as string));
    println("done now? " + request.is_done());
    delay(100);
    println("done later? " + request.is_done() + ", deadline exceeded: " + request.is_deadline_exceeded());
    try { user.check(); } catch(e: deadline_exceeded_exception) { println("check threw deadline_exceeded_exception"); }

    manual := context.with_cancel(root);
    j := launch({ -> delay(10000); });
    manual.attach(j);
    manual.cancel("no longer needed");
    j.join();
    println("attached job cancelled: " + j.is_cancelled());

    // error_group
    group := error_group.with_context(context.background());
    group.go({ -> delay(10); throw new illegal_state_exception("first error"); });
    group.go({ -> delay(2000); println("never printed"); });
    try { group.wait(); } catch(e: illegal_state_exception) { println("group.wait threw: " + e.get_message()); }

    // select_channel + selector
    inbox := new select_channel<string>(2);
    stop := new event();
    launch({ -> delay(10); inbox.send("hello"); });
    which := new selector()
        .receive(inbox, { m: string? -> println("received " + m); })
        .on_event(stop, { -> println("stopped"); })
        .after(1000, { -> println("timeout"); })
        .run();
    println("case number = " + which);

    which = new selector().receive(inbox, { m: string? -> println("got " + m); }).otherwise({ -> println("nothing ready"); }).run();
    println("case number = " + which);

    // cyclic_barrier
    arrived := new atomic_int();
    meet := new cyclic_barrier(3, { -> println("all three arrived: " + arrived.read()); });
    wg := new wait_group();
    for(i : long = 0; i < 3; i++) {
        wg.go({ -> arrived.increment(); meet.arrive_and_wait(); });
    }
    wg.wait();
}
```

Output:

```
user value = ana
done now? false
done later? true, deadline exceeded: true
check threw deadline_exceeded_exception
attached job cancelled: true
group.wait threw: first error
received hello
case number = 0
nothing ready
case number = 1
all three arrived: 3
```

Single flight, keyed locks, pools, sharded maps, `parallel_map` and `synced_list`:

```sharp
mod main;

import (
    std.io,
    std.io.coroutines,
    std.sync,
    std
)

class page {
    id : long = 0;
}

class buffer {
    used : long = 0;
}

loads := new atomic_int();

def make_page() : page {
    loads.increment();
    delay(20);
    return new page();
}

def main() {
    // single_flight
    flights := new single_flight<page>();
    wg := new wait_group();
    for(i : long = 0; i < 5; i++) {
        wg.go({ -> flights.call("page:1", { -> (page) return make_page(); }); });
    }
    wg.wait();
    println("loads for five callers = " + loads.read());

    // keyed_mutex
    accounts := new keyed_mutex();
    accounts.with_keys(new string[] { "b", "a" }, { -> println("both keys held, taken in sorted order"); });
    println("keys kept for idle keys = " + accounts.key_count());

    // object_pool
    pool := object_pool<buffer>.bounded({ -> (buffer) return new buffer(); }, 2);
    b1 := pool.take();
    b2 := pool.take();
    println("third take_for(30) is null: " + (pool.take_for(30) == null));
    pool.give(b1);
    pool.with_item({ b: buffer -> b.used++; });
    println("created = " + pool.created_count());

    // sharded_map
    hits := new sharded_map<string, long_ref>();
    for(i : long = 0; i < 100; i++) {
        hits.compute("home", { old: long_ref? -> (long_ref?) if(old == null) return 1; return old!!.value + 1; });
    }
    println("home = " + hits.at("home"));
    println("put_if_absent twice: " + hits.put_if_absent("a", 1) + ", " + hits.put_if_absent("a", 2));

    // parallel_map
    words := new list<string>();
    words.add("alpha"); words.add("be"); words.add("gamma");
    lengths := words.parallel_map { it.size() };
    println("lengths = " + lengths);
    words.parallel_for_each { loads.add(it.size()); };
    println("loads now = " + loads.read());

    // synced_list
    names := new synced_list<string>();
    t1 := thread.start { for(i : long = 0; i < 500; i++) { names.add("x"); } };
    t2 := thread.start { for(i : long = 0; i < 500; i++) { names.add("y"); } };
    t1.join(); t2.join();
    println("synced_list size = " + names.size());
}
```

Output:

```
loads for five callers = 1
both keys held, taken in sorted order
keys kept for idle keys = 0
third take_for(30) is null: true
created = 2
home = 100
put_if_absent twice: true, false
lengths = [5, 2, 5]
loads now = 13
synced_list size = 1000
```

`batcher`: hand pieces in and go on; a lane takes up to `most` pieces at once and waits at most `window` ms for company.

```sharp
mod main;

import (
    std.io,
    std.io.coroutines,
    std.sync
)

def main() {
    batches := new atomic_int();
    handled := new atomic_int();
    writer := new batcher<string>(1, 20, 10, { waiting: list<string> ->
        batches.increment();
        handled.add(waiting.size());
    });
    for(i : long = 0; i < 25; i++) { writer.add("row " + i); }
    delay(200);
    writer.stop();
    println("handled " + handled.read() + " pieces, at most 10 per batch, batches >= 3: " + (batches.read() >= 3));

}
```

Output: `handled 25 pieces, at most 10 per batch, batches >= 3: true`

### 6.9 Synced collections

Ordinary collections (`list`, `hash_map`, `queue`...) are NOT thread safe. The thread-safe ones:

- `synced_list<t>` (`std`): the functions of `list<t>` (`add`, `at`, `[]`, `put`, `insert`, `remove`, `remove_at`, `pop_first`, `pop_last`, `size`, `is_empty`, `contains`, `clear`, `reverse`...), each run inside `lock(self)`. Each single call is atomic; a SEQUENCE is not (`if(!l.is_empty()) l.pop_last()` can fail when another thread empties the list in between). To loop while others change it, loop over a snapshot: `foreach` copies the elements, or use `to_list()` (also the way to the list functions such as `filter` and `map`) or `to_array()`.
- `sharded_map<k, v>` (`std.sync`): a hash map in independent shards (6.8). Use `put_if_absent`, `get_or_create` and `compute` for check-then-act. Keys need `hash_code()`.

For any other collection, guard the plain one with `lock(it) { ... }` (as the `results` and `seen` lists above do) or pass the work through a `channel`.

### 6.10 Schedulers, timers and cron (`std.schedule`)

`scheduler` runs actions at times. Kinds: `fixed_delay(name, delay_ms, action)` (the next run is `delay` after the last one ENDED), `fixed_rate(name, period_ms, action)` (every period from the start), `cron(name, expression, action)`, `once(name, delay_ms, action)`; versions with an initial delay exist (`fixed_rate(name, initial_ms, period_ms, action)`). Each gives a `scheduled_job` with `cancel()`, `is_running()`, `runs()`, `failures()`, `skipped()`, `last_error()`, `next_run_ms()` and `overlap(overlap_policy.skip | queue | parallel)` (default `skip`: a tick that arrives while the last run still goes is dropped). A run that throws is counted and given to `on_error({ j: scheduled_job, e: throwable -> ... })`; it never stops the scheduler. A fixed rate that fell behind runs once and counts the missed ticks in `skipped`.

`start()` starts a thread that checks what is due; `stop(wait_ms)` waits for running runs (returns `bool`); `stop_now()`. A stopped scheduler cannot restart. A job must not `stop` its own scheduler (use `job.cancel()`). Runs are in-process only.

Time comes from a `clock` (`use_clock`) and runs start through a `job_runner` (`use_runner`; the default is a thread per run). `run_due()` starts what is due now and returns how many; `start()` only calls it in a loop. A test uses `manual_clock` (`clock.advance_mills(ms)`), `inline_runner` and `run_due()` and never waits:

```sharp
mod main;

import (
    std.io,
    std.schedule,
    std.time,
    std
)

def main() {
    clock := new manual_clock();
    jobs := new scheduler().use_clock(clock).use_runner(new inline_runner());
    beats := new atomic_int();
    beat := jobs.fixed_rate("heartbeat", 1000, { -> beats.increment(); });
    broken := jobs.once("broken", 500, { -> throw new illegal_state_exception("job failed"); });
    jobs.on_error({ j: scheduled_job, e: throwable -> println("job " + j.name + " failed: " + e.get_message()); });

    clock.advance_mills(500);
    println("due at 500: " + jobs.run_due());
    clock.advance_mills(500);
    println("due at 1000: " + jobs.run_due());
    clock.advance_mills(2000);
    println("due at 3000: " + jobs.run_due() + ", missed ticks skipped: " + beat.skipped());
    println("beats = " + beats.read() + ", runs = " + beat.runs() + ", broken failures = " + broken.failures());

    expr := cron_expression.parse("0 30 8 * * MON-FRI");
    from := date_time.of(2026, 12, 18, 12, 0, 0);
    println("next after " + from + " = " + expr.next_after(from));
}
```

Output:

```
job broken failed: job failed
due at 500: 1
due at 1000: 1
due at 3000: 1, missed ticks skipped: 1
beats = 2, runs = 2, broken failures = 1
next after 2026-12-18T12:00:00 = 2026-12-21T08:30:00
```

`cron_expression.parse(text)` has 5 or 6 fields (a six field expression starts with SECONDS, as `"0 30 8 * * MON-FRI"` does), names, ranges, steps, lists, `?`, `L`, `W`, `#` and shorthands such as `@daily`. A bad text throws `cron_exception` (an `illegal_argument_exception`). Also `next_after(date_time)`, `previous_before`, `matches`, `next_times(from, count)`. Cron times are wall-clock times in the scheduler's zone (default UTC; `use_zone`).

#### `@jobs`, `@cron`, `@every`

`@jobs` on a class, `@cron("sec min hour day month weekday")` or `@every(milliseconds)` on parameterless functions: the class gets `start()`, `stop()` and `schedule_on(scheduler)`. `@jobs(overlap: overlap_policy.queue)` sets the overlap policy. A cron text the compiler cannot read, and a `@jobs` class with no job, are build errors. Import `std.schedule` and `std.schedule.jobs`.

```sharp
mod main;

import (
    std.io,
    std.schedule,
    std.schedule.jobs
)

@jobs
class housekeeping {
    beats : atomic_int = new atomic_int();

    @every(20) def heartbeat() { beats.increment(); }
    @cron("0 0 3 * * *") def nightly() { }
}

def main() {
    work := new housekeeping();
    work.start();
    thread.sleep(150);
    work.stop();
    println("heartbeat ran more than once: " + (work.beats.read() > 1));
}
```

Output: `heartbeat ran more than once: true`

For one delayed action inside a coroutine just use `delay(ms)`; for a time limit use `with_timeout`.

### 6.11 Resilience (`std.resilience`)

#### retry

`retry.times(n)` is the number of TRIES in all (the first included). Waits: `.fixed(ms)`, `.linear(step_ms, cap_ms)`, `.exponential(first_ms, factor, cap_ms)` (the default: 100, 2, 30000); a `duration` also works (`fixed(duration.of(seconds: 2))`). Others: `.jitter(retry_jitter.none | full | equal | decorrelated)`, `.retry_if({ e: throwable -> bool })`, `.max_elapsed(ms)`, `.per_try(ms)`, `.on_retry({ ev: retry_event -> })` (`ev.attempt`, `ev.delay_ms`, `ev.problem`), `.use_sleeper(...)`, `.use_clock(...)`, `.seed(n)`. Finish with `.call<t>(work)`, `.run(work)` or `.call_until(work, acceptable)` (ends with `retry_exhausted_exception` when no result is ever acceptable). When the last try fails, the LAST exception is rethrown as it was. A `recording_sleeper` makes a test or demo not really wait.

An expression lambda `{ -> flaky() }` needs the type written at the call: `call<string>(...)` (without it: "nothing in the arguments says what `t` is"). A lambda with a written result type, `{ -> (string) return x; }`, does not need it.

#### circuit_breaker, bulkhead, timeout_guard, hedge

`circuit_breaker(name)` is configured with `.window(calls)`, `.window_ms(ms)`, `.minimum_calls(n)`, `.failure_rate(percent)`, `.open_for(ms)`, `.probes(n)`, `.failure_if(f)`, `.slow_after(ms)`, `.on_event(f)`, `.use_clock(c)`. States: `circuit_state.closed | open | half_open`. `call<t>(work)` / `run(work)`; while open they throw `circuit_open_exception` without running the work. Also `state()`, `stats()` (`total_successes`, `total_failures`, `total_rejected`, `times_opened`, `window_calls`, `failure_percent`), `force_open()`, `force_closed()`, `reset()`. Keep one breaker per dependency. `bulkhead(n)` limits concurrency (`.wait_up_to(ms)`; throws `bulkhead_full_exception`). `timeout_guard.call<t>(ms, work)` / `.run(ms, work)` runs the work on another thread and throws `timeout_exception` when late; the worker is interrupted, not guaranteed to stop (for coroutines use `with_timeout`). `hedge.call<t>(after_ms, max_tries, work)`: another try starts after the delay and the first value wins; only for work that is safe to run twice.

```sharp
mod main;

import (
    std.io,
    std.resilience,
    std.time,
    std
)

attempts := new atomic_int();

def flaky() : string {
    n := attempts.increment();
    if(n < 3) { throw new io_exception("try " + n); }
    return "ok on try " + n;
}

def main() {
    // retry with recorded sleeps: nothing really waits
    sleeper := new recording_sleeper();
    reply := retry.times(5).exponential(100, 2, 5000).use_sleeper(sleeper)
        .retry_if({ e: throwable -> e is io_exception })
        .on_retry({ ev: retry_event -> println("failed try " + ev.attempt + ", waiting " + ev.delay_ms + " ms"); })
        .call<string>({ -> flaky() });
    println(reply);

    // everything fails: the last exception is rethrown as it was
    try {
        retry.times(2).fixed(1).call<string>({ -> (string) throw new illegal_state_exception("always"); });
    } catch(e: illegal_state_exception) {
        println("rethrown: " + e.get_message());
    }

    // circuit breaker
    clock := new manual_clock();
    payments := new circuit_breaker("payments").use_clock(clock).window(4).minimum_calls(4).failure_rate(50).open_for(1000);
    for(i : long = 0; i < 4; i++) {
        try { payments.run({ -> throw new io_exception("down"); }); } catch(e: io_exception) { }
    }
    println("state = " + payments.state());
    try {
        payments.call({ -> (string) return "never runs"; });
    } catch(e: circuit_open_exception) {
        println("refused: circuit_open_exception");
    }
    clock.advance_mills(1001);
    println("after the wait = " + payments.state());
    for(i : long = 0; i < 3; i++) { payments.run({ -> }); }
    println("after three good probes = " + payments.state());
    println("stats: rejected " + payments.stats().total_rejected + ", opened " + payments.stats().times_opened);

    // bulkhead
    gate := new bulkhead(1);
    gate.run({ ->
        try { gate.run({ -> }); } catch(e: bulkhead_full_exception) { println("bulkhead_full_exception while the one slot is busy"); }
    });

    // timeout_guard
    try {
        timeout_guard.run(50, { -> thread.sleep(2000); });
    } catch(e: timeout_exception) {
        println("timeout_guard: " + e.get_message());
    }
    println("fast work: " + timeout_guard.call(500, { -> (string) return "in time"; }));

    // hedge
    println("hedge: " + hedge.call(20, 2, { -> (string) return "first value wins"; }));
}
```

Output:

```
failed try 1, waiting 100 ms
failed try 2, waiting 200 ms
ok on try 3
rethrown: always
state = open
refused: circuit_open_exception
after the wait = half_open
after three good probes = closed
stats: rejected 1, opened 1
bulkhead_full_exception while the one slot is busy
timeout_guard: no result after 50 ms
fast work: in time
hedge: first value wins
```

The annotation form is `@retry(times: 3, backoff: 100)` in front of a function: the companion `<name>_` tries again and the function itself stays one try (see 6.7). With `@cached`, put `@retry` below it.

### 6.12 Testing concurrent code

Avoid real waiting in tests:

- Wait with `join()`, `wait_group` and `latch.wait_for(ms)`, then check state; do not sleep and hope.
- `test_dispatchers()` (`std.testing`) makes `dispatchers.io()` and `default_pool()` hold their work for the test; `work.run()` runs it on the test's thread. `test_dispatcher()` is the same for code that is given its dispatcher through `std.di` (`run_work()`).
- `scheduler` + `manual_clock` + `inline_runner` + `run_due()` (6.10); `retry` and `circuit_breaker` with `recording_sleeper` and `manual_clock` (6.11); `thread.sleep` and `delay` follow `test_time()`.
- In a test, an exception that kills a coroutine nobody awaits is held and fails the test that was running.

```sharp
mod main;

import (
    std.io,
    std.io.coroutines,
    std.testing
)

class loader {
    items : list<string> = new list<string>();

    def load() {
        launch_on(dispatchers.io(), { -> items.add("one"); items.add("two"); });
    }
}

def main() { }

tests "concurrency" {
    test "work started on a pool is held until the test runs it" {
        work := test_dispatchers();
        model := new loader();
        model.load();
        expect(model.items.size()).named("before").should_be(0);
        work.run();
        expect(model.items.size()).named("after").should_be(2);
    }

    test "a thread's result is checked after join" {
        hits := new atomic_int();
        t := thread.start { hits.add(7); };
        t.join();
        expect(hits.read()).should_be(7);
    }
}
```

Built with `-tests`, the output is:

```
concurrency
  ok    work started on a pool is held until the test runs it
  ok    a thread's result is checked after join

all 2 tests passed
```

### 6.13 Deadlocks

Typical causes: two locks taken in opposite orders; waiting (`join`, `await`, a channel receive) while holding `lock(obj)`; a `mutex`, `rw_lock` or `keyed_mutex` taken twice by one fiber (none is reentrant, `lock(obj)` is); `send` on a rendezvous channel with nobody receiving; `wait_group.add` called after the work started.

Tips:

- Take locks in one global order. `keyed_mutex.with_keys(keys, block)` sorts for you.
- Keep `lock(obj)` blocks to a few instructions; never wait or call unknown code inside them.
- Prefer the `*_for(ms)` and `try_*` forms and `with_timeout`, so a wait ends.
- Prefer one owner of the data and a channel to it over many locks.
- Build with `-profile locks` (or `-profile`): the program then reports a lock-order deadlock as it happens and, when it ends or is stopped with Ctrl+C, prints a table of the places that take a lock (how often entered, how often waited, held time) and every fiber still waiting for a lock and who holds it.

This program deadlocks (two threads, opposite order):

```sharp
mod main;

import (
    std.io
)

class account {
    balance : long = 100;
}

a := new account();
b := new account();

def a_then_b(args: object[]) : int {
    lock(a) {
        thread.sleep(100);
        lock(b) { a.balance--; }
    }
    return 0;
}

def b_then_a(args: object[]) : int {
    lock(b) {
        thread.sleep(100);
        lock(a) { b.balance--; }
    }
    return 0;
}

def main() {
    t1 := new thread("one", a_then_b);
    t2 := new thread("two", b_then_a);
    t1.start();
    t2.start();
    t1.join();
    t2.join();
    println("never reached");
}
```

Built with `sharpc prog.sharp -o prog -profile locks`, the run starts with (the table of lock places follows):

```
deadlock: 2 fiber(s) wait for each other
  fiber 2 "Thread@4" waits at main#__srt_global.b_then_a, line 25 for a lock that fiber 1 took at main#__srt_global.a_then_b, line 15
  fiber 1 "Thread@3" waits at main#__srt_global.a_then_b, line 17 for a lock that fiber 2 took at main#__srt_global.b_then_a, line 23
```

Without `-profile` the program simply hangs.

## 7. Building programs: web, data, files and windows

This section shows how to build whole programs with the standard library: an HTTP server and client (the plain `http_server`, the annotation-driven `@server` and `@api`, the `http_service` client class, middleware, HTTPS), JSON (`@json` and `json_value`), SQL (`std.sql`, with SQLite) and Keystone (compile-checked SQLite DAOs), files and CSV, the other data formats, compression, hashing and random bytes, logging, command-line programs, and a minimal window with `std.guikit`. Every program below was compiled with the current compiler and, unless it says "compiled only", run; the output shown is the real output. Servers in the examples start inside the same program on `127.0.0.1` and a free port (port `0`), are called, and are stopped by the program itself. Each program is one file and starts with `mod main;`. Names in the reference tables that no program here uses come from the library's own source comments; they were not each run.

Two language facts that show up in almost every program here, and that a model usually gets wrong:

- `+` with a number (or a bool) on the LEFT and a text on the right is an ERROR (`E0511`). Put the text first: `"" + answer.status + " " + answer.text()`. `println(answer.status)` is fine by itself.
- Some ordinary words are keywords: `base` cannot be a variable name (`E0101`, "expected `;`"); use `root`, `address`, and so on.

### 7.1 Imports at a glance

| You want | Import | Main names |
|---|---|---|
| HTTP client and server, TLS, sockets | `std.net` | `http`, `http_server`, `http_exchange`, `http_response`, `http_service`, `cors`, `security_headers`, `tls_context` |
| `@server` classes and `@api` interfaces | `std.net.api` (and `std.json` for the classes they carry) | `@server`, `@api`, `@GET`, `@POST`, `@guard`, `@status` |
| JSON for a class | `std.json` | `@json`, `@key`, `@required`, `@min`, `@max`, `to_json()`, `from_json(text)` |
| JSON without a class, reflection, CSV, TOML, MessagePack, CBOR | `std.data` | `json_value`, `json.parse`, `json.to<t>`, `json.of`, `csv`, `toml`, `msgpack`, `cbor` |
| Files, console | `std.io` (console reading class: `std.io.console`) | `file`, `temp_files`, `println`, `read_line`, `console` |
| SQL | `std.sql` | `databases`, `db_pool`, `db_query` |
| Keystone | `std.keystone` | `@entity`, `@dao`, `@keystone`, `keystone_database` |
| Compression | `std.compress` | `gzip`, `zstd`, `bzip2`, `lz4`, `tar` |
| Hashing, random, passwords | `std.crypto` | `sha256`, `hmac`, `secure_random`, `password` |
| Logging | `std.log` | `slog`, `attr`, `text_handler`, `json_handler`, `log` |
| Arguments, environment, exit | `std.system` | `args_parser`, `environment`, `exit(n)` |
| Windows | `std.guikit.*` (tests: `std.guikit.testing`) | `gui.run`, `composable`, `column`, `row`, `text`, `button`, `state` |

### 7.2 A web server and a client in one program

`http_server` is the plain server: you register routes with `GET`, `POST`, `PUT`, `PATCH`, `DELETE` and a block; inside the block `it` is the `http_exchange` (the request and the answer in one object). `http` is the client: `http.GET(url)`, `http.POST(url)` ... each returns an `http_response`, and each has a second form whose last argument is a block in which `it` is the request being built.

```sharp
mod main;

import ( std.io, std.json, std.net, std.net.api, std.data )

def main() {
    web := new http_server();
    web.show_errors = false;
    web.GET("/hello") { it.text("hello"); };
    web.GET("/users/{id}") {
        answer := json_value.new_object();
        answer.put_number("id", it.number("id"));
        it.json(answer);
    };
    web.GET("/sum") {
        a := it.query_or("a", "0").to_long();
        b := it.query_or("b", "0").to_long();
        answer := json_value.new_object();
        answer.put_number("sum", a + b);
        it.json(answer);
    };
    web.POST("/echo") { it.status(201).text("got " + it.body_text()); };
    port := web.start(0, true);
    root := "http://127.0.0.1:" + port;

    reply := http.GET(root + "/hello");
    println("" + reply.status + " " + reply.text());
    println(http.GET(root + "/users/7").text());
    println(http.GET(root + "/sum?a=1&b=2").text());
    again := http.POST(root + "/echo") { it.body("abc"); };
    println("" + again.status + " " + again.text());
    println(http.GET(root + "/nope").status);
    web.stop();
}
```

Output:

```
200 hello
{"id":7}
{"sum":3}
201 got abc
404
```

How the pieces behave:

- `web.start(port)` serves in the background and returns the real port (`0` asks for any free port). `web.start(port, true)` listens on this machine only (`127.0.0.1`); `start(port)` without `true` listens on all addresses. `web.serve(port)` serves and waits until `stop()`. `web.stop()` stops at once; `web.shutdown(5000)` stops accepting, lets requests in progress finish, and gives up after 5000 ms.
- A route that is not registered answers `404` by itself. The client RETURNS that response; `http.GET` and its siblings do not throw for a status. Look at `answer.status`, or call `answer.require_ok()`.
- `web.show_errors = false;` keeps the server from printing the error of a handler that fails (a handler that throws answers 500).
- A route is a path with `{name}` parts: `"/users/{id}"`. In the handler `it.path("id")` is the text and `it.number("id")` is a `double`.
- Query values (`it.query("a")`, `it.query_or("a", "0")`) are TEXT: convert with `.to_long()` or `.to_double()`.
- `it.json(x)` takes a `json_value` or an `@json` object and writes it as JSON. Do NOT pass it a string that already holds JSON: the string is encoded a second time and the body becomes a quoted string. For text you built yourself use `it.text(s)`; to build JSON use `json_value.new_object()` with `put_number`, `put_string` and so on, as above.
- Not like Express, Flask or Spring: a handler returns nothing. It writes the answer with `it.text(...)`, `it.json(...)`, and so on. A handler that writes nothing answers an empty `200`.

`http_exchange` (the `it` of a server block):

| Call | Meaning |
|---|---|
| `it.method()`, `it.path()`, `it.remote()`, `it.query_string()` | the request line |
| `it.path("id")`, `it.number("id")` | a `{id}` part of the route, as text / as `double` |
| `it.query("q")`, `it.query_or("q", "-")` | a `?q=` value: `string?` / with a fallback |
| `it.header("Name")` | a request header, `string?` (null when absent) |
| `it.body_text()`, `it.body_bytes()`, `it.body_json()`, `it.body<t>()` | the body as text / bytes / `json_value` / an object of a class |
| `it.form("name")`, `it.upload("file")`, `it.whole_form()` | form fields and uploaded files |
| `it.status(n)` | sets the status and returns `it`, so it chains: `it.status(201).text("made")` |
| `it.header("Name", "value")` | sets an answer header, returns `it` |
| `it.text(s)`, `it.html(s)`, `it.json(obj)`, `it.bytes(data, type)`, `it.file(f)`, `it.redirect(to)` | the answer body |
| `throw new http_error(422, "message")` | answers that status with `{"error":"message"}` |

`it.header(name)` with ONE argument reads the request; with TWO it sets the answer.

`http_server` also has `before { }` and `after { }` (run around every request; `before` may answer, and the route is then skipped), `files("/static", "folder")` (static files), `socket("/path/{room}") { }` (WebSockets), and the settings `limits`, `most_body`, `most_connections`, `idle_wait` (set them before starting; doc/HTTPS.md lists what each answers: 408, 413, 431, 503).

The client calls (in `http`; each also has a form with a block `(http_request)()` as the last argument):

| Call | Meaning |
|---|---|
| `http.GET(url)`, `HEAD`, `POST`, `PUT`, `PATCH`, `DELETE` | a request, returns `http_response` |
| in the block: `it.header(n, v)`, `it.bearer(token)`, `it.basic(user, pw)`, `it.accept(type)` | headers |
| `it.body(text)`, `it.body(text, type)`, `it.body(bytes, type)`, `it.body(json_value)` | a body |
| `it.json("name", value)`, `it.json(object)`, `it.form("n", v)`, `it.part(...)` | a JSON, form or multipart body |
| `it.query("n", v)`, `it.path("n", v)` | `?n=v`, or fill `{n}` of the address |
| `it.silence_timeout(ms)`, `it.follow_redirects(bool)` | how long the server may stay silent; redirects |

`http_response`: `status` (a number), `reason`, `text()`, `bytes()`, `header("Name")` (`string?`), `ok()` (2xx), `json()` (a `json_value`), `json<t>()` (a class with `@json`), `json_list<t>()`, `save_to(file)`, `require_ok()` (throws `http_status_exception` unless 2xx).

Exceptions of the client: `http_status_exception` (the server answered, the status is not 2xx: it has `status`, `response`, `body_text()`) and its parent `http_exception` (no answer at all: no network, unknown host, timeout). Catch the child first. Both are shown in 7.4.

### 7.3 `@server` and `@api`: routes from a class, a client from an interface

`@server` in front of a CLASS makes the class's functions with `@GET`, `@POST`, `@PUT`, `@PATCH`, `@DELETE` or `@HEAD` the routes of a web server. `@api` in front of an INTERFACE writes a client class named `<interface>_api` that implements the interface. Both are written by the compiler while the program is compiled. A class that travels as a body or as an answer needs `@json` (see 7.6).

```sharp
mod main;

import ( std.io, std.json, std.net, std.net.api, std.data )

@json
class note {
    id : long = 0;
    text : string = "";
}

@json
class new_note {
    text : string = "";
}

@server
class note_service {
    notes : list<note> = new list<note>();

    @GET("/notes")
    def all(limit: long?) : list<note> { return notes; }

    @GET("/notes/{id}")
    def find(id: long) : note? {
        foreach(n in notes) { if(n.id == id) { return n; } }
        return null;
    }

    @POST("/notes") @status(201)
    def add(wanted: new_note) : note {
        if(wanted.text == "") { throw new http_error(422, "a note needs text"); }
        made := new note();
        made.id = notes.size() + 1;
        made.text = wanted.text;
        notes.add(made);
        return made;
    }
}

// the client, written by the compiler as notes_api
@api
interface notes {
    @GET("/notes/{id}")
    def find(id: long) : note?;

    @GET("/notes")
    def all() : list<note>;

    @POST("/notes")
    def add(wanted: new_note) : note;
}

def main() {
    service := new note_service();
    service.before { it.header("X-Seen", "yes"); };          // middleware: runs before every route
    service.after { it.header("X-Server", "demo"); };        // and after
    port := service.host().start(0, true);
    root := "http://127.0.0.1:" + port;

    client := new notes_api();
    client.base_url(root);
    w := new new_note();
    w.text = "buy milk";
    made := client.add(w);
    println("added " + made.id + " " + made.text);
    println("found " + client.find(1)!!.text);
    println("missing is null: " + (client.find(9) == null));
    println("all: " + client.all().size());

    raw := http.GET(root + "/notes");
    println(raw.text());
    println(raw.header("X-Server")!!);
    bad := http.POST(root + "/notes") { it.body("{\"text\":\"\"}", "application/json"); };
    println("" + bad.status + " " + bad.text());
    service.stop();
}
```

Output:

```
added 1 buy milk
found buy milk
missing is null: true
all: 1
[{"id":1,"text":"buy milk"}]
demo
422 {"error":"a note needs text"}
```

Rules this shows:

| Rule | Detail |
|---|---|
| Server class | `@server class x { ... }` gets `start(port)`, `serve(port)`, `stop()`, `before { }`, `after { }`, `routes(into)`, `host()`. The written `start(port)` takes ONE argument (`start(0, true)` is an error, E0501). For this machine only, use `x.host().start(0, true)` |
| Where a parameter comes from | a name that appears as `{name}` in the route is that part of the route; `@path`, `@query("name")`, `@header("X-Name")`, `@body` say where it is read from; a `@json` class on POST, PUT or PATCH is the body; any other parameter is a query value under its own name; a parameter of type `http_exchange` is the request itself |
| Types of values | text, numbers, `bool`, enums (by name). A `?` type is `null` when the request lacks it. A missing or malformed required value answers `400` with a JSON message and the function is NOT called |
| What a function gives | a `@json` class, a list of them, `string` or `json_value` becomes the answer; a `?` result that is `null` answers `404`; no result answers `204`; `@status(201)` changes the success status; `throw new http_error(code, "message")` answers that status |
| Prefix | `@server("/api/v1")` puts the prefix before every route (a client written from the same interface does NOT know it: its `base_url` carries the prefix) |
| Interface | `@api @server interface x { ... }` writes both `x_api` (client) and `x_server` (it takes an object of the interface: `new x_server(new my_impl())`) |
| Client base address | `@api(base_url: "https://...")`, or `client.base_url("http://...")` once per client object (a second call throws `illegal_state_exception`). A word like `base` cannot name your variable |
| Client extras | `client.header(n, v)`, `client.bearer(t)`, `client.basic(u, p)`, `client.silence_timeout(ms)`, `client.retry(...)`, `client.add_interceptor { call -> ... }`; `@headers({ "Accept: text/plain" })` on an interface or a function |
| Client results | a `@json` class, `list<...>`, `string`, `json_value`, `http_response` (never throws for a status) or nothing; a `?` result is `null` on `404`; any other non-2xx throws `http_status_exception` |
| `@async` | in front of a client function it also writes `<function>_` returning a `deferred<t>` (`.await()`) (from the library source, not run here) |

Guards, a prefix, `@query` and `@status` together:

```sharp
mod main;

import ( std.io, std.json, std.net, std.net.api, std.data )

@json
class order {
    id : long = 0;
    item : string = "";
}

@server("/api/v1")
class shop_server {
    static def signed_in(asked: http_exchange) : bool {
        return asked.header("Authorization") == "Bearer secret";     // false: 403
    }

    @GET("/orders") @guard(signed_in)
    def orders(@query("per_page") count: long, sort: string?) : list<order> {
        all := new list<order>();
        for(i : long = 1; i <= count; i++) {
            o := new order();
            o.id = i;
            o.item = "thing " + i + " " + (sort ?: "none");
            all.add(o);
        }
        return all;
    }

    @GET("/health")
    def health() : string { return "ok"; }

    @DELETE("/orders/{id}") @status(202)
    def remove(id: long) { }
}

def main() {
    shop := new shop_server();
    port := shop.host().start(0, true);
    root := "http://127.0.0.1:" + port + "/api/v1";

    println(http.GET(root + "/health").text());
    println(http.GET(root + "/orders?per_page=2").status);
    signed := http.GET(root + "/orders?per_page=2&sort=asc") { it.bearer("secret"); };
    println(signed.text());
    println(http.DELETE(root + "/orders/9").status);
    println(http.GET(root + "/orders?sort=asc") { it.bearer("secret"); }.text());
    println(http.GET("http://127.0.0.1:" + port + "/nothing/here").status);
    shop.stop();
}
```

Output:

```
ok
403
[{"id":1,"item":"thing 1 asc"},{"id":2,"item":"thing 2 asc"}]
202
{"error":"the request has no `per_page` (?per_page=...)"}
404
```

A guard is a function of type `(http_exchange)(bool)` that needs no object: a `static` function of the class, a module function, or a lambda written in the annotation (`@guard({ asked -> asked.remote().starts_with("127.") })`). It runs before anything of the request is read. Saying `false` without answering gives `403` (shown above); `@guards({ a, b })` asks several in order; `@guard` in front of the class guards every route. `@rate_limit(1000, 3600000)` in front of a route answers `429` over its limit (doc/RATE_LIMIT.md; not run here).

### 7.4 A client described once: `http_service`

`class x base http_service` is the other client style: each function is one request, written as a call with the verb in capitals (`GET<t>`, `POST<t>`, ...), and the block fills the request. `GET_or_null<t>` gives `null` on `404`; `GET<t>` throws `http_status_exception` for a status that is not 2xx. The same program shows middleware (`cors`, `security_headers`), `response.json<t>()`, and the exceptions of the client.

```sharp
mod main;

import ( std.io, std.data, std.json, std.net )

@json
class todo { id : long = 0; title : string = ""; done : bool = false; }

// a client described once: every function is one request
class todo_service base http_service {
    todo_service(address: string) {
        base_url(address);
        header("Accept", "application/json");
        silence_timeout(5000);
    }

    def find(id: long) : todo {
        return GET<todo>("/todos/{id}") { path("id", id); };
    }

    def find_or_null(id: long) : todo? {
        return GET_or_null<todo>("/todos/{id}") { path("id", id); };
    }

    def add(title: string) : todo {
        wanted := new todo();
        wanted.title = title;
        return POST<todo>("/todos") { send(wanted); };
    }
}

def main() {
    web := new http_server();
    web.show_errors = false;
    new cors().allow_origin("https://example.com").allow_methods("GET, POST").install(web);
    security_headers.defaults().install(web);
    web.GET("/todos/{id}") {
        if(it.number("id") != 1) { throw new http_error(404, "no such todo"); }
        it.json(json.parse("{\"id\":1,\"title\":\"write\",\"done\":false}"));
    };
    web.POST("/todos") {
        made := it.body<todo>();
        made.id = 2;
        it.status(201).json(made);
    };
    web.GET("/query") { it.text("q=" + it.query_or("q", "-") + " ua=" + (it.header("X-Mine") ?: "-")); };
    port := web.start(0, true);
    root := "http://127.0.0.1:" + port;

    // a plain request: the response object
    r := http.GET(root + "/query?q=7") { it.header("X-Mine", "yes"); };
    println(r.status);
    println(r.text());
    println(r.header("X-Content-Type-Options") ?: "no header");

    // json out of the answer, into a class
    t := http.GET(root + "/todos/1").json<todo>();
    println(t.title);

    // the service: objects back, 404 as null or as an exception
    todos := new todo_service(root);
    println(todos.find(1).title);
    println(todos.find_or_null(5) == null);
    println(todos.add("ship").id);
    try {
        todos.find(5);
    } catch(refused: http_status_exception) {
        println("refused " + refused.status + ": " + refused.response.text());
    }

    // no answer at all
    web.stop();
    try {
        http.GET(root + "/query") { it.silence_timeout(1000); };
    } catch(silent: http_exception) {
        println("no answer");
    }
}
```

Output:

```
200
q=7 ua=yes
nosniff
write
write
true
2
refused 404: {"error":"no such todo"}
no answer
```

Notes:

- `response.json<t>()` calls `t.from_json(...)`, so `t` must be a class with `@json` (without it the compiler says "`todo` has no member named `from_json`", E0402). The `GET<t>(...)` of an `http_service` reads classes by reflection; examples/http_github.sharp (plain classes, no `@json`) compiles that way (compiled only, it asks GitHub).
- Settings for every request of a service, written in its constructor: `base_url(...)`, `header(...)`, `bearer(...)`, `basic(...)`, `silence_timeout(ms)`, `retry(retry.times(3).exponential(300, 2, 0))`, `before { }`, `after { }`, `log(http_log.basic)`.
- Middleware classes are built with settings, then `install(web)` (they register `web.before` and `web.after` hooks). Order matters: limits first, then `cors`, sessions, CSRF, static files, then the after-hook classes. The classes (doc/NET_EXTRAS.md): `static_files.at("/assets", "public")`, `response_compression.defaults()`, `sessions.with_secret(...)`, `csrf_protection(sessions)`, `cors`, `security_headers.defaults()`, `request_limits`, `http_cookie`. Client additions: `http_proxy`, `cookie_jar` with `jar_http`, `redirect_policy`, `retrying_http`.
- In a test no network is used: `std.testing` has `test_network()`, which plays the server (see the testing section).
- Anything that calls a real address needs the internet and was not run.

### 7.5 HTTPS

A Sharp program can be an https server by itself. TLS 1.2 only; certificates are PEM files (or texts: `tls_context.from_text(chain_pem, key_pem)`). Compiled only (it needs certificate files and port 443, so it was not run):

```sharp
mod main;

import ( std.io, std.net )

def main() {
    context := tls_context.from_files("fullchain.pem", "privkey.pem");
    web := new http_server();
    web.GET("/hello") { it.text("hello"); };
    web.serve_tls(443, context);
}
```

`web.serve_tls(443, context)` is `web.tls(context)` then `web.serve(443)`; `web.start_tls(port, context)` is the background form. The client (`http.GET("https://...")`, `tls_socket.connect`) uses the operating system's TLS; a self-signed server certificate is refused unless `tls_socket.trust_everyone(true)` is called (tests only). Helpers: `https.redirect_server(443).serve(80)`, `https.hsts(web, 31536000)`. doc/HTTPS.md lists the limits (no TLS 1.3, no client certificates, no session resumption).

### 7.6 JSON: `@json` and `json_value`

There are two ways to turn a class into JSON.

1. `@json` (module `std.json`) in front of a class writes `to_json()` and a static `from_json(text)` at compile time. Use it for anything that crosses a network or a file. `@key("name")` renames a field; rules on a field are checked when an object is READ.
2. Reflection in `std.data`: `json.to<t>(text)` and `json.of(object)` work on a plain class with no annotation; `json.parse(text)` gives a `json_value` tree for JSON without a fixed shape.

```sharp
mod main;

import ( std.io, std.json, std.data )

enum level { low, high }

@json
class address {
    city : string = "";
}

@json
class user {
    @key("user_id") id : long = 0;
    @required name : string = "";
    @min(0) @max(150) age : int = 0;
    lvl : level = level.low;
    home : address? = null;
    tags : list<string> = new list<string>();
}

def main() {
    someone := new user();
    someone.id = 7;
    someone.name = "ana";
    someone.age = 30;
    someone.home = new address();
    someone.home!!.city = "Oslo";
    someone.tags.add("a");
    text := someone.to_json();
    println(text);

    back := user.from_json("{\"user_id\":9,\"name\":\"bo\",\"age\":41,\"lvl\":\"high\",\"extra\":1}");
    println("" + back.id + " " + back.name + " " + back.lvl.to_string() + " " + (back.home == null));

    try {
        user.from_json("{\"name\":\"x\",\"age\":200}");
    } catch(e: json_exception) {
        println("refused: " + e.get_message());
    }

    // json_value: JSON without a class
    v := json.parse("{\"a\":[1,2,{\"b\":true}],\"s\":\"hi\"}");
    println(v["a"][2]["b"].as_bool());
    println(v.string_or("s", "?") + " " + v.long_or("n", -1));
    println(v["a"].size());
    out := json_value.new_object();
    out.put_string("k", "v").put_number("n", 5);
    println(out.to_pretty_string());
    println(json_writer.to_compact(out));

    // no annotation: std.data reflection reads and writes any plain class
    plain := json.to<address>("{\"city\":\"Rome\"}");
    println(plain.city + " " + json.of(plain));
}
```

Output:

```
{"user_id":7,"name":"ana","age":30,"lvl":"low","home":{"city":"Oslo"},"tags":["a"]}
9 bo high true
refused: `age` must be at most 150: it is 200
true
hi -1
3
{
  "k": "v",
  "n": 5
}
{"k":"v","n":5}
Rome {"city":"Rome"}
```

Rules for `@json`:

| Topic | Rule |
|---|---|
| Fields allowed | text, bool, every number type, an enum (written as its NAME), a class with `@json`, the dates and times of `std.time`, `list<...>`, maps (`hash_map<string, x>`), any of them with `?`. Any other field type is a compile error naming the field |
| Reading | the object is made with its constructor without parameters, then each member found is set. A member the text lacks, or has as `null`, keeps what the constructor gave; a member the class has no field for is skipped (unless `@json(strict: true)`) |
| Checks | `@required`, `@min(n)`, `@max(n)`, `@min_length(n)`, `@max_length(n)`, `@pattern("regex")` in front of a field: a text that breaks one throws `json_exception` naming the field (shown above); a `@server` answers `400` |
| Whole numbers | a field that holds whole numbers refuses `5.5`; `5.0` is accepted |
| Generics | `@json class page<t> { items : list<t> ... }` works: `page<user>.from_json(text)` |
| Schema | `user.json_schema()` gives the JSON Schema text |

`json_value` (the tree): `json.parse(text)`; `v["name"]` and `v[2]` (index operators); `v.string_or("k", "?")`, `v.long_or`, `v.number_or`, `v.bool_or`; `v.has("k")`, `v.keys()`, `v.size()`; `v.as_string()`, `v.as_long()`, `v.as_number()`, `v.as_bool()`, `v.is_null()`. Building: `json_value.new_object()` / `new_array()`, then `put_string(name, s)`, `put_number(name, n)`, `put_bool`, `put(name, value)`, `add(value)` (they return the object, so they chain). Output: `v.to_pretty_string()`, `json_writer.to_compact(v)`. A wrong kind or a missing path throws `json_exception`.

### 7.7 SQL: `std.sql` and Keystone

`std.sql` is one set of classes for SQLite, PostgreSQL and MySQL. Only SQLite was run for this guide (doc/SQL.md says the network drivers were checked against fake servers, not real ones). `?` is the placeholder in every database; never paste a value into the statement text. `databases.open(url)` gives a pool: `"sqlite::memory:"`, `"sqlite:relative.db"`, `"sqlite:///abs/path.db"`, `"postgres://user:pw@host:5432/db"`, `"mysql://user:pw@host/db"`.

```sharp
mod main;

import ( std.io, std.sql )

class item { id : long = 0; name : string = ""; price : double = 0; }

def main() {
    pool := databases.open("sqlite::memory:");
    pool.sql("create table items (id integer primary key, name text not null, price real)").run();
    pool.sql("insert into items (name, price) values (?, ?)").with("lamp").with(19.5).run();
    pool.sql("insert into items (name, price) values (?, ?)").with("desk").with(120.0).run();

    cheap := pool.sql("select * from items where price < ?").with(20).all<item>();
    println("cheap: " + cheap.size() + " " + cheap.at(0).name);
    one := pool.sql("select * from items where id = ?").with(2).first<item>();
    println(one!!.name);
    println(pool.sql("select * from items where id = ?").with(99).first<item>() == null);
    println(pool.sql("select count(*) from items").integer());

    pool.transaction { tx ->
        tx.sql("update items set price = price + 1 where id = ?").with(1).run();
    };
    rows := pool.sql("select name, price from items order by id").rows();
    while(rows.next()) {
        println(rows.row().text("name") + " " + rows.row().float("price"));
    }
    pool.close();
}
```

Output:

```
cheap: 1 lamp
desk
true
2
lamp 20.5
desk 120
```

| Call | Meaning |
|---|---|
| `pool.sql("... ?").with(v).with(w)` | a statement; `with` takes text, `long`, `double`, `bool`, dates; also `with_null()`, `with_maybe(string?)`, `with_bytes(...)` |
| `.run()` | execute a statement that gives no rows |
| `.all<t>()`, `.first<t>()` | rows into a class (a column fills the field of the same name; `first` gives `t?`) |
| `.integer()`, `.float()`, `.text()`, `.exists()` | one scalar; `0` or `""` when there is no row |
| `.rows()` | a stream: `while(rows.next()) { rows.row().text("name") }`; also `list()`, `first_row()`, `each { }` |
| `row.text("c")`, `row.integer("c")`, `row.float("c")`, `row.flag("c")` | typed reads; they THROW `db_error` on NULL or on the wrong type; for nullable columns use `is_null`, `maybe_text`, `text_or(name, otherwise)` |
| `pool.transaction { tx -> ... }` | all or nothing: a block that throws rolls back; use `tx.sql(...)` inside |
| `pool.close()` | close the pool |

A `double` of `120.0` prints as `120`: Sharp prints a whole `double` without a decimal point.

Keystone (`std.keystone`) is a Room-style layer on SQLite: plain classes with annotations; the compiler writes the SQL plumbing and CHECKS EVERY QUERY AGAINST THE TABLES while the program is compiled.

```sharp
mod main;

import ( std.io, std.keystone )

@entity
class user {
    @primary_key(auto: true) id : long = 0;
    name : string = "";
    @index(unique: true) email : string? = null;
    age : int = 0;
}

@dao
class user_dao {
    @insert def add(person: user) : long;
    @update def change(person: user) : long;
    @query("select * from user where id = :id") def find(id: long) : user?;
    @query("select * from user where name like :pattern order by name") def named(pattern: string) : list<user>;
    @query("select count(*) from user") def how_many() : long;
}

@keystone(version: 1, entities: { user }, daos: { user_dao })
class app_data base keystone_database {
    def users() : user_dao;
}

def main() {
    data := app_data.memory();
    ana := new user();
    ana.name = "Ana";
    ana.age = 31;
    ana.id = data.users().add(ana);
    bob := new user();
    bob.name = "Bob";
    data.users().add(bob);
    println("id " + ana.id + ", total " + data.users().how_many());
    println(data.users().named("A%").at(0).name);
    println(data.users().find(77) == null);
    ana.age = 32;
    data.users().change(ana);
    println(data.users().find(ana.id)!!.age);
    data.close();
}
```

Output:

```
id 1, total 2
Ana
true
32
```

| Piece | Rule |
|---|---|
| `@entity` | a table named after the class (`@entity(table: "people")` to change it); every public field is a column; the class needs a constructor without parameters. `T?` is a nullable column, all others are NOT NULL |
| `@primary_key(auto: true)` | on a field; `auto: true` for a single `long` key that SQLite fills (0 means "not given yet") |
| `@index(unique: true)`, `@column(...)`, `@foreign_key(...)`, `@ignore`, `@embedded(...)` | more column rules (doc/KEYSTONE.md) |
| `@dao` | a class whose functions have NO body (in Sharp a class with bodiless functions is abstract; there is no `abstract` keyword). Each function has exactly one of `@insert`, `@update`, `@delete`, `@upsert`, `@query("sql")`, `@raw_query` |
| `@query("... :name")` | values go in as `:name`, one parameter of that name each; `?` is refused; a list parameter expands in `in (:ids)` |
| Results | one value, a list, an entity, or a `?` of those (`null` when no row); a non-null result with no row throws `keystone_exception` |
| `@keystone(version: 1, entities: { user }, daos: { user_dao })` | in front of a class `base keystone_database`; a function with no parameters that gives a DAO has no body and is written for you |
| Opening | `app_data.open("app.db")` (made when absent, migrated when older) or `app_data.memory()`; `data.transaction { ... }`; `data.close()` |
| Migrations | `@migrate(from: 1, to: 2) static def step(db: migration)`, or `auto_migrate: true` for steps that lose nothing |

A query that does not fit the tables is an error of the BUILD. With `select count(nope) from user` in the DAO above, the compiler prints this and builds nothing:

```
error[E0718]: `keystone_generator`: There is a problem with the query of `how_many`: no such column: nope
    in: select count(nope) from user
```

### 7.8 Files, CSV, other formats, compression and hashing

`file` holds a path: `new file("a.txt")`. The path is a property: `f.path` (not `get_path()`). There is NO `f.delete()`: use `f.remove()` for a file or an empty directory and `f.delete_recursively()` for a tree. `temp_files.create_directory("prefix_")` makes a scratch directory. Text: `f.write_text(s)`, `f.read_text()`, `f.read_lines()`, `f.append_text(s)`, `f.append_line(s)`, `f.write_lines(list)`, and `f.lines()` for one line at a time (`next()` gives `string?`, `null` at the end; `close()` when done). Bytes: `f.read_bytes()`, `f.write_bytes(bytes)` (bytes are `char[]`). Checks: `exists()`, `is_file()`, `is_directory()`, `mkdir()`. The static helpers of `file_utils` include `copy`, `move`, `delete`, `delete_tree`, `ensure_directory`, `list_tree`.

CSV (`std.data`): `csv.rows(file)` gives rows you index by column name (from the header row) or by position; `csv.read<t>(file)` fills one object per row, the header names the fields; `csv.write(file, list)` writes a header and a row per object (a field with a comma is quoted). Options by name: `separator: ';'`, `quote`, `trim`, `skip_empty_lines`, `header`. `csv_reader` and `csv_writer` work a row at a time.

```sharp
mod main;

import ( std.io, std.data )

class person { name : string = ""; age : long = 0; member : bool = false; }

def main() {
    dir := temp_files.create_directory("guide_");
    path := dir.path + "/people.csv";
    f := new file(path);

    // plain text
    f.write_text("name,age,member\nann,31,true\nbob,17,false\n\"lee, jr\",44,true\n");
    println(f.exists());
    println(f.read_lines().size());

    // csv: rows, by column name or position
    foreach(row in csv.rows(f)) {
        println(row["name"] + " is " + row[1]);
    }

    // csv: typed
    people := csv.read<person>(f);
    println("" + people.size() + " " + people.at(2).name + " " + people.at(2).member);
    adults := new list<person>();
    foreach(p in people) { if(p.age >= 18) { adults.add(p); } }
    out := new file(dir.path + "/adults.csv");
    csv.write(out, adults);
    println(out.read_text());

    // append and read a line at a time
    out.append_line("zed,60,false");
    lines := out.lines();
    while(true) {
        l := lines.next();
        if(l == null) { break; }
        println("> " + l!!);
    }
    lines.close();

    f.remove();
    out.remove();
    dir.delete_recursively();
    println(f.exists());
}
```

Output (the blank line after the first block is the file's own last line end, then `println`):

```
true
4
ann is 31
bob is 17
lee, jr is 44
3 lee, jr true
name,age,member
ann,31,true
"lee, jr",44,true

> name,age,member
> ann,31,true
> "lee, jr",44,true
> zed,60,false
false
```

The other formats (`std.data`; doc/FORMATS.md) read into the same `json_value` tree as JSON, so a class with `@json` goes through all of them: `toml.parse(text)` / `toml.write(value)`, `msgpack.encode(value)` / `msgpack.decode(bytes)`, `cbor.encode` / `cbor.decode`. Protocol Buffers are `@proto_message` classes in `std.proto`. YAML is NOT in the standard library (it is the package `yaml`).

- Compression (`std.compress`): `gzip.compress(bytes)` / `gzip.decompress(bytes)` (also `compress_text` / `decompress_text` and `compress_file` / `decompress_file`), and the same for `zstd`, `bzip2` (a level argument) and `lz4`; `tar.extract_file(...)`, `tar.pack_gzip(...)`. One-shot decompression stops at 256 MiB with `compress_limit_exception`. Streaming: `zstd_compressor`, `zstd_decompressor`, ...
- Hashing and random (`std.crypto`): `sha256.hex(text)`, `sha256.hex_of(bytes)`, `sha256.hex_of_file(file)`, `sha1`, `md5` (both broken: old checksums only), `sha512`, `sha3_256`, `blake2b`; `hmac.sha256_hex(key, message)`; `secure_random.hex(n)`, `secure_random.bytes(n)`, `secure_random.token(n)`, `secure_random.below(limit)`, `secure_random.uuid()`. Passwords: `password.hash(text)` (argon2id, a random salt; the result is the string you store) and `password.verify(typed, stored)`. NEVER store a plain hash of a password. Encryption, signatures and key files exist in `std.crypto` (doc/CRYPTO.md) and are not covered here.

```sharp
mod main;

import ( std.io, std.data, std.json, std.compress, std.crypto )

@json
class server { host : string = ""; port : long = 0; tags : list<string> = new list<string>(); }

def main() {
    // TOML in, MessagePack out, and back
    s := server.from_json(toml.parse("host = \"example.org\"\nport = 8080\ntags = [\"a\", \"b\"]"));
    println(s.host + " " + s.port);
    println(toml.write(s.to_json_value()));
    packed := msgpack.encode(s.to_json_value());
    println(sizeof(packed));
    println(server.from_json(msgpack.decode(packed)).tags.size());

    // compression: bytes in, bytes out
    text := "hello hello hello hello hello hello hello hello hello hello";
    gz := gzip.compress(text.data);
    println(sizeof(gz) < sizeof(text.data));
    println(gzip.decompress_text(gz) == text);
    z := zstd.compress(text.data);
    println(new string(zstd.decompress(z)) == text);

    // hashing and random bytes (no keys)
    println(sha256.hex("hello"));
    println(sha1.hex("abc"));
    println(hmac.sha256_hex("key", "message"));
    token := secure_random.hex(8);
    println(sizeof(token.data));
    println(sizeof(secure_random.bytes(16)));
    println(secure_random.below(10) < 10);
    stored := password.hash("hunter2");
    println("" + password.verify("hunter2", stored) + " " + password.verify("nope", stored));
}
```

Output (random values are not printed; the two `16` lines are the length of the text of an 8-byte hex token and the number of bytes asked for):

```
example.org 8080
host = "example.org"
port = 8080
tags = ["a", "b"]

36
2
true
true
true
2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824
a9993e364706816aba3e25717850c26c9cd0d89d
6e9ef29b75fffc5b7abae527d58fdadb2fe42e7219011976917343065f58ed4a
16
16
true
true false
```

`sizeof(x)` is the number of elements of an array (here a byte array). The empty line after the TOML text is `println` after a text that already ends in a line end.

### 7.9 Logging: `std.log`

`slog` is a structured logger: a time, a level, a message and typed attributes (`attr.text`, `attr.integer`, `attr.number`, `attr.flag`, `attr.mills`, ...). A handler writes the record: `text_handler` (logfmt lines), `json_handler` (one JSON object per line), `console_handler` (coloured, for people). They write to any `text_writer` (`new console_writer()`, a file writer, `new rotating_writer("logs/app.log").by_size(10000000, 5).daily(14)`). `l.with(attrs)` and `l.group("db")` return NEW loggers that add attributes. Levels are numbers: `log_level.trace`, `debug`, `info`, `warn`, `error`; a handler writes its level and above (info by default; `handler.set_level(log_level.debug)`). The default logger is used as `log.info("starting", attr.integer("port", 8080))` (coloured, to the console). Handlers can wrap handlers: `redacting_handler`, `sampling_handler`, `async_handler`, `multi_handler`, `level_filter`.

```sharp
mod main;

import ( std.io, std.log )

def main() {
    handler := new text_handler(new console_writer());
    handler.options().show_time(false);
    l := new slog(handler);
    l.info("request done", new attr[] { attr.text("path", "/users/7"), attr.integer("status", 200) });
    each := l.with(new attr[] { attr.text("service", "billing") });
    each.group("db").warn("slow query", new attr[] { attr.mills("took", 12) });
    l.debug("hidden at the default level");
}
```

Output (the time is left out by `show_time(false)`; normally every line starts with `time=...Z`):

```
level=INFO msg="request done" path=/users/7 status=200
level=WARN msg="slow query" service=billing db.took=12ms
```

The debug line was not written: it is below the default level. A `debug` call still evaluates its arguments; use `if(l.enabled(log_level.debug))` or `attr.lazy(...)` for costly ones.

### 7.10 Command-line programs

`def main(args: string[])` receives the arguments (with none given, `sizeof(args)` is 0); `def main()` with no parameter is also valid. `exit(code)` ends the program with that status. `environment.value("NAME")` gives `string?`; `environment.value_or("NAME", "default")`; `environment.has("NAME")`. Console input: `read_line()` (a whole line; `""` at the end of input), `read_passwd()` (typed characters hidden), `read_char()`, and the class `console` in `std.io.console` with `console.read_line_or_null()` (null at the end of input), `console.prompt("question ")`, `console.prompt_or(question, fallback)`, `console.read_int(question)`.

Reading until the input ends:

```sharp
mod main;

import ( std.io, std.io.console, std.system )

def main(args: string[]) {
    println("home set: " + environment.has("HOME"));
    println("mode: " + environment.value_or("SHARP_GUIDE_MODE", "default"));

    total : long = 0;
    while(true) {
        line := console.read_line_or_null();
        if(line == null) { break; }
        if(line!! == "") { continue; }
        total += line!!.to_long();
        println("running total " + total);
    }
    println("done");
    exit(total > 10 ? 1 : 0);
}
```

Output with the three lines `4`, an empty line and `9` on standard input:

```
home set: true
mode: default
running total 4
running total 13
done
```

`args_parser` (`std.system`) takes a command line apart: flags, options with values, positionals, defaults, and a generated help text. Declaring something twice or asking for an undeclared name is a program mistake and throws `illegal_argument_exception`; a bad command line throws `args_exception`. Here the "command line" is built by hand so the output is fixed; a real program passes `args` to `parser.parse(...)`.

```sharp
mod main;

import ( std.io, std.system )

def main(args: string[]) {
    println("got " + sizeof(args) + " arguments");

    // pretend command line (a real program passes `args`)
    line := new string[4];
    line[0] = "-v";
    line[1] = "--jobs=8";
    line[2] = "-o";
    line[3] = "out";

    parser := new args_parser("copytool", "Copies files with style.");
    parser.add_flag("verbose", 'v', "print what is being done");
    parser.add_option("jobs", 'j', "N", "how many copies run at once", "4");
    parser.add_required_option("output", 'o', "DIR", "where the copies go");
    try {
        parser.parse(line);
    } catch(e: args_exception) {
        println(e.get_message());
        println(parser.usage());
        exit(2);
    }
    println(parser.flag("verbose"));
    println(parser.number("jobs"));
    println(parser.value("output"));
    println(parser.help());

    println("your name?");
    name := read_line();
    println("hello " + name);
}
```

Output with `Ada` typed as input:

```
got 0 arguments
true
8
out
usage: copytool [options] --output DIR

Copies files with style.

options:
  -v, --verbose     print what is being done
  -j, --jobs N      how many copies run at once (default: 4)
  -o, --output DIR  where the copies go (required)
  -h, --help        show this help

your name?
hello Ada
```

A required option that is missing gives an `args_exception`:

```sharp
mod main;

import ( std.io, std.system )

def main(args: string[]) {
    parser := new args_parser("tool", "");
    parser.add_required_option("output", 'o', "DIR", "where");
    try {
        parser.parse(args);
    } catch(e: args_exception) {
        println(e.get_message());
        exit(2);
    }
}
```

Run with no arguments it prints `missing required option --output`.

Accepted forms: `--name`, `-n`, `--name value`, `--name=value`, `-nvalue`, `-abc` (several one-letter flags), `--` (everything after it is positional), `-` (a positional). `--help` and `-h` are understood without being declared (`parser.help_requested()`). Reads: `parser.flag("verbose")`, `parser.value("output")`, `parser.number("jobs")`, `parser.values(name)`, `parser.count(name)`.

`cli` is a PACKAGE, not part of the standard library (`hone install github.com/androdevcd/cli`, then `import ( cli )`). It declares commands on classes: `@command("serve", "help text")` on a class, `@option("port", "p", "help")`, `@flag(...)`, `@argument(...)` on its fields; `def run() : long` is what happens; `cli.run(args) { it.name("mytool"); it.command<serve>(); }` returns the exit code. This program was built here with the package's source files compiled together with it (not through `hone`; nothing was downloaded), with the command line built by hand:

```sharp
mod main;

import ( std.io, cli )

@command("serve", "Serve the folder.")
class serve {
    @option("port", "p", "The port to listen on") port : long = 8080;
    @flag("verbose", "v", "Say more") verbose : bool = false;
    @argument("folder", "The folder to serve") @optional folder : string = ".";

    def run() : long {
        println("serving " + folder + " on port " + port + (verbose ? " (verbose)" : ""));
        return 0;
    }
}

def main(args: string[]) {
    a := new string[3];
    a[0] = "serve"; a[1] = "-p"; a[2] = "9000";
    code := cli.run(a) {
        it.name("mytool");
        it.command<serve>();
    };
    println("exit " + code);
}
```

Output:

```
serving . on port 9000
exit 0
```

### 7.11 A minimal window: `std.guikit`

A GUI window cannot be shown in this environment. The program below was COMPILED as a normal build (which includes the `gui.run` call), and its `tests` block was RUN: `std.guikit.testing` drives a screen without opening a window, so the behaviour of the screen is verified although the window itself was not shown. The `gui.run` line was not run.

A screen is a class `base composable`; its `build()` returns the tree of widgets for the state as it is NOW; a button only changes a `state`, and the screen is built again. Containers are `column { }`, `row { }`, `stack { }` (the block lists the children; ordinary `if` and `for` work inside). `modifier()` carries layout (`fill()`, `padding(n)`, `width(n)`, `tag("name")`). Widget words are chained on the widget (`text("x").size(32).bold()`, `button("Go") { ... }.outline()`). Read and set a state with `.value`. A state shared by several screens is made with `gui.state(0)`.

```sharp
mod main;

import ( std.testing, std.guikit.*, std.guikit.testing )

class counter base composable {
    count := state(0);

    override def build() : element {
        return column(modifier().fill()) {
            text("count: " + count.value, modifier().tag("total")).size(32);
            row {
                button("-", modifier().tag("less")) { count.value -= 1; }.outline();
                button("Reset") { count.value = 0; }.plain();
                button("+", modifier().tag("more")) { count.value += 1; };
            }.gap(8);
        }.center().gap(16);
    }
}

def main() {
    gui.run("Counter", 360, 240, counter());
}

tests "counter_screen" {
    test "the plus and minus buttons change the count" {
        set_content(counter());
        on_tag("total").should_say("count: 0");
        on_tag("more").click().click();
        on_tag("less").click();
        on_tag("total").should_say("count: 1");
    }
}
```

Test output:

```
counter_screen
  ok    the plus and minus buttons change the count

all 1 tests passed
RESULT PASS prog (1 tests)
```

Widgets: `text`, `button`, `text_field(state)` (`.label`, `.hint`, `.password()`), `text_area`, `checkbox("words", state)`, `toggle(state)`, `radio`, `slider(state, low, high)`, `dropdown(state) { option("A"); }`, `progress(0.4)`, `image("file.png")`, `divider()`. Containers: `lazy_column`, `lazy_row`, `grid_fit(170) { }`, `wrap { }`, `card { }`; `spacer()` takes the room that is left. A test group's name is one word (letters, digits and `_`): `tests "counter screen"` is the error `E0107`, `tests "counter_screen"` is right; the test names inside may be sentences. More in doc/gui_guide.md.

## 8. The master list of mistakes

Every line below is a mistake that was made, or nearly made, while this guide was being checked against the compiler. Skim it
before you write code and again before you hand code over. Each item points to the part that explains it.

### Checklist before you answer
1. Does every file start with `mod <name>;`, then the `import ( ... )` line(s) it needs?
2. Did you compile it with `sharpc` and fix every error, starting with the first one?
3. If you wrote tests, did you build them with `-tests` and run them?
4. Did you write names you were not sure of? Look them up in the library source (section 1.9) and compile.
5. Did you keep to this file's spellings (`self`, `foreach(x in y)`, `:=`, `base`, `override`, text first in `+`)?

### Tools (Part 1)
- `sharpc -V` shows the version; `--version`, `--help` and `-h` do not work on `sharpc`. Help is `sharpc --h`.
- Forgetting `mod <name>;` at the top of a file (E0390).
- Looking for a `.exe` or `.jar`: compiled output has no extension; run it with `sharp <file>`.
- Tests run only in a `-tests` build (`-run` runs it at once). A normal build drops them, and `main` is not called in a tests build.
- A project folder (`sharpc -p`) reads `settings.json`; `-o` is overruled by its `output` with a warning.
- `sdb` has no `run` command; the program starts stopped, so use `continue` (or `-run` on the command line).
- Editing `packages.lock` by hand, or expecting `hone add` to download: run `hone install owner/name` first, `hone add` after.
- Treating warnings as noise: W1054 (a `long` cut down to `int`) is real data loss.
- Fixing the LAST error first. Fix the first one (especially a syntax error E0101) and recompile.
- Not reading the `= help:` lines, which usually contain the fix.

### Language basics (Part 2)
- There is no `var`, `val`, `let`, `final`, `void`, `float`, and no `T x = v;`. Declarations are `x := v;` or `x : T = v;`.
- Arrays have `sizeof(a)`, not `.size()` or `.length`. Strings have `.size()` and `.length()` (counted in UTF-8 bytes).
- Whole division: `d : double = 7 / 2` is `3`. Write `7 / 2.0`. Division by a whole zero throws `invalid_operation_exception`
  (not `arithmetic_exception`).
- `**` always gives a `double`, groups from the right, and `-2 ** 2` is `4`. `7.5 % 2` is a whole-number remainder.
- Integers wrap without an error. `int` arithmetic is done wide and cut to 32 bits only when stored. No `float`, no
  literal suffixes, no `0b` literals.
- `x as T` on numbers truncates then wraps and binds tighter than `/`. `n as string` and `n.to_string()` on a plain number are
  errors: use `"" + n`.
- `println(char)` prints a number. `s[i]` is a `char_ref`; use `s.at(i)`, and `"" + c` to print the letter.
- Text on the LEFT of `+` takes numbers and bools; a number on the left is an error (E0511). `<` on text is an error: use `compare_to`.
- `"$name.size()"` interpolates only `name`; write `"${name.size()}"`.
- Plain numbers have no members and cannot be stored in an `object`. Use the `*_ref` boxes only where an object is needed.
- `long?`, `double?` and `bool?` work only with `==`, `?:`, `!!` and `with`; `println` does not take them.
- No smart casts, neither for `!= null` nor for `is`. No safe cast (`as T?` still throws). No `?: throw`.
- A non-null object, array or list field without a value is E0727: give it a value, use `?`, or `excuse`. A local of a class
  type declared without a value must be assigned on every path before it is read (`E0729`), unless it is `excuse`.
- `new person[5]` is `E0731`: the items would all be null. Write `new person?[5]` (an array whose items may be null; `person?[]`), `array_of(5, { i -> new person() })`, or `new person[] { a, b }`; `require_no_nulls(items)` turns a filled `person?[]` into a `person[]`. Numbers, `string` and `object` arrays are as before. `x := null;` is `E0618`. `maybe as person` throws `nullptr_exception` at the cast when it is null. A static or global that starts from one written after it is `E0732`.
- `when` is a statement: no fall through, no value, no `is` or range clauses. Use `foreach` for items and the C `for` to count.
  There is no `0..10`; a range is `new range(a, b)` from `std.util` (end included).
- `catch(e: T)` needs a name and a type. The message is `e.get_message()`. `catch(e: exception)` also catches an `error`.
- A function with a result type needs a `return` on every path (E0605). `def` inside a function is an error.
- `get`, `set`, `local`, `inline`, `base`, `short`, `single` are reserved words and cannot be names.
- A lambda with no parameters needs the arrow: `{ -> stmt; }`. Without it `{ stmt; }` is an array literal.
- `abs`, `sqrt`, `min`, `max`, `pow`, `PI` need `import ( std.math )`; `range`, `optional`, `uuid` need `std.util`.

### Classes and generics (Part 3)
- Use `self`, not `this`; `class a base b : iface`, not `extends`/`implements`; `<T base animal>` for a constraint.
- There is no `abstract`, `virtual`, `open`, `final`. Only a function declared without a body is chosen by the object's class at
  run time; a function WITH a body is hidden (not overridden) by a same-name function in a subclass.
- Write `override` on every implementation of an interface function or of a body-less function (E0344). Write
  `override def to_string()`; without `override` it silently hides it, and `println(obj)` prints `null`.
- `new c()` is always accepted, even if you wrote only constructors with parameters: an empty constructor is added and none of
  your code runs. Always write `-> base(...)` when the base class has only parameterized constructors (otherwise the base
  constructor is silently skipped). Constructors cannot call other constructors of the same class (`-> self(...)` is an error).
- `private` also shuts out subclasses; `protected` is open to the whole module.
- `==` on objects is identity unless `operator==` is defined; with only `operator==` written, `!=` is NOT its negation (write
  it too). `@data` gives field equality.
- A getter alone does not make a field read-only (`x.ro = 4` from outside compiles).
- Two imported modules with a class of the same name give no error: the first import wins (functions give E0520).
- Instance functions cannot be used as values (E0804); only module and static functions.
- `it` works only in a trailing block (`f(3, { it + 1 })` is E0809). A one-statement lambda is its own result; more than one
  statement needs `return`. A lambda whose body is only another lambda is a syntax error.
- Function types are `(args)(result)`, with no arrow.
- `list<T>` has no `.each`: use `foreach`. An annotation's array value has no `.size()`: use `sizeof(...)`.
- Mixing positional and named annotation values is E0983. A function reached only through an annotation is dropped (W1049): add `@keep`.
- Qualification is `module#name`, not `module.name`. Imports have no semicolon.

### Library (Part 4)
- Forgetting an import: `hash_set`, `queue`, `stack`, `tree_map` need `std.collections`; `file`, `path`, `thread` need `std.io`;
  `regex` needs `std.text`; dates and durations need `std.time`. The compiler's error names the import.
- `list<long>` and `list<int>` have no `sum()`, `max()`, `sorted()`: use `sum_of { it }`, `max_of { it }`, `sorted_by { it }`.
  The block of `sum_of`/`sorted_by`/`min_by` must return a plain number (an `int_ref` gives E0410: use `.value`).
- `list.sort()` needs a comparator: `{ a: long, b: long -> (double) return a - b; }`.
- `foreach(e in hash_map)` is an error: use `.entries()`, `.keys()`, `.values()`. `for(x in list)` is an error: use `foreach`.
- `map[key]` throws `no_such_element_exception` for a missing key; `at(key)` gives `v?`; `get_or(key, fallback)` is the safe read.
- `string_builder.append(42)` appends the CHARACTER with code 42; use `append_int(42)` or `append("" + 42)`.
- `println` of a `long?`/`double?`, a `string[]`/`object[]`, or a `char` is wrong: use `?:`, `list_of(array)`, `"" + c`.
- `split()` returns `string[]` (use `sizeof`, or `list_of(parts)`).
- Type arguments of `collections<T>`, `optional<T>`, `either<L,R>`, `pair` must be object types or `*_ref` classes
  (`collections<long_ref>`), not plain `long`/`double`.
- Number literals in a dictionary literal `{ "a": 1 }` are `int_ref`: `sum_of { it.second.value }`.
- `new double[2][2]` is not a 2D array. There are no arrays of arrays.
- A String's `size()` counts UTF-8 bytes; use `unicode_text` for characters as a person sees them.
- Regex backslashes are doubled in string literals (`"\\d+"`). `regex.find` returns a nullable; `find_all` an array.
- io functions throw `io_exception` (a missing file); `new file("")` throws `nullptr_exception`. `file` has `remove()`, not
  `delete()`, and the `path` property, not `get_path()`.
- Months are 1..12; time values are immutable (`plus_*` returns a new value); inject a `clock` for testable code.
- Two JSON routes: `@json` (compile-time, `to_json()`/`from_json()`) and reflection (`json.to<t>()`, `json.of()`); `json_value` for trees.
- `thread` is lower case (`thread.sleep(ms)`) and needs `std.io`. `console`, `rand_*`, `utc_mills`, `exit` need no import.
- `read_line()` gives `""` at end of input; `console.read_line_or_null()` gives null.

### Tests, mocks and DI (Part 5)
- Do not invent `@Test`, `assertEquals`, `@Inject`, `@Singleton`, `scoped`, or `class ... : test_case`. Tests are
  `tests "g" { test "n" { } }` and checks are `expect(...)`. `import ( std.testing )` is required.
- `expect(bool).should_be(false)` does not compile: use `expect_true(b)` / `expect_false(b)`.
- `expect(list_a == list_b)` compares identity; `expect(a).should_be(b)` compares contents.
- `expect_throws<e>() { ... };` needs the `()` and the trailing `;`. `tests "g" { }` takes no `;`.
- `test`/`tests` take a string literal; a group name is ONE word (a space is E0107). A `test` cannot sit inside another test,
  a class, a function or an `if`: use `skip_test("why")`.
- A group's variables are shared across its tests and are NOT reset: assign them in `before_each`.
- `mock<>`, `given`, `verify`, `subject<>` and `test_*()` work only inside tests; elsewhere they throw `illegal_state_exception`.
- `given { }` and `verify { }` hold exactly one call on a mock. The last matching `given` wins. A mocked function that returns
  an object and has no `given` fails the test.
- Mocking a class does not run its constructor; statics, operators and property accessors are not mocked.
- An `inject` variable is never assigned in code (E0715). `get<t>()` or `inject` with no provider is a compile error (E0903/E0906).
- DI has only `single`, `factory` and named definitions; there are no scopes. An unnamed `single` is lazy. When two
  components provide one type the first declared wins (W1013).
- A definition is found by its exact written type; `provide<t>()` swaps only definitions written as `replaceable<t>()`.
- A test stand-in that was not set up fails the test: a command or HTTP route the test did not mention fails it.

### Concurrency (Part 6)
- `async`/`await` keywords and `synchronized` do not exist. Use `deferred { }.await()`, `@async`, `lock(obj) { }`.
- `channel<long>` and `channel<int>` do not work: use `long_ref`, `int_ref` or `string`; a received value is `t?` (use `n!!` or `receive_or_null()`).
- When `main` returns, running threads die: `join()` them. `thread.interrupt()` kills the thread; for coroutines use `job.cancel()`
  with cancellation points. A CPU-only coroutine loop is never cancelled unless it calls `ensure_active()`.
- Do not `delay`, wait on a channel, or `join` inside `lock(obj)`: use `mutex`. `mutex`, `rw_lock`, `keyed_mutex` are not
  reentrant; `lock(obj)` is.
- Nesting `run_blocking`, `coroutine_scope`, `with_timeout`, `mutex.with_lock`, `once.run` directly inside the same kind is
  `illegal_state_exception`.
- `check-then-act` on a map: use `put_if_absent`, `compute`, `get_or_create`.
- `wait_group.add` before the work starts (`wait_group.go` adds for you). `retry.times(n)` counts all tries. An expression
  lambda to `retry.call` needs `call<t>(...)`.
- `@async` must be the top annotation; the companion function is `name_` (trailing underscore).
- A scheduler needs `start()`; tests use `manual_clock` + `inline_runner` + `run_due()`.
- `-profile locks` reports a deadlock; without it a deadlocked program hangs silently.
- `foreach(x : list)` is wrong: it is `foreach(x in list)`.

### Web, data, files (Part 7)
- Handlers return nothing: they answer with `it.text`, `it.json` or `it.status(n).text(...)`.
- `http.GET` does not throw for 404 or 500: check `.status`, or use `require_ok()` or an `http_service`.
  `http_status_exception` (the server answered) is a child of `http_exception` (no answer): catch the child first.
- A `@server` class has `start(port)` with one argument, listening on all addresses; `host().start(0, true)` is localhost only.
- `@json` is needed on any class used as a request body, an answer, with `response.json<t>()`, or with `@api`, and it needs a
  no-argument constructor. Enums travel as their NAME.
- A `?` result is a 404 or null. A missing required query or header is a 400 and the function is not called.
- SQL: use `?` placeholders; never build SQL from values. Typed row reads (`text`, `integer`) throw on NULL: use `text_or`/`maybe_*`.
- A Keystone DAO is a class with no function bodies; queries use `:name`, not `?`; a bad query is a COMPILE error.
- Passwords: `password.hash` / `password.verify`, never a plain hash.
- A GUI window cannot be checked by running it headless: test the screen with `std.guikit.testing`.
- Packages (`cli`, `yaml`, ...) come from `hone`, not the standard library.

