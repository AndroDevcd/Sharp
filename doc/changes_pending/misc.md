# Pending changes: misc (io helpers, fs, embed, benchmark / fuzz, caches, scheduling, resilience)

## (a) Lines for doc/CHANGELIST.md, section "Standard library"

* std.io: byte streams in the manner of Go's `io`: `byte_reader` / `byte_writer`, `bytes_reader`, `bytes_sink`, `stream_reader` / `stream_writer`, `limit_reader`
  (quiet or strict with `limit_exceeded_exception`), `tee_reader`, `multi_reader`, `multi_writer`, `section_reader`, `counting_reader` / `counting_writer`,
  `streams.copy` / `copy_n` / `read_all(source, most)`; `pipe`, a synchronous in-memory pipe between threads or coroutines with close and error propagation.
* std.io: file systems as values (`fs`, `writable_fs`; Go's io/fs): `dir_fs`, `memory_fs`, `fs_zip` (a zip archive), `embedded_fs`, `fs_utils.sub` (a directory as a root),
  `walk`, `copy_tree`, and `glob` over any of them (`*`, `?`, sets, `{a,b}`, two stars for any depth). Paths are cleaned and cannot leave the root.
* std.io: `@embed("file")` and `@embed_dir("folder")` (optionally with a glob) put files into the program while it is compiled, each stored as text, or deflated, or in base 64,
  whichever is smaller, and unpacked when read; usable wherever an `fs` is accepted.
* std.testing: `benchmark` (warm-up, calibrated runs, samples until stable, ns/op, ops/s, bytes per run, comparison of two implementations, JSON / CSV output) and
  `fuzzer` (mutation and structure-aware input, shrinking, a corpus folder replayed on every run, deterministic by seed) for use inside ordinary `test` blocks.
* std.cache (new module): `cache<k, v>` (LRU by count and weight, expiry after write / access, loading with single flight, eviction callbacks, stats), `ring_buffer<t>`,
  `bloom_filter`, `expiring_set<t>`.
* std.schedule (new module): `cron_expression` (5 or 6 fields, names, ranges, steps, `L`, `W`, `#`, shorthands, `next_after`, `previous_before`) and `scheduler` (fixed delay, fixed rate,
  cron, one-shot; overlap policies, failure isolation, graceful stop; testable with a manual clock).
* std.resilience (new module): `retry` (backoff, jitter, limits), `circuit_breaker` (rolling window, half-open probes, events), `bulkhead`, `timeout_guard`, `hedge`.

(No "Virtual machine" lines: no native code and no runtime change.)

## (b) Third party licences

None: no library was vendored.

## (c) Changes wanted in shared files

None required.

Language notes for whoever maintains the compiler (found while writing this, all worked around):

* A `/*` inside a `/** ... */` comment opens a nested comment and the rest of the file is swallowed without an error pointing at it (symptom: types of the file "not declared"). Doc comments here avoid `/*`.
* A generic function whose argument is an expression lambda (`call({ -> "x" })`) cannot infer its type parameter; `call<string>(...)` or a lambda with a written result `{ -> (string) return "x"; }` works.
* `list<_int8[]>` is refused ("an array of arrays is not supported"); `local`, `mutate`, `stable`, `set` are reserved words (error messages say so).
* In a text block, a `${value}` alone on its line is scanned again for `$`.
