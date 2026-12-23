<div align="center">

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="doc/logo-dark.png">
  <source media="(prefers-color-scheme: light)" srcset="doc/logo-light.png">
  <img src="doc/logo-light.png" alt="Sharp" width="340">
</picture>

# The Sharp Programming Language

**Dependency injection, mocks, tests and GUI apps, all built in.**

[Website](https://androdevcd.github.io/sharp/) · [Install](#install) · [Getting Started](GETTING_STARTED.md) · [Examples](examples) · [Documentation](#documentation) · [Building from Source](#building-from-source)

</div>

---

Sharp ships with the tools most projects have to piece together from third-party libraries.
Programs compile with `sharpc` and run on the Sharp VM, on Windows and Linux (x86-64 and ARM, Raspberry Pi included).

This repository holds the compiler, the VM, the standard library, the package manager and the documentation.

## Why Sharp?

- **Dependency injection built in:** write `inject`, say how it is made in a `component`, and you're done. No framework, no container.
- **Mocks and tests out of the box:** `mock<engine>()` for any interface or class, `subject<car>()` for a class with everything it injects mocked, and `std.testing` comes with the language.
- **Tests without the outside world:** one line puts the disk, the clock or the network in the test's hands; the code under test doesn't change.
- **Coverage, a profiler and a debugger built in:** `-coverage`, `-profile` and `sdb` work on every program.
- **Code the compiler writes for you:** `@json` gives a class its JSON, `@api` turns an interface into a web client and `@server` into a server. These are ordinary library code, and your library can have generators of its own.
- **GUI apps in a few dozen lines:** `std.guikit` - change the state and the screen follows.
- **Concurrency that scales:** coroutines and channels run thousands of tasks on a few threads.
- **Modern by default:** null safety, generics, closures and type inference.
- **Packages and versions:** `hone` installs libraries straight from GitHub, finds them in the package index, locks them by hash, and keeps more than one Sharp on a machine.
- **A standard library with the batteries in:** cryptography, HTTPS servers, SQL databases, compression, logging, time zones, images and more ([the manuals](#documentation)).

## Install

Download the archive for your system from the [latest release](https://github.com/AndroDevcd/Sharp/releases/latest), unpack the whole of it, then run the installer:

| System | Archive | Command |
|---|---|---|
| **Windows** (x86-64) | `sharp-<version>-windows-x64.zip` | Double-click `windows\win-install.cmd` |
| **Linux** (x86-64) | `sharp-<version>-linux-x64.tar.gz` | `tar xzf` it, then `bash linux/unix-install.sh` |
| **Raspberry Pi**, 64-bit OS | `sharp-<version>-linux-arm64.tar.gz` | the same |
| **Raspberry Pi**, 32-bit OS | `sharp-<version>-linux-arm32.tar.gz` | the same |

The installer needs no administrator rights. Open a new terminal afterwards so that `sharp`, `sharpc`, `sdb` and `hone` are on
your `PATH`. On a Linux the archives do not run on (an older one, another CPU), build it on the machine itself:

```
git clone https://github.com/AndroDevcd/Sharp.git
cd Sharp
python3 build-scripts/install_from_source.py
```

## Hello, world

Save this as `hello.sharp`:

<!-- example: hello -->
```javascript
mod app;

def main() {
    name := "world";
    println("hello, $name!");
}
```

Compile it, then run it:

```
sharpc hello.sharp -o hello
sharp hello
```

<!-- output: hello -->
```
hello, world!
```

## Dependency injection, mocks and tests, together

A car needs an engine. The car asks for one with `inject`; one `component` says how an engine is made. In a test,
`subject<car>()` makes a car whose engine is a mock - no interface to extract, no mock to declare.

<!-- example: car_engine tests -->
```javascript
mod app;

import ( std.testing, std.di )

class engine {
    def start() : string { return "vroom"; }
}

class car {
    inject motor : engine;                  // the car asks for an engine; it never builds one

    def drive() : string { return "driving: " + motor.start(); }
}

component garage {
    single { new engine() }                 // the one place that says how an engine is made
}

def main() {
    println(car().drive());                 // driving: vroom
}

tests "car" {
    test "driving starts the engine" {
        my_car := subject<car>();           // a car whose engine is a mock

        given { my_car.motor.start(); }.returns("purr");

        expect(my_car.drive()).should_be("driving: purr");
        verify { my_car.motor.start(); }.once();
    }
}
```

`sharpc car.sharp -o car` builds the program, with a real engine. `sharpc -tests car.sharp -o car_tests` builds the
tests instead, and the compiler writes the program that runs them:

<!-- output: car_engine -->
```
car
  ok    driving starts the engine

all 1 tests passed
```

There is much more: web APIs from an interface, JSON from a class, GUI apps, coroutines, the debugger. The
[Getting Started guide](GETTING_STARTED.md) walks through the language, the [website](https://androdevcd.github.io/sharp/)
has the guides and the whole library, and [examples](examples) has programs to run.

## Performance

Sharp runs on its own VM with a machine-code compiler; with `-O` it is in the same league as the JIT-compiled languages.
[The benchmarks](doc/benchmarks.html) put it next to ten other languages, and `benchmark/` has the programs to measure it
again on your machine.

## Documentation

| Resource | What you'll find |
|---|---|
| [Getting Started](GETTING_STARTED.md) | Your first program, classes, generics, null safety, tests and a window |
| [AI.md](AI.md) | One file to give an AI model so it can write Sharp: install, language, library, tests, mistakes to avoid |
| [The website](https://androdevcd.github.io/sharp/) | The guides and every module of the standard library |
| [Examples](examples) | Sample programs, [GUI apps](examples/gui), and [tests and mocks](examples/testing) |
| [Language by example](tests/suite) | The language's own tests: a small, commented file for each feature |
| [The GUI guide](doc/gui_guide.md) | Windows, screens, layout, widgets, view models, and how to test a screen |
| [Annotations and generators](compiler/doc/annotations.md) | Annotations of your own, and code the compiler writes from them |
| [The debugger, sdb](debugger/doc/sdb.md) | Breakpoints, stepping, threads and coroutines, coverage, the profile |
| [Calling C](compiler/doc/extern.md) | `extern` blocks: C functions and structs straight from Sharp |
| [Packages and versions: hone](doc/HONE.md) | Installing packages, version ranges, the lock file, and Sharp versions side by side |
| [Keystone](doc/KEYSTONE.md) | A Room-style SQLite layer: entities, DAOs, queries checked while compiling, migrations |
| [Databases](doc/SQL.md) | `std.sql`: SQLite, PostgreSQL and MySQL / MariaDB |
| [Servers and networking](doc/HTTPS.md) | HTTPS servers; [middleware and extras](doc/NET_EXTRAS.md), [rate limits](doc/RATE_LIMIT.md), [IPC](doc/IPC.md) |
| [Cryptography and certificates](doc/CRYPTO.md) | `std.crypto`; [certificates and tokens](doc/PKI.md) |
| [More of the library](doc) | [compression](doc/COMPRESSION.md), [formats](doc/FORMATS.md), [images](doc/IMAGES.md), [logging](doc/LOGGING.md), [observability](doc/OBSERVABILITY.md), [sync](doc/SYNC.md), [time zones](doc/TIME_ZONES.md), [Unicode](doc/UNICODE.md), [I/O](doc/IO_AND_RESILIENCE.md) |
| [Change list](doc/CHANGELIST.md) | What changed in each version, and what is in development |
| [Testing Sharp](doc/TESTING.md) | Which test command to run, and when |
| [Building Sharp](build-scripts/README.md) | How to build, test and release Sharp |
| [CLion / IntelliJ plugin](tools/clion-plugin) | Editor support for Sharp |

## Building from Source

Sharp builds on Linux or WSL. Install the prerequisites, build, then run the tests your change can affect:

```
sudo apt install g++ rsync python3 libsdl2-dev
python3 build-scripts/build.py
python3 test.py check
```

`python3 test.py help` lists what can be tested; [Testing Sharp](doc/TESTING.md) says which command to run when. The
compiler is written in Sharp and is built from a pinned snapshot of itself: see [Building Sharp](build-scripts/README.md).

## Repository Layout

| Component | Language | Location |
|---|---|---|
| Virtual machine | C++ | [`runtime`](runtime) |
| Compiler | Sharp | [`compiler`](compiler) |
| Debugger (`sdb`) | C++ | [`debugger`](debugger) |
| Standard library | Sharp | [`stdlib`](stdlib) |
| Package manager (`hone`) | Sharp | [`hone`](hone) |
| CLion / IntelliJ plugin | Kotlin | [`tools/clion-plugin`](tools/clion-plugin) |
| Tests | Sharp | [`tests`](tests), run by [`test.py`](test.py) |
| Examples | Sharp | [`examples`](examples) |
| Benchmarks | many | [`benchmark`](benchmark) |
| Build scripts | Python | [`build-scripts`](build-scripts) |
| Documentation | Markdown | [`doc`](doc) |

## License

Sharp is open source under the [Apache License 2.0](LICENSE). Code from other projects that ships with it, and its terms, are in [THIRD_PARTY_LICENSES.txt](doc/THIRD_PARTY_LICENSES.txt).
