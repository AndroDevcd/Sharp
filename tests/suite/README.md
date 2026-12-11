# Sharp test suite

Tests for the Sharp compiler, runtime and standard library, written in Sharp. The whole suite is
ONE program: a project (`settings.json`) of test declarations - `tests "..." { }` and
`test "..." { }` (compiler/doc/tests.md) - built as a tests build, whose folders hold the tests.

```
tests/suite/
    settings.json    the project: its program is build/outputs/suite_tests; the whole folder is its
                     tests folder ("tests_folder": ".")
    main.sharp       declares the root group, `suite`
    language/  control/  functions/  classes/  generics/  arrays/  strings/
    exceptions/  concurrency/  jit/  library/          the groups, one folder each
    helpers/         what several groups need that is not a test (run_isolated ...)
    isolated/        tests that need a process of their own: programs of their own, built beside
                     the suite (not part of the project)
    known_bugs/      behaviour that is known to be wrong today (not part of the program)
```

## Running it

With what is in the repository now - its VM, compiler and library, never the installed ones -
from the top of the repository:

```
python3 test.py suite                                      every test
python3 test.py suite suite.library                        a folder and everything in it
python3 test.py suite suite.library.collections.queues     one group
python3 test.py suite suite.jit suite.strings              several
python3 test.py suite O                                    built with -O
python3 test.py suite windows                              on the Windows VM too (on Windows)
```

Every script builds it the same way, with `suite_build` of compiler/tests/suite_program.sh: the
project with `-tests`, and each program of `isolated/` with the same compiler and options, copied
into one folder beside the suite.

By hand, with an installed Sharp (the isolated programs are left out then, and their tests fail):

```
sharpc -P tests/suite -tests
cd tests/suite
sharp build/outputs/suite_tests
sharp build/outputs/suite_tests -test-only suite.library.collections
sharp -nojit build/outputs/suite_tests
```

The suite is always built with the standard library of the repository, not the installed one: its
`settings.json` says so (`"standard_library": "../../stdlib"`). The installed compiler and VM are
the ones that build and run it here; `python3 test.py suite` uses the repository's for those too.

Run it with `tests/suite` as the current folder. `-test-only` may be given more than once, and a
group may be named by the end of its name (`queues` for `suite.library.collections.queues`; when
several groups end that way the run fails and lists them by their full names). A name
that matches no group makes the run fail, so a typing mistake never passes with nothing run.

The program prints a line for every test (`  ok    ...`, `  FAIL  ...` with what went wrong), then
the full names of the failed ones under `failed:`, and last `all N tests passed` or
`K failed, P passed (N tests)` and the line `RESULT PASS suite` (or `RESULT FAIL ...`). The exit
code is 0 when every test passed, 1 otherwise. The whole of it runs in seconds.

A complete check is four runs: built plain and with `-O`, each run with the JIT and with `-nojit`.
`python3 test.py vm full` does that (test 8 of `test.py`), and when a run dies without
its summary it runs it again one top-level group at a time, to name the group that crashes.

## Folders are groups

A group's name is its path, with dots: the folder `library/collections` is the group
`suite.library.collections`, and the file `queues.sharp` in it is the group
`suite.library.collections.queues`. Naming a group runs it and every group inside it.

Every folder has an `entry.sharp` that declares the folder's group, empty:
`tests "suite.library.collections" { }`, and `main.sharp` declares `suite`. A file's group names
its folder's as its parent (the dotted name), and the compiler finds every one: there is no list
to add a file to. Within a folder the files run in the order of their paths.

A group's name is one word of letters, digits and `_`.

## Adding a group

A new file in the folder it belongs to, with the module of its path and one group, declared with
its full name:

```
mod suite.library.collections.stacks;

import ( std.testing, std.collections )

/** std.collections - stack: the last one in is the first one out */
tests "suite.library.collections.stacks" {
    s := new stack<int>();
    s.push(1); s.push(2);
    test "peek gives the last one pushed" { expect(s.peek().value).should_be(2); }
    test "pop takes it off" { s.pop(); expect(s.size()).should_be(1); }
}
```

That is all: nothing else names it. A new folder is the same one level up: an `entry.sharp` with
the module of the folder (`mod suite.library.rings;`) and `tests "suite.library.rings" { }`.

## Writing tests

- Tests are written with the standard testing library, `std.testing`, and nothing else: `test`,
  `expect(...).should_be(...)`, `expect_true`, `expect_null`, `fail_test` ... (its documentation
  lists them). There is no checking helper of the suite's own.
- Code that several groups need and that checks nothing - a way to start a child process, a
  shared fixture - goes in `helpers/` (`import ( suite.helpers )`).
- Write the expected value out by hand; do not compute it with the code under test.
- A test gives the same result every time: no clocks, no random numbers, no thread timing.
- A test that works with files does it in a folder of its own under /tmp and removes it at the
  end. (Two runs of the program at once would spoil each other's files: the test scripts never
  start it twice at the same moment.)

## Tests that need a process of their own

Some tests start a child process, or check what happens outside any group. They live in
`isolated/`, which the project leaves out (`"ignore_folders"`): each file there is a program of its
own, built by `suite_build` into the folder the suite's program is copied to:

| `isolated/<name>.sharp` holds | built as |
|---|---|
| test declarations | `isolated_<name>`, a tests build of that file alone |
| ... and a `main` | also `isolated_<name>_child`, a normal build: its `main` is the child its tests start (a tests build never calls `main`) |
| a `main` only | `isolated_<name>`, a normal build (a child a group of the suite starts) |

So a file whose tests need a child that runs no group - one with a small memory limit, one that
waits for a signal, one that prints and ends - writes that child as its `main`, and its tests start
`program_folder() + "/isolated_<name>_child"`. The children of testing_ide are whole test programs,
so they are files of their own (`testing_ide_child.sharp`, `testing_ide_names.sharp`).

In the whole run each of them is one test, in the group it belongs to, that starts it with
`run_isolated` (`suite.helpers`, with `-only-failures`) and expects it to pass:

```
test "the subprocess tests pass, in a process of their own" {
    ran := run_isolated("subprocess");
    expect(ran.code).named("isolated_subprocess said:\n" + ran.said).should_be(0);
    expect(ran.said).should_contain("RESULT PASS isolated_subprocess (");
}
```

(The ARM test under qemu leaves these groups out: qemu runs one program, and the child would be
an ARM program started without it.)

## Known bugs

`known_bugs/` holds what is still open, and what is the way it is on purpose: a bug with a
reproduction gets a file there, expected to fail, and not part of the program. When it is fixed,
its checks move into the group they belong to and it leaves the list. `known_bugs/README.md`
says what is in it.
