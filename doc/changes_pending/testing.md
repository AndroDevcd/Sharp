# Pending changes: testing (the test procedure: timing, @slow, check, tiers)

## (a) Lines for doc/CHANGELIST.md, section "Standard library"

* std.testing: `SHARP_TEST_TIMES=1` (or the argument `-test-times`, `-test-times 60`) prints, after the summary, the slowest tests of the run
  (seconds and full name; 40 by default) and the time of the tests in every group two and three names deep. Normal output does not change.
* std.testing: `@slow` (`@slow("why")`) on a test or a group, and FAST mode: `SHARP_TEST_FAST=1` or the argument `-test-fast` leaves every `@slow`
  test and group out, shows each as `skip ... (skipped (slow: why))`, and counts them in the summary (`all 16404 tests passed, 8 skipped as slow`).
  A `@slow` group is left out whole (its lines do not run); its declared tests are the ones counted.

## (b) Lines for the tools section

* `test.py check`: the everyday test. The files git says changed since the last commit are mapped (tests/test_map.txt, one rule a line, the longest
  prefix wins) to suite groups and numbered tests; those run in fast mode with a smoke set of core groups, on the machine's own system (Windows VM on
  Windows, Linux VM in WSL / Linux). `--both`, `--linux`, `--windows`, `--all-groups` (every group, fast: the run before a push), `--plan` (say what
  would run), `--files a b` (as if these files changed), `check suite.library.net` (named groups), `--groups` (list the groups).
  It prints the changed files, the groups and why, the estimate, builds only what changed (compiler and Windows VM: a fingerprint of their
  sources in build/test/check_stamps.json), and ends with one line, `CHECK: PASS (N tests, M skipped as slow) in X min Y s`.
* `test.py nightly`: everything the old `full` did (the suite four ways, kind checks, codegen, self-hosting, collector stress, the ARM JIT under qemu,
  the Windows half, the plugin, hone). `test.py full` is the same with a warning that it takes hours and what to use instead.
* numbered test 23, the ARM smoke: the JIT, the language, maths and the native-area groups under qemu in fast mode (a few minutes); test 17, the whole suite
  under qemu, does not start when it fails, and its time limit is now 4 hours (`ARM_SECONDS=<n>`; it was 3600 s).
* The number of tests and of compiles at once is decided from the FREE memory (steps/capacity.py: Windows GlobalMemoryStatusEx, Linux MemAvailable,
  in WSL the lesser of that and what Windows has free; about 600 MB a compile). The run prints it
  (`running 2 tests at once, 3 jobs inside each: 3.1 GB free`). `TEST_JOBS` and `TEST_GROUPS` are caps, never exceeded. On Windows they and
  `SHARP_TEST_FAST`, `SHARP_TEST_TIMES`, `WAYS`, `SUITE_SECONDS`, `ARM_SECONDS` are handed on into WSL (WSLENV).
* `test.py suite ... -test-fast -test-times 60`: arguments that start with `-` go to the suite's program.
* The suite's program is killed after `SUITE_SECONDS` (default 3600) instead of 600 s.
* Unit tests of the map and of the memory plan: build-scripts/tests/test_test_map.py (`python -m unittest discover -s build-scripts/tests`).
* doc/TESTING.md: the one page that says which command when, with the measured times.

## (c) Tests tagged @slow (by time only; the timing run of 10 December 2026)

io.print_is_seen (process of its own, 3.1 s), net.http_server.slow_handlers (two tests, 3.0 s each), system.signals (process of its own, 3.0 s),
io.file_stream_turns.in_memory random walk (2.6 s), compress2.deflate_streams round trips in pieces (1.9 s), observability.trace_spans.batching slow
exporter (1.5 s), coroutines.uncaught_coroutine (process of its own, 1.4 s).
