# I/O helpers, file systems, embedding, benchmarks, fuzzing, caches, scheduling, resilience

Everything here is plain Sharp (no native code, no vendored library). The code is in `stdlib/std/io/` (new files),
`stdlib/std/testing/benchmark.sharp` and `fuzz.sharp`, `stdlib/std/cache/`, `stdlib/std/schedule/`, `stdlib/std/resilience/`;
the tests are in `tests/suite/library/misc2/` (398 tests). Every class has its manual in its own doc comment; this page
says what is there, why, and where the limits are.

| Part | Module | Files |
|---|---|---|
| Byte streams: pipe, tee, limit, multi, section, counting, copy | `std.io` | `byte_streams.sharp`, `byte_streams_more.sharp`, `pipe.sharp` |
| File systems: `fs`, directory, memory, zip, sub tree, glob | `std.io` | `fs.sharp`, `fs_impl.sharp` |
| Embedding: `@embed`, `@embed_dir` | `std.io` | `embed.sharp` |
| Benchmarks and fuzzing for tests | `std.testing` | `benchmark.sharp`, `fuzz.sharp` |
| Caches: LRU / TTL cache, ring buffer, bloom filter, expiring set | `std.cache` | `cache.sharp`, `structures.sharp` |
| Scheduling: cron, scheduler | `std.schedule` | `cron.sharp`, `scheduler.sharp` |
| Resilience: retry, circuit breaker, bulkhead, timeout, hedging | `std.resilience` | `retry.sharp`, `circuit_breaker.sharp`, `time_limits.sharp` |

## 1. Byte streams (Go's `io`)

`byte_reader.read(into, offset, count)` returns the bytes read (at least 1) or -1 at the end; `byte_writer.write` takes all or throws.
`bytes_reader` / `bytes_sink` (memory), `stream_reader` / `stream_writer` (a `file_stream`), `discard`, and the wrappers
`limit_reader` (quiet, or `strict` which throws `limit_exceeded_exception` when there is more), `tee_reader`, `multi_reader`,
`multi_writer`, `section_reader` (over a `byte_reader_at`), `counting_reader` / `counting_writer`. `streams.copy`, `copy_n`,
`read_all(source, most)` (never reads more than `most + 1` bytes), `read_fully`.

`pipe`: a synchronous in-memory pipe between threads or fibers. A write returns only when readers took all of it. Closing the
writer ends the reader; closing the reader makes a waiting or later write throw `pipe_closed_exception`; `close_with(reason)` carries a
reason. Built on `semaphore` (std.io.coroutines.sync), so it works from threads and from coroutines.

Decisions: the interface is separate from `text_reader` / `text_writer` (characters) because bytes are copied by blocks; an
interface with both `read` and `write` is avoided because a class implementing two interfaces that declare the same function name
cannot be called through the second (known bug, tests/suite/known_bugs). Limits: no timeouts on a pipe wait (close it from
elsewhere); wrappers are not thread safe except the counters and the pipe.

## 2. File systems (Go's `io/fs`)

`fs` reads (`stat`, `list`, `read_file`, `open`), `writable_fs` writes (`write_file`, `make_dirs`, `remove`). Paths are `/`-separated and
relative to the root; they are CLEANED and a path that goes above the root, or holds a backslash or a 0 byte, throws
`illegal_argument_exception` - a name from a request cannot escape. Missing: `fs_not_found_exception`; wrong kind:
`fs_wrong_kind_exception` (both `io_exception`).

Implementations: `dir_fs` (a folder; symbolic links inside it are followed by the OS - do not serve a folder untrusted users can
fill with links), `memory_fs` (thread safe, `freeze()` makes it read only, files are copied in and out), `fs_utils.sub` (a directory as a
root), `fs_zip.of(...)` (a zip as a read-only `memory_fs`; entries with unsafe names are left out), `embedded_fs`. `fs_utils` has `walk`,
`all_files`, `total_size`, `copy_tree`, `read_text`, `read_lines`, `read_limited`, and `glob` (`*`, `?`, `[a-z]`, `[!x]`, `\`, `{a,b}`, and a part that is two
stars for any number of directories). Glob matching backtracks: a pattern with many stars against a long name can be slow (a pattern from an untrusted source should be limited by the caller).

## 3. Embedding (`@embed`, `@embed_dir`)

```
@embed("logo.png")   class logo { }        // logo.bytes(), logo.text(), logo.size()
@embed_dir("web")    class site { }        // site.files() : an fs (read only)
@embed_dir("web", "*.html") class pages { }   // only the files the glob matches
```

A compiler generator (`std.generate`) reads the files while compiling and writes them into the program as string literals.
Each file is stored in the smallest of three forms: `t` the text itself (small plain ASCII), `z` deflate then base 64, `b` base 64. A file is
unpacked when read, one at a time. Paths are relative to the source file with the annotation.

Measured (Windows, installed compiler, warm; a program that embeds nothing compiles in 1.1 s):

| What | compile time | executable | note |
|---|---|---|---|
| 1 MB of English-like text (`z`) | 1.7 s (+0.6 s) | +250 KB | 4:1 |
| 1 MB of random bytes (`b`) | 1.9 s (+0.8 s) | +1.43 MB | base 64 = 4/3 |
| 100 small html files (37 KB) | 2.0 s (+0.9 s) | +106 KB | includes the fs code |

Limits: the whole folder is one source text - warning above 8 MB stored, error for one file above 64 MB; file names must be ASCII without a
tab or a line end; changes to a file are only seen when compiling again (the compiler does not know the file is an input); no times
(`modified` is 0); nothing is cached after unpacking. Compression uses `deflate` (native when the VM has it).

Language facts found on the way (worth knowing for any generator): inside a text block a `${value}` alone on its line is scanned again for
`$` (put such values mid-line), and `"$$"` in Sharp source is ONE dollar, so a literal writer must emit four to get two.

## 4. Benchmarks and fuzzing (`std.testing`)

`benchmark.run(name, work)` / `new benchmark(...).warmup(..).sample(..).setup(..).teardown(..).before_each(..)....measure()`: warm-up, calibration of
the runs per sample, samples until the last five agree within 5%, median ns/op, ops/s, spread, `bytes_per_op` from the collector's counters
when no collection happened (else -1), `benchmark.compare(a, b)` (sampled in turn, "clear" when the ranges do not overlap), `to_json()`, `to_csv()`,
`benchmark_report`. The clock is injectable (`bench_clock`), so the method is tested exactly, without waiting.

`fuzzer.on_bytes / on_text / on_data(name, function)` with `seed`, `iterations`, `budget_ms`, `max_size`, `allow(predicate)`, `max_call_ms`,
`seed_input`, `corpus(memory_fs | dir_fs)`, `keep_going`, `run()`, `result.should_pass()`. Inputs are made from corpus, seeds, mutations (bit flips, boundary
values, insert, delete, repeat, swap, splice) and fresh bytes; `fuzz_data` turns bytes into typed values (the FuzzedDataProvider idea). Failures are
shrunk (cut pieces, then simpler bytes; same exception class kept), saved as `fail-<hash>-<size>.bin`, and replayed first the next time. Deterministic for a seed.

Honest limits: no coverage feedback (the VM gives none), so deep bugs are found by luck; a call that never returns hangs the test (`max_call_ms` is checked
after the call returns); a crash of the VM cannot be caught; a benchmark shares the machine with the other tests.

## 5. Caches and data structures (`std.cache`)

`cache<k, v>`: LRU by count and/or weight, `expire_after_write`, `expire_after_access`, a lifetime per `put`, `load(key, loader)` with single flight
(one loader runs outside the lock, other callers wait, a failure goes to all and is not cached), eviction callback with the reason
(`size`, `weight`, `expired`, `removed`, `replaced`, `cleared`, `too_heavy`) fired after the lock is released, `stats()`. A manual clock moves its time.
`ring_buffer<t>` (overwrite or refuse), `bloom_filter(expected, error_rate)` (sized by the usual formulas, `merge`, `to_bytes`/`from_bytes`; 9586 bits and 7 hashes for
1000 items at 1%; measured false positives stay under the asked rate), `expiring_set<t>`.

Limits: values are shared, not copied; expired entries that nobody asks for are removed on the next write (every 256th) or by `purge_expired()`; one lock
per cache (a sharded cache is the next step if a cache becomes a bottleneck); not distributed, not persistent. A popped slot of a `ring_buffer` keeps its object until overwritten.

## 6. Scheduling (`std.schedule`)

`cron_expression.parse(text)`: 5 or 6 fields (seconds first), names, ranges (wrapping: `FRI-MON`), steps, lists, `?`, `L`, `L-n`, `nW`, `LW`, `FRIL`, `FRI#2`, shorthands
(`@daily` ...). If both day fields are restricted either may match (Vixie). `next_after`, `previous_before` (strictly after / before, to the second, null when
nothing within 60 years), `matches`, `next_times`. Wall-clock time only - time zones and DST belong to a `cron_zone` (`fixed_zone` comes with the library; a
zone with DST implements two functions). Tested with known answers (2026 calendar worked out by hand), error messages naming the field, and a property test
(next/previous/matches agree; brute force over a month).

`scheduler`: `fixed_delay`, `fixed_rate`, `cron`, `once`; overlap policies `skip` / `queue` / `parallel`; a run that throws is counted, kept and reported, never stops the
scheduler; `cancel`; `stop(wait_ms)` waits for running runs; missed ticks of a fixed rate are skipped and counted. Driven by a `clock` and a `job_runner` (thread per run,
inline, or manual), `run_due()` is the whole engine - the `start()` thread only calls it - so tests use a manual clock and never wait.

Limits: in-process only, not persistent, one process = one run; precision of a few milliseconds; a job must not `stop` its own scheduler.

## 7. Resilience (`std.resilience`)

`retry.times(n)` with `fixed` / `linear` / `exponential`, jitter (`none`, `full`, `equal`, `decorrelated`), `retry_if`, `max_elapsed`, `on_retry`, `call` / `run` / `call_until`;
`sleeper` and `clock` injectable (`recording_sleeper` moves a manual clock). `circuit_breaker`: closed / open / half-open over a rolling window (last N calls and/or last T ms), minimum calls,
failure rate, probes, `failure_if`, `slow_after`, events and stats, `force_open`, `force_closed`, `reset`. `bulkhead` (concurrency limit, optional wait). `timeout_guard`
(blocking work with a time limit: the worker is interrupted, not killed). `hedge` (second try after a delay, first value wins).

Use the explicit type for the result of a generic call when the lambda is only an expression: `breaker.call<string>({ -> read() })` (the compiler cannot work the type out from
an expression lambda; a lambda with a written result type `{ -> (string) ... return x; }` does not need it).

Limits: breaker state is per process; `timeout_guard` and `hedge` cannot stop code that is computing, only abandon it.

## What is not done

* No native code was needed: nothing here is limited by speed (the stream helpers copy through `memcopy`; `pipe` costs a semaphore round trip per block).
* `@embed` has no incremental-build support (a changed file is not noticed by the compiler) and no `embed` of a file into a `string` field (it adds functions to a class).
* The cache has no sharding, no soft references and no refresh-ahead; the scheduler has no persistence and no calendar of holidays; the breaker has no shared state between processes.
* `fs` has no `rename`, no permissions, no modification times for zip / embedded files.
* Not run: ARM, Linux (pure Sharp, but the threading tests use real sleeps of 30-500 ms; on a very loaded machine `real_threads` and `bulkhead` timing tests could be flaky).
