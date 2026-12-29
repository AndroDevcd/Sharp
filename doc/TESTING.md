# Testing Sharp: which command, when

This page is about the repository's OWN tests, run through `test.py`. It says nothing about how you write tests
for your own Sharp program. Those are declared in the source, next to the code:
`tests "group" { test "name" { expect(...) ... } }`; `sharpc -tests` builds the tests instead of `main`
(add `-run` to run them). The language guide is `GETTING_STARTED.md` (tests are shown there) and `AI.md`
(the flags of `sharpc` and the testing library).

One command runs every test: `test.py` at the top of the repository (`python test.py ...` on Windows,
`python3 test.py ...` on Linux / WSL). `python test.py help` lists everything.

## The four tiers

| tier | command | what it does | time |
|---|---|---|---|
| A pinpoint | `test.py try <file>`, `test.py suite <group>`, `test.py hone <group>` | one program, one group of the suite | seconds to two minutes |
| B check | `test.py check` | the files you changed (git) -> suite groups through `tests/test_map.txt`, run in FAST mode, plus a smoke set (language, control, functions, strings, collections, ...), on this machine's own system | about a minute or two when the compiler and the VM are built already; a compiler change rebuilds the compiler in WSL first |
| C before a push | `test.py check --all-groups --both` | every group of the suite in fast mode, Windows VM and Linux VM | a few minutes on each system |
| D nightly | `test.py nightly` (`test.py full` is the same, with a warning) | everything: the suite four ways, kind checks, codegen, self-hosting, collector stress, the ARM JIT under qemu (smoke first, then the whole library), the Windows half, plugin, hone | HOURS (most of it the ARM JIT under qemu) |

EVERY run ends with how long it took, as its very last line (`took ...`).

THE OPTIMIZER'S PROOFS (array guards, bounds checks) take the null test and the length test out of the x64 machine code. A wrong proof is memory read or written outside an array, which shows nowhere. Test 24 (`test.py only 24`, part of `vm full` and the nightly) runs the suite's -O program with `SHARP_X64_UNCHECKED=check`: the tests stay in the code and a wrong proof is a crash (SIGILL, with the stack). The same switch by hand: `SHARP_X64_UNCHECKED=check test.py suite suite.jit O` (on Windows also `WSLENV=SHARP_X64_UNCHECKED`).

THE OPTIMIZING COMPILER'S CODE is given to the functions a program spends its time in, and which ones those are changes with the machine and the moment: a fault in it shows in one run and not in the next. Test 26 (`test.py only 26`, part of `vm full`, and of a release on GitHub) runs the suite's -O program on the debug VM with `SHARP_OPTIMIZE=all`: every function gets that code as soon as it can, and runs it from its next call on. A test of it has to call its function more than once.

Options of `check`: `--linux`, `--windows`, `--both`, `--all-groups`, `--plan` (say what would run, run nothing),
`--files a b` (as if these files were the changed ones), `--groups` (list every group), or group names
(`test.py check suite.library.net`). It prints the changed files, the groups picked and why, the estimate and the memory plan,
builds only what changed (compiler: WSL, handed to Windows; Windows VM when `runtime/` changed; fingerprints in
`build/test/check_stamps.json`), and ends with one line: `CHECK: PASS` or `CHECK: FAIL`, with the number of tests.
Files no rule covers are listed as `unmapped` and fall back on the part that owns them.

## Where the time goes

A good part of a suite run is compiling its one program. Of the tests, the slow ones are in the library's network, file,
process and concurrency groups (the language groups take almost nothing). `test.py suite -test-times 70`
(or `SHARP_TEST_TIMES=1`) prints the slowest tests and each group's time after the summary.

The suite is not what makes the nightly run take hours. The numbered tests are: 8 (the suite four ways), 7 codegen, 13
self-hosting, 18 collector stress, and above all 17 (the whole suite under qemu on ARM).

## @slow

`@slow("why")` on a test or a group (declared in std.testing, like `@flaky`). A FAST run (`SHARP_TEST_FAST=1` or the argument
`-test-fast`; `check` always does it) leaves these out, shows each as `skip ... (skipped (slow: why))` and counts them
(`N skipped as slow`). A normal run runs them. Tag by measured time (`-test-times`; a second and a half or more is slow), not by feeling.

## The suite without the library: `test.py suite language`

Most of the suite's lines are `tests/suite/library`, which guards the standard library. When the work is on the
language, the compiler or the VM, `test.py suite language` builds the one program WITHOUT that folder (`sharpc -ignoredir`)
and runs what is left: language, classes, functions, strings, arrays, control, generics, jit, exceptions, concurrency,
isolated. A much shorter compile; the run was already short. Groups may follow (`test.py suite language suite.jit`), and
`O` as ever. The full suite (`test.py suite`, test 8) is unchanged and is what runs before a push.

## Writing a test (so that the suite does not bloat)

A test is a declaration: `tests "group" { }` holds `test "name" { }`, with `before_each` / `after_each` inside
(compiler/doc/tests.md; std.testing is the library side). `@slow("why")` and `@flaky` (or `@flaky(3)`: three more tries)
go in front of a test or a group; `note("what", value)` adds a line under the test in the report. How the suite is laid out:
tests/suite/README.md. One file alone: `test.py try -tests <file>`.

The suite once grew to many thousands of `test` declarations, half of them one-liners, with runs of them that differed
only in the input value (`"is_prime(0)"`, `"is_prime(1)"` ... each its own test). Count without value; compile time follows
lines. The rule:

- ONE test per behaviour, not per input. A table of inputs is one test, each row named so that the report still says which
  one failed: `expect(gcd(12, 18)).named("gcd(12, 18)").should_be(6);` - for a bool, `expect(cond, "gcd(0, 0) is 0")`.
- Several facts about one fixture are one test ("fields"), not a test per getter.
- Before a new file or group, grep for the thing under test: extend the group that has it; no sibling file for the same class.
- A regression stays its own test, named after the bug, in the area's `*_fixes.sharp`; never folded, never deleted.
- Another code path (literal vs variable, interpreter vs JIT vs -O, Windows vs Linux) is another behaviour: its own test,
  named for the path, in the file that owns the path (`jit/`, `math/instructions.sharp`).
- Fixture data lives in one file. The same scenario list against two implementations (codecs, drivers) is one helper.

## Extending the map

`tests/test_map.txt`: one rule a line, `path prefix -> targets`, comments after `#`. Targets: `suite.<group>`, `test:<n>`,
`hone`, `plugin`, `python-tests`, `none`. The longest prefix wins; rules with the same prefix add up. A new stdlib module or runtime
area needs one line. Then run `python -m unittest discover -s build-scripts/tests` (it checks that every group named exists).

## Memory

A compile takes several hundred MB. How many tests and jobs run at once is decided in one place
(`build-scripts/steps/capacity.py`) from the FREE memory (in WSL, the lesser of WSL's and what Windows has free), and the run
prints its plan (`running 2 tests at once, 3 jobs inside each: ... free`). `TEST_JOBS` and `TEST_GROUPS` are caps, never
exceeded. On a short machine do not start two heavy things at once: a full run can take all the memory there is and be killed.

## The numbered tests

`test.py numbers` lists them: 1 build, 2 library compiles, 3 suite compiles, 4 frontend, 5 backend, 6 helps, 7 codegen, 8 the suite
four ways, 9 and 10 kind checks, 11 repository programs, 12 driver, 13 self-hosting, 14 editor files, 15 native interface, 16 debugger,
17 ARM JIT (whole suite under qemu, time limit `ARM_SECONDS`), 18 collector stress, 19 accessor machine code,
20 the chain, 21 compatibility, 22 annotation stress, 23 the ARM smoke (a few groups under qemu in fast mode; 17 does not start when it fails),
24 the proof check (the -O program of 8 with `SHARP_X64_UNCHECKED=check`), 26 every function optimized (the -O program of 8 with `SHARP_OPTIMIZE=all`).
