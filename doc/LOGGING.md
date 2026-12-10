# Structured logging: std.log

`std.log` is Sharp's answer to Go's `log/slog`: a record is a time, a level, a message and **typed attributes**; a
**handler** writes it - as logfmt text, as one JSON object per line, as coloured text for a terminal - or filters it,
queues it, thins it out, hides its secrets. It is all Sharp code (no native part, no vendored library), in
`stdlib/std/log/`, and it sits beside `std.system`'s older `logger`, which is unchanged.

```sharp
import ( std.io, std.log )

l := new slog(new json_handler(new rotating_writer("logs/app.log").by_size(10000000, 5).daily(14)));

l.info("request done", new attr[] { attr.text("path", "/users/7"), attr.integer("status", 200), attr.millis("took", 12) });
//  {"time":"2026-12-10T09:30:00.123Z","level":"INFO","msg":"request done","path":"/users/7","status":200,"took":12000000}

each := l.with(new attr[] { attr.text("service", "billing") });      // a logger that adds this to every line
each.group("db").error("query failed", caught);                      // db.error=... db.error_stack=...

log.info("starting", attr.integer("port", 8080));                    // the default logger: coloured, on the console
```

## The pieces

| class | what it is |
|---|---|
| `slog` | the logger: `debug/info/warn/error/trace`, `log(level, ...)`, `with(attrs)`, `group(name)`, `enabled(level)`, `flush()`, `close()` |
| `attr` | one typed attribute: `text integer number flag elapsed nanos millis moment problem group lazy` |
| `log_level` | the levels (plain numbers, Go's numbers plus trace): trace -8, debug -4, info 0, warn 4, error 8; `name()`, `of()` |
| `log_record` | what a logger gives a handler: time, level, message, attributes, source |
| `log_handler` | the interface of a handler: `enabled(level)`, `handle(record)`, `flush()`, `close()` |
| `text_handler`, `json_handler` | one logfmt line / one JSON object per record, to any `std.io` `text_writer` |
| `console_handler` | for people: `14:13:20.123 WARN  careful n=1`, coloured with `ansi` |
| `multi_handler` | several handlers, each with its own level |
| `level_filter` | a level in front of any handler |
| `redacting_handler` | hides the values of keys that look like secrets |
| `sampling_handler` | thins out repeated messages and says how many it dropped |
| `async_handler` | a queue and a thread of its own: the caller never waits (policy below) |
| `rotating_writer` | a `text_writer` that appends to a file and rotates it by size, by day, or both |
| `log_context` | request id and attributes kept per thread, added to every record |
| `access_log` | one line per request of an `http_server`, and the request id |
| `system_logger_bridge` | sends the lines of a `std.system` `logger` into a `slog` |
| `log` | the default logger and static helpers (`log.info(...)`) |

A handler is "enabled" for a level or not, and the logger asks **first**: a line below the level makes no record, reads
no clock and builds no list. What the call site builds is the caller's - `l.debug("x " + dump())` works out `dump()`
even when debug is off. Either ask `if(l.enabled(log_level.debug))` or give the costly value as a **lazy attribute**
(`attr.lazy("state", { -> attr.text("state", dump()) })`), which is called once, only for a line that is written.
Measured: a disabled `l.debug(message)` allocates 0 bytes and runs at about 70-90 million calls a second. (A string
*literal* at the call site allocates a 24-byte string object each time it runs: that is the VM, not the logger.)

## What a line looks like

**Text (logfmt)**: `time=2026-09-21T14:13:20.123Z level=INFO msg="hello world" path=/u/7 n=5 r=0.25 ok=true took=12ms`

* The keys `time level msg [source]` come first, then the attributes in the order given. Nothing is sorted or
  de-duplicated.
* A value is written as it is unless it is empty or has a space, `=`, `"`, `\`, a control character (or DEL) or bytes
  that are not UTF-8; then it is in double quotes with `\" \\ \n \r \t \b \f` and `\u00XX` for other control characters.
  Keys are quoted by the same rule. **One record is one line**: a newline in a value is the two characters `\n`, so a
  message cannot forge a second log line.
* Valid UTF-8 (accents, CJK, emoji) is written as it is. A byte sequence that is not valid UTF-8 (a lone `0xFF`, a cut
  sequence, an overlong form, a surrogate, anything above U+10FFFF) is written as `\ufffd` per bad byte, and the value is quoted.
* Groups use dots: `user.name=ann user.address.city=Oslo`. Empty groups (also groups of empty groups) are left out.
* Types: whole numbers as they are; other numbers with `number_to_string`; `NaN`, `+Inf`, `-Inf`; booleans; a
  duration the way Go writes it (`950ns 1.5us 12ms 2.5s 1m30s 2h0m0s -3ms`); a time as RFC 3339 UTC with
  milliseconds. An exception is `error=<message>` and, unless `stack_traces(false)`, `error_stack="<trace>"`.

**JSON**: `{"time":"2026-09-21T14:13:20.123Z","level":"INFO","msg":"hello world","path":"/u/7","n":5,"r":0.25,"ok":true,"took":12000000}`

* Same order and escapes. Groups are objects; empty groups vanish and the commas stay right.
* A duration is an integer in **nanoseconds** (like Go's slog); a time is an RFC 3339 string; `NaN` and the infinities
  (which JSON cannot hold) are the strings `"NaN"`, `"+Inf"`, `"-Inf"`. A control character below 0x20 is `\u00XX`;
  DEL and everything valid above 127 are written as they are.
* `max_value_size(n)` cuts text values at `n` bytes (at a character boundary) and ends them with `...`; the default
  is no cut. Very long values (200 000 bytes tested) are written whole.

`format_options` (the `options()` of the text and JSON handlers) also renames the fixed keys (`time_key("ts")`,
`level_key("severity")`, `message_key("message")`) and `show_time(false)` leaves the time out (reproducible output).

## Levels

Levels are numbers, so a program can have its own between the usual ones: `log_level.info + 2` is called `INFO+2`
and `log_level.of("info+2")` reads it back. A handler writes records at its level and above (info by default):
`h.set_level(log_level.debug)`. `log_level.off` lets nothing through. Reading a level from configuration:
`log_level.of("warn")` (any case, `warning`, `+n`/`-n` distance, or a plain whole number).

## with and group

`l.with(attrs)` returns a **new** logger that adds `attrs` to every line; `l.group("db")` returns a new logger whose
attributes from there on - those of later `with()` calls and those of each call - are nested under `db`. The logger
you called them on does not change; loggers are cheap and share the handler.

```
l.with(app=x).group("req").with(id=7).info("m", path=/)        ->  app=x req.id=7 req.path=/
```

## Handlers that wrap handlers

```sharp
safe  := new redacting_handler(new json_handler(file_writer));       // secrets never reach the file
calm  := new sampling_handler(safe, 5, 1000);                        // 5 of a kind each second, errors always
fast  := new async_handler(calm, 10000);                             // the caller never waits
both  := new multi_handler().add(fast).add(new console_handler());   // and people see it too
l     := new slog(both);
```

**redacting_handler.** A key matches when, compared lower case with `-` read as `_`, it *contains* one of: `password
passwd secret token authorization api_key apikey cookie credential private_key`. `redact("pin")` adds a word,
`redact_exact("session")` a whole key, `keep("tokens_used")` a key that is never hidden, `replacement("***")` changes
the `[REDACTED]` mask. A group whose key matches is hidden whole; other groups are searched. It reads **keys only**: a
secret in a message or in the value of an innocent key (`url=https://u:p@host/`) is written as it is. Records without
a match are passed on without copying.

**sampling_handler(inner, first, window_ms).** For each message (level plus text, **not** the attributes) the first
`first` records of every window go on and the rest are dropped; the first record of the next window carries
`suppressed=N`. Time is the record's time (so a test clock works). Records at `pass_from` (error by default) and above
are never thinned. At most `remember(n)` kinds (1000) are kept - when there are more the memory is cleared (counts are
lost, more lines get through) - so a message with an id in its text is not thinned: keep ids in attributes.
`dropped()` counts what it held back.

**level_filter**, **multi_handler**: as described; a handler that throws does not stop the others from getting the
record (the first exception is thrown at the end).

## async_handler: the caller never waits

Records go into a queue; a daemon thread writes them, in order, with the handler behind. When the queue is full the
policy decides:

| policy | when full |
|---|---|
| `async_handler.drop_newest` (default) | the new record is dropped |
| `async_handler.drop_oldest` | the oldest waiting record is dropped, the new one is queued |
| `async_handler.block` | the caller waits for room - the only policy that loses nothing, and the only one that can slow the program (or wait for ever behind a handler that never returns) |

With a dropping policy `handle()` never waits for the disk (tested: 20 000 records at a stuck handler return at once).
Drops are counted (`dropped()`), and the worker adds one record at level warn, `log records dropped count=N`, for each
hole - so the log itself says that it has one. Order is preserved per thread. `flush()` waits until everything queued
is written and the handler behind is flushed; `close()` does that, ends the worker and closes what is behind. The
worker is a daemon thread, so **a program that just ends loses what is still queued**: call `l.close()` / `l.flush()`
at the end, or `log.flush_on_exit()` (checked for a normal end and for `exit(3)`). A record made after `close()` is
not written and counts as dropped. The worker sleeps 1 ms when idle (a record waits about 1 ms at most; an idle logger
wakes a thousand times a second - there is no condition variable in the library to wait on). A handler behind that
throws does not stop the worker; `failed()` counts the losses. The record, with its context attributes and lazy values,
is made on the **calling** thread.

## Files: rotating_writer

`new rotating_writer(path).by_size(most_bytes, keep).daily(keep_days)`:

* by size: before a line that would take the file past `most_bytes` it becomes `path.1`, the old `.1` becomes `.2`, ...,
  the one after `keep` is deleted (`keep` 0: the full file is deleted); a line is never split, and a line longer than
  the limit gets a file of its own;
* by day (UTC): the first line of a new day moves the file to `path.YYYY-MM-DD` (the day of its lines; `-1`, `-2` if
  taken); only the `keep_days` newest dated files stay (0: all), other files in the folder are never touched;
* both can be used together; the numbered and the dated files are pruned separately;
* lines are **appended** (nothing is rewritten) and flushed one by one by default (`flush_each_line(false)` is 3 times
  faster); the file is opened by the first line; a file found at the start counts as the day it was last changed;
* `clock(source)` replaces the machine clock (tests).

It is a `text_writer`, so it is the sink of a text or JSON handler - and of anything else. The older
`std.system` `logger.add_rotating_file` (size only) stays as it was; the logic is the same, with day rotation added.
Only the process that owns the file should rotate it.

## Context: request ids

`log_context.with_request_id("abc") { ... }` and `log_context.with_attrs(new attr[] {...}) { ... }` keep values **per
thread** (they are `localized` variables, so also per coroutine fiber where the VM keeps those), restore them when the
block ends (also on a throw), and every `slog` adds them to its records, first: `msg=... request_id=abc tenant=acme`.
`with_context(false)` on a logger ignores them. A thread you start does *not* inherit them. `new_request_id()` gives
`3fa9c1d2-00001f`: 8 random hex digits per process and a counter - unique, cheap, not secret.

## access_log: the web server

```sharp
server := new http_server();
access_log.install(server, l).skip("/health");        // before: nothing else in http_server changes
```

* **before** each handler: the id is the request's `X-Request-Id` when there is a safe one (1-128 characters of letters,
  digits and `- _ . : + / =`), else a new one; it goes into `log_context` (so everything the handler logs says
  `request_id=...`) and into the `X-Request-Id` header of the answer;
* **after** it: `msg=request request_id=... method=GET path=/hello status=200 duration=123us bytes=5 remote=127.0.0.1`.
  Level: info, warn for 4xx, error for 5xx (`levels(false)`: info for all). The query string is not logged. A handler
  that answered nothing is logged as 204.
* `trust_request_id(false)`, `request_id_header("X-Correlation-Id")`, `skip(prefix)`.

**What it cannot do** (the server's hooks): answers the server makes itself (503 for too many connections, 400 for a
bad request) never reach the hooks, so they have no access line. A handler that throws (`http_error(404)`, a 500)
does get one: `http_server` runs the after hooks for the answer it makes after the throw.

## The bridge

`system_logger_bridge.attach(old_logger, structured)` adds a writer to a `std.system` `logger` and **changes the old
logger's format** to `{level}<tab>{name}<tab>{message}` (no time; the new logger takes its own), so lines arrive as
records `level=WARN msg="..." logger=<name>`. The old level decides what the old logger passes on, the new handler's
level decides again. Attach to a logger that has no other target, or accept that its console and files get the tab
format too.

## Source location

`l.with_source(true)` adds `source=C:\path\file.sharp:42` of the call - the innermost frame of the VM's stack trace
that is not in `std/log`, so `log.info(...)` and handlers in between are skipped. It asks the VM for a stack trace on
every record written: use it for debugging, not on a hot path.

## Exceptions

`l.error("save failed", caught)` writes `error=<message>` and `error_stack=<trace>`; `attr.problem(key, e)` does it at
any level, `l.log_problem(level, message, e)` too. A handler leaves the stack out with `options().stack_traces(false)`.
The trace is the VM's text (one `Source "file", line N, in function` per frame, outermost first), quoted like any value.

## Decisions

* **Handlers do not own `with`/`group`**: the logger does it, so a handler is four functions. (Go's handlers carry
  `WithAttrs`/`WithGroup`.) The cost is that a record is built with the groups already in place.
* **Attribute lists are arrays at the call** (`new attr[] { ... }`, plus a one-attribute overload) because the language
  has no varargs.
* **Names**: `slog` for the logger and `log` for the helpers, so that `std.log` can be imported next to
  `std.system` (whose `logger` is the old one).
* **Levels are plain numbers** (as in Go) so custom levels cost nothing; `trace` (-8) is an addition.
* **Time**: milliseconds since 1970 from `nano_time()` (the injectable `time_source`, so tests can stub it) or from
  `slog.set_clock`. The date part is cached for the second, which made lines ~40% faster.
* **No native code.** Everything here is formatting and locking; measured speed (below) is enough that a native
  formatter would only matter at a million lines a second, and it would not have to be vendored from anybody.

## Limits, honestly

* A string literal written at a call site costs the VM 24 bytes per run (not the logger's doing).
* Secrets are found by key only; messages and values are not scanned.
* `source` needs a VM stack trace (slow), and was only checked without `-O` (under inlining a frame may differ).
* The async worker polls (1 ms); there is no flush-on-exit unless `log.flush_on_exit()` is called, and that uses
  `program.on_exit`, which has one hook only.
* The access log misses requests that throw (see above) and the server's own answers.
* Rotation is per process; the rename of an open file is avoided by closing first, and a rename that fails is passed over.
* Not tested: ARM and Linux (the code is plain Sharp over `file_stream` and threads; only Windows x64 was run), a log
  directory on a network drive, a clock that jumps backwards inside `rotating_writer` (it simply goes on in the same
  file unless the day *number* changes).

## Speed (Windows x64, installed VM, a laptop; `tests/suite/library/log/log_speed.sharp` prints these with `note()`)

| | lines per second |
|---|---|
| `debug()` when disabled (0 bytes allocated) | ~70-90 000 000 |
| logfmt, 3 attributes, to a writer that discards | ~350 000 |
| JSON, 3 attributes | ~385 000 |
| JSON with `with()` + `group()` | ~375 000 |
| async JSON: the caller / written by the worker | ~800 000 / ~490 000 |
| to a file, flushed on every line | ~140 000 |
| to a file, buffered | ~395 000 |
| redacting + sampling + JSON | ~330 000 |

An enabled `info("msg")` line allocates about 900 bytes.

## Where the code is

* `stdlib/std/log/` - `log_level`, `attr`, `log_record`, `log_format` (escaping, times, durations, the two line
  formats), `log_handlers` (interface, text, json, console, multi), `log_wrappers` (level_filter, redacting_handler,
  sampling_handler), `async_handler`, `rotating_writer`, `slog`, `log` (the default logger), `log_context`, `access_log`,
  `system_logger_bridge`.
* `tests/suite/library/log/` - `log_formats` (45), `log_loggers` (67), `log_files` (21), `log_async` (19), `log_http` (19),
  `log_speed` (9): 180 tests, among them exact output of both formats with adversarial input (control characters,
  invalid UTF-8, 200 000-byte values, a message that tries to forge a line, 300 random byte strings that must stay one line),
  8-thread writers (no mixed lines, on a writer, a file, a rotating file, two handlers on one writer), the three async
  policies, and a real server asked over HTTP from 4 threads.
