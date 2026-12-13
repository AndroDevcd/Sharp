# Testing Sharp: which command, when

One command runs every test: `test.py` at the top of the repository (`python test.py ...` on Windows,
`python3 test.py ...` on Linux / WSL). `python test.py help` lists everything.

## The four tiers

| tier | command | what it does | time (measured here, 10 Dec 2026) |
|---|---|---|---|
| A pinpoint | `test.py try <file>`, `test.py suite <group>`, `test.py hone <group>` | one program, one group of the suite | seconds to two minutes |
| B check | `test.py check` | the files you changed (git) -> suite groups through `tests/test_map.txt`, run in FAST mode, plus a smoke set (language, control, functions, strings, collections, ...), on this machine's own system | a change in one stdlib module: 27 s on the Windows VM (compiler and VM already built; 7529 tests); a hone change: 52 s (hone's 183 tests + the smoke); three heavy library groups + smoke in fast mode: 81 s (5 skipped as slow). A compiler change rebuilds the compiler in WSL first (not measured) |
| C before a push | `test.py check --all-groups --both` | every group of the suite in fast mode, Windows VM and Linux VM | about 3 minutes on one system (the whole suite plain took 154 s on the Linux VM, 87 s of it tests); not measured on both |
| D nightly | `test.py nightly` (`test.py full` is the same, with a warning) | everything: the suite four ways, kind checks, codegen, self-hosting, collector stress, the ARM JIT under qemu (smoke first, then the whole library), the Windows half, plugin, hone | HOURS (the ARM JIT under qemu alone is one to four; stress about 30 minutes) |

EVERY run ends with how long it took, as its very last line (`took 7 min 32 s`).

THE OPTIMIZER'S PROOFS (array guards, bounds checks) take the null test and the length test out of the x64 machine code. A wrong proof is memory read or written outside an array, which shows nowhere. Test 24 (`test.py only 24`, part of `vm full` and the nightly) runs the suite's -O program with `SHARP_X64_UNCHECKED=check`: the tests stay in the code and a wrong proof is a crash (SIGILL, with the stack). The same switch by hand: `SHARP_X64_UNCHECKED=check test.py suite suite.jit O` (on Windows also `WSLENV=SHARP_X64_UNCHECKED`).

Options of `check`: `--linux`, `--windows`, `--both`, `--all-groups`, `--plan` (say what would run, run nothing),
`--files a b` (as if these files were the changed ones), `--groups` (list every group), or group names
(`test.py check suite.library.net`). It prints the changed files, the groups picked and why, the estimate and the memory plan,
builds only what changed (compiler: WSL, handed to Windows; Windows VM when `runtime/` changed; fingerprints in
`build/test/check_stamps.json`), and ends with one line: `CHECK: PASS (N tests, M skipped as slow) in X s`.
Files no rule covers are listed as `unmapped` and fall back on the part that owns them.

## Where the time goes (whole suite, plain, Linux VM, 10 December 2026)

16412 tests, 154 s from start to end: about 60 s of it compiling the suite, the tests themselves add up to 87 s.
`test.py suite -test-times 70` (or `SHARP_TEST_TIMES=1`) prints this table after the summary.

Groups (seconds of test time): library.net 23.5, io 10.6, sync 7.4, misc2 6.8, observability 5.7, compress2 5.0, system 4.7,
sql 4.4, crypto2 4.1, coroutines 3.7, concurrency 1.9, ipc 1.5; everything else under 1 s each (the language, jit, strings,
arrays, classes, functions: together under 0.5 s).

The slowest tests: print_is_seen 3.05, http_server slow_handlers 3.03 and 3.02, signals 3.02, file_stream_turns random walk 2.64,
deflate_streams pieces 1.92, trace_spans slow exporter 1.54, uncaught_coroutine 1.39, mysql_server silent server 1.08,
benchmarks real_time 1.07, ecdsa p-521 forged 1.04, lock nesting 1.02, rate_backends SQL kit 0.97, https slowloris 0.94, gc_limit 0.93
(the full 70 are printed by the command above).

The suite is not what makes the old full run take hours. The numbered tests are: 8 (the suite four ways), 7 codegen, 13
self-hosting, 18 collector stress, and above all 17 (the whole suite under qemu on ARM).

## @slow

`@slow("why")` on a test or a group (declared in std.testing, like `@flaky`). A FAST run (`SHARP_TEST_FAST=1` or the argument
`-test-fast`; `check` always does it) leaves these out, shows each as `skip ... (skipped (slow: why))` and counts them
(`N skipped as slow`). A normal run runs them. Tag by measured time (1.4 s and up), not by feeling.
Tagged on 10 December 2026: print_is_seen, signals, uncaught_coroutine (each starts a program of its own), http_server slow_handlers (2),
file_stream_turns random walk, deflate_streams pieces, trace_spans slow exporter: 8 tests, 19.6 s of the 87.

## The suite without the library: `test.py suite language`

Four fifths of the suite's lines are `tests/suite/library`, which guards the standard library. When the work is on the
language, the compiler or the VM, `test.py suite language` builds the one program WITHOUT that folder (`sharpc -ignoredir`)
and runs what is left: language, classes, functions, strings, arrays, control, generics, jit, exceptions, concurrency,
isolated. A much shorter compile; the run was already short. Groups may follow (`test.py suite language suite.jit`), and
`O` as ever. The full suite (`test.py suite`, test 8) is unchanged and is what runs before a push.

## Writing a test (so that the suite does not bloat)

The suite reached 16,600 `test` declarations, half of them one-liners, with runs of them that differed only in the input
value (`"is_prime(0)"`, `"is_prime(1)"` ... as sixteen tests). Count without value; compile time follows lines. The rule:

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

A compile takes about 600 MB. How many tests and jobs run at once is decided in one place (`build-scripts/steps/capacity.py`)
from the FREE memory (Windows GlobalMemoryStatusEx, Linux MemAvailable, in WSL the lesser of that and what Windows has free), and
printed: `running 2 tests at once, 3 jobs inside each: 3.1 GB free`. `TEST_JOBS` and `TEST_GROUPS` are caps, never exceeded.
On a short machine do not start two heavy things at once (a full run once took all 31 GB and was killed).

## The numbered tests

`test.py numbers` lists them: 1 build, 2 library compiles, 3 suite compiles, 4 frontend, 5 backend, 6 helps, 7 codegen, 8 the suite
four ways, 9 and 10 kind checks, 11 repository programs, 12 driver, 13 self-hosting, 14 editor files, 15 native interface, 16 debugger,
17 ARM JIT (whole suite under qemu, limit `ARM_SECONDS`, default 4 hours), 18 collector stress, 19 accessor machine code,
20 the chain, 21 compatibility, 22 annotation stress, 23 the ARM smoke (a few groups under qemu in fast mode; 17 does not start when it fails).
