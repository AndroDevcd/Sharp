# Observability: metrics, health, tracing and published variables

Four packages that let you see a server from the outside, all written in Sharp (nothing native, nothing vendored):

| package | for | the idea of it |
|---|---|---|
| `std.metrics` | numbers over time (Prometheus, OpenMetrics) | counters, gauges, histograms, summaries, labels with a cap, `/metrics` |
| `std.health` | "is it alive? may it take traffic?" | liveness / readiness / startup probes with timeouts, caching and dependencies |
| `std.trace` | where one request's time went, across services | W3C Trace Context, spans, samplers, exporters, OTLP over HTTP |
| `std.vars` | a quick look inside a running program | Go's `expvar`: published variables at `/debug/vars`, `/debug/profile` |

They are additive: none of them changes `http_server`, they register routes and hooks on it the way you would.

```
server := new http_server();

process_metrics.install(registry.shared());            // the process and the runtime
metrics_http.mount(server);                             // GET /metrics
health.shared().check("database", { -> check_result.of(pool.ping(), "no answer") }).timeout(2000).cache_for(3000);
health_http.mount(server);                              // GET /health /live /ready /startup
vars_http.mount(server);                                // GET /debug/vars /debug/profile (this machine only)

seen := new http_metrics(registry.shared());            // requests, in flight, duration, size
tracer.shared().add_exporter(new otlp_http_exporter("http://collector:4318/v1/traces", "shop"));
shop := seen.instrument(server);                       // routes that are counted ...
tracer_routes := trace_http.instrument(tracer.shared(), server);   // ... or in spans (both on one route: see "Using both" in section 3)
```

---

## 1. Metrics (`std.metrics`)

### The kinds

| class | what | hot path |
|---|---|---|
| `counter` | only goes up (`increment`, `add`) | one atomic add, no lock |
| `gauge` | up and down (`put`, `add`, `subtract`, `track { }`) | one atomic add, no lock |
| `histogram` | how observations spread over buckets (`observe`, `time { }`) | binary search + two atomic adds, no lock |
| `summary` | quantiles over a sliding window (`observe`, `quantile`) | one lock held for a few array writes |
| `counter_vec`, `gauge_vec`, `histogram_vec`, `summary_vec` | one series per combination of label values (`with("GET", "200")`) | a lookup in a table read without a lock |

Made through a registry (`registry.shared()` for the program, `new registry()` for a private one) or the `metrics` class, which is the shared registry,
shorter: `metrics.counter("http_requests_total", "Requests served.")`.

Names follow Prometheus: metric `[a-zA-Z_:][a-zA-Z0-9_:]*`, label `[a-zA-Z_][a-zA-Z0-9_]*` and not beginning with `__`; `le` is the label of
histogram buckets and `quantile` of summaries, so a histogram or summary cannot have a label of that name. A name is used once per registry (a histogram
`x` also takes `x_bucket`, `x_sum`, `x_count`); asking twice is a `metrics_exception`.

### Thread safety and cost

Many threads and fibers may count at once and **totals are exact**: the whole part of a counter is an `atomic_int`, a fraction (`add(0.5)`) an
`atomic_decimal`, a histogram's cells are `atomic_int`s and its sum an `atomic_decimal`. Measured (one thread, `sharp` of this repository,
1,000,000 calls, Windows x64):

| call | per call |
|---|---|
| `counter.increment()` | 30 ns |
| `gauge.add(1)` | 30 ns |
| `histogram.observe(x)` | 70 ns |
| `counter_vec.with("GET", "/users/{id}", "200").increment()` | 360 ns (keep the series in a variable on a hot path: back to 30 ns) |
| `summary.observe(x)` | 320 ns |
| one scrape of the process metrics (16 families) | 0.02 ms |

A scrape that runs while observations arrive may see an observation in a histogram's cells and not yet in its sum; the buckets and the count always
agree with each other (the count is worked out from the cells).

### Labels: the cap

Every different list of label values is a series that lives, in memory and in every scrape, until the program ends. A label that takes a user name,
a raw URL or an id is how a metric eats a server. So each labelled metric has a **hard cap** (`max_series`, 2000 unless said):

* the series after the cap are not made; their readings go to ONE shared series whose label values are all `overflow`, and `dropped()` counts how
  often that happened (`registry.expose_self_metrics()` shows it as `metrics_series_dropped_total{metric="..."}`);
* `v.series().set_throw_on_overflow(true)` throws `metrics_exception` instead - for the test that must notice;
* looking a series up takes no lock when it exists (an atomic reference to a snapshot of the table that is re-published when the table has grown
  by an eighth, so making N series costs O(N) in all).

### Histograms and summaries

Buckets are upper bounds (less than or equal), strictly rising, finite; `+Inf` is added. `histogram.latency()` (0.005 ... 10 s, the default),
`histogram.linear(start, width, count)`, `histogram.exponential(start, factor, count)`. NaN is not an observation and is left out.

A **summary** keeps quantiles over a sliding window (10 minutes in 5 parts unless said) with a `quantile_digest`: a merging t-digest of
bounded memory (about 100 points per part for compression 100, `2 * compression + 8` array slots and a buffer of `4 * compression` values - for ever,
however many values come). Error on 100,000 values spread evenly: the median and the 99th percentile within 1-2 % of the range. Count and sum are exact
and over everything since the start. (Use a histogram when the numbers of several servers must be added together: quantiles cannot be.)

### The exposition (`exposition`)

`registry.prometheus()` is the text exposition format **0.0.4**, `registry.openmetrics()` is OpenMetrics 1.0 text:

* HELP escapes `\` and line feed (OpenMetrics also `"`); label values escape `\`, `"` and line feed; numbers are the shortest text that reads back, and
  `NaN`, `+Inf`, `-Inf`; families are sorted by name, series by their label values; a family with no series is not written.
* OpenMetrics: a counter is announced without `_total` and its samples have it, `untyped` is `unknown`, the text ends with `# EOF`. There are no
  timestamps, units, exemplars or `_created` lines.

### `/metrics` and the HTTP metrics

`metrics_http.mount(server)` (or `mount(server, path, registry)`) answers GET and HEAD with the text, OpenMetrics when `Accept` says
`application/openmetrics-text`.

`http_metrics` records `http_requests_total{method,route,status}`, `http_requests_in_flight`, `http_request_duration_seconds{method,route,status}` and
`http_response_size_bytes{method,route}`. **The route label is the pattern** (`/users/{id}`), never the raw path, so the series follow the routes you
wrote, not what a stranger types. Two ways in:

* `seen.instrument(server)` gives an `instrumented_server` whose `GET/POST/PUT/PATCH/DELETE/add` register wrapped handlers: exact, also when the handler
  throws (an `http_error` is the status it carries, anything else 500). A path no route fits never reaches a handler and is not counted.
* `seen.attach(server, patterns)` uses the server's `before` / `after` hooks for routes already written. The server **does not run after hooks of a request
  whose handler threw** (every `http_error` and the 404 / 405 it gives itself): such a request is counted when the *next* request on the same worker
  begins - as 404 when no pattern fits it, else as 500, whatever it really was - and stays "in flight" until then.

### Process and runtime metrics (`process_metrics.install(registry)`)

`process_start_time_seconds`, `process_uptime_seconds`, `process_cpu_seconds_total` (Windows `GetProcessTimes`, Linux `/proc/self/stat`),
`process_resident_memory_bytes`, `process_threads`, `process_open_fds` (Linux `/proc`), `sharp_memory_in_use_bytes`, `sharp_memory_limit_bytes`,
`sharp_memory_pressure_ratio`, `sharp_gc_collections_total{kind="young|full"}`, `sharp_gc_pause_seconds_total` / `_max` / `_last`,
`sharp_gc_allocated_since_collection_bytes`, `sharp_gc_manual`, `sharp_hardware_threads`. A figure a system cannot give is **left out, not written as 0**.

Not available, and why: a fiber and thread count (the VM keeps no list a program can ask for; the Linux thread count is the system's); the telemetry of
`runtime/telemetry` (a build option of the VM that writes a file when the program ends, no programmatic access); CPU time resolution is the system's
(about 16 ms on Windows, 10 ms on Linux); the start time is the moment `std.metrics` was first used, not the VM's start.

---

## 2. Health (`std.health`)

```
health.shared().check("database", { -> check_result.of(pool.ping(), "no answer from the database") })
    .timeout(2000)            // down when it takes longer (5000 without saying)
    .cache_for(3000)          // an answer is used for 3 s (0: the check runs for every report)
    .kinds("ready")           // which probes run it: "live", "ready", "startup" (ready without saying)
    .depends_on("network")    // does not run - and is down - when that check is down
    .not_critical();          // down only DEGRADES the service
health_http.mount(server);    // GET /health /live /ready /startup
```

* A check gives a `check_result`: `up`, `degraded` or `down` (+ message and details). A check that throws is down with the exception's message.
* Overall status: `down` if a critical check is down (HTTP 503), `degraded` if a check is degraded or a non-critical one is down (HTTP 200), else `up`.
* **Timeouts are true**: each check runs on a thread of its own and the report stops waiting at the check's timeout ("down: timed out after N ms"). A thread cannot
  be killed safely, so a stuck check is **not started again** while its run lasts (its answer is "timed out" meanwhile) - a stuck check costs one thread, not one per scrape.
* The checks of a probe run at the same time, in rounds after the checks they depend on (a dependency is registered before what needs it, so no cycles).
* `set_ready(false)` makes `/ready` 503 "draining" without running the checks (graceful shutdown); `set_started(true)` ends the startup probe's 503.
* The JSON body is `health_report.to_json(verbose)`: `{"status":"degraded","checks":{"db":{"status":"up","duration_ms":3}}}`; `verbose` adds messages, details
  and whether the answer was cached - leave it off on a public port (messages hold host names and driver errors). `Cache-Control: no-store` is always set.

Limits: no history of past results, no "flapping" thresholds (N failures before down), no push to a monitoring service. A check that must call a
database or Redis wraps its ping in the closure - the library does not know your pool.

---

## 3. Tracing (`std.trace`)

### Trace Context (`trace_context`, `trace_state`, `trace_ids`)

`trace_context.parse(header)` reads a `traceparent` by the W3C rules (all lower-case hex; version `ff` and all-zero ids invalid; version `00` is exactly 55
characters; a later version may continue after a `-`); a header that is not valid gives `null` and a new trace starts - never an error to the caller. `problem(header)`
says why. `trace_state` is the `tracestate` list (32 members, key and value rules of the specification, `with` puts an entry first); an invalid `tracestate` is dropped
whole, the `traceparent` stays. Every invalid form of the specification is a test (56 in `trace_context.sharp`).

### Spans and the tracer

```
tracer.shared().in_span("checkout") {                      // current inside the block, ended after it, an exception recorded and re-thrown
    it.attribute("cart.items", 3);
    tracer.shared().in_span("charge card") { gateway.charge(card); };      // a child of "checkout"
};
```

A span has ids, a parent id, name, kind, start and end (nanoseconds since 1970), status, attributes, events and links, with limits (128 / 128 / 32, text cut at 4096)
whose overflow is counted. A span the sampler did not choose is still made and carries its ids (flag 00) so the decision travels on, but keeps nothing.

**The context mechanism** (for everything that wants to follow a request): the language has `localized` variables - one copy for each *fiber* - and every thread and
every coroutine runs on a fiber, so `localized active_span : span?` is the "current span" of whatever runs. `tracer.current()`, `in_span`, `run_in(span) { }` use it
(the logging library's `log_context` uses the same mechanism for the request id). A new thread or coroutine starts with NOTHING: carry the context by hand with
`tracer.carry(work)`, which returns a function that runs `work` with the span current when `carry` was called:
`launch(tracer.shared().carry({ -> send_email(order); }))`.

### Samplers

`always_sampler`, `never_sampler`, `ratio_sampler(0.1)` (by the last 52 bits of the trace id: the same trace is chosen by every service that uses it),
`parent_sampler(root)` (the caller's flag; the default is `parent_sampler(always_sampler())`).

### Exporters and processors

| exporter | does |
|---|---|
| `memory_exporter` | keeps spans as objects (tests) |
| `console_exporter` | one line per span |
| `json_lines_exporter(path)` | one JSON object per line appended to a file (jq, Vector, Fluent Bit) |
| `otlp_http_exporter(url, service)` | OTLP/HTTP JSON (`/v1/traces`), headers, timeout, resource attributes |

`tracer.add_exporter(e)` puts a `batch_processor` in front: `on_end` only appends to a queue (one lock, held for a list add); a thread of its own exports
batches of up to 512 every 5 s or when full, **one batch at a time**; the queue is **bounded** (2048) and a full queue **drops** the span and counts it
(`dropped()`), never waits; a batch the exporter throws for is counted (`failed_batches()`) and dropped - nothing is retried, so a dead collector cannot grow
memory. `flush()` and `shutdown()` (call it when the program ends) export what is queued before they return. `simple_processor` exports each span at once.

### HTTP

`trace_http.instrument(tracer, server)` gives routes whose handlers run in a `server` span named `GET /users/{id}` (the pattern) that continues the request's
`traceparent`; `trace_http.send(tracer, request)` is `http.send` in a `client` span with `traceparent` / `tracestate` added; `write_headers` / `read_headers` for
anything else. Attributes follow the OpenTelemetry names (`http.request.method`, `url.path`, `http.route`, `http.response.status_code`, `url.full` without its query).
A 5xx answer is status error; an `http_error` of 4xx is the caller's fault and leaves the span unset.

**Using both the metrics middleware and the tracing one:** each has a `wrap(method, route, handler)` that returns a handler, so they stack on one route:

```
seen := new http_metrics(registry.shared());
traced := trace_http.instrument(tracer.shared(), server);
server.add("GET", "/users/{id}", seen.wrap("GET", "/users/{id}", traced.wrap("GET", "/users/{id}", handler)));
```

Limits, honestly: no baggage, no exemplars (metrics-to-trace links), no tail sampling, no gRPC exporter, no Zipkin / Jaeger-native formats (OTLP is what they all take);
span times are the system clock (the runtime has no monotonic clock); ids are random, not secret; a program that never calls `tracer.shutdown()` loses the last
queued spans.

---

## 4. Published variables (`std.vars`)

```
jobs := vars.shared().integer("jobs_done");    jobs.increment();
vars.shared().text("build").write("2026-12-10");
vars.shared().counts("hits_by_route").add("/users", 1);
vars.shared().function("queue", { -> json_value.of_number(queue.size()) });
vars_http.mount(server);                       // GET /debug/vars, GET /debug/profile, POST /debug/profile/reset
```

`/debug/vars` is one JSON object of every variable plus `runtime` (what `gc.stats()` says) and `uptime_seconds`. The kinds are `var_integer`, `var_decimal`,
`var_text` (atomic, lock-free), `var_counts` (a table of counters, a lock to add a name) and `var_function` (computed per request; one that throws shows
`"error: ..."` and does not spoil the page). Asking for a name again returns the variable that is there, a different kind throws.

**These pages show the insides of a program, so they answer only requests from this machine** unless you give a rule (`(http_exchange)(bool)`); a refused request
is a 404. Behind a reverse proxy every request comes from the proxy: put the rule where the proxy cannot be talked past.

`/debug/profile` prints `timings.text()`: the table of `-profile` (`sharpc -O -profile all ...`). `timings` has no switch to start profiling in a running program - the
profile is a way the program is compiled - so without `-profile` the page says so. `POST /debug/profile/reset` calls `timings.reset()`.

---

## Where the code is

```
stdlib/std/metrics/   metric_core  counter (counter, gauge)  histogram  quantile_digest  summary  metric_vec (series_set + the four vecs)  registry
                      exposition  http_metrics (metrics_http, http_metrics, instrumented_server)  process_metrics
stdlib/std/health/    check_result  health (health_check, health, health_report)  health_http
stdlib/std/trace/     trace_context (trace_context, trace_state, trace_ids)  span  sampler  tracer  exporters  trace_http
stdlib/std/vars/      vars  vars_http
tests/suite/library/observability/   metrics  metrics_concurrent  metrics_http  health  trace_context  trace_spans  vars   (321 tests)
```

## Tested, and not

Tests run on a real `http_server` asked by the real client (pages, middleware, OTLP receiver, a trace crossing two servers), with many threads (exact totals, caps
under a race, an exporter never called twice at once, scrapes while counting), with the exact exposition text (every escape, NaN / infinities, cumulative buckets),
the whole W3C matrix, and health checks that really sleep past their timeouts. They pass on Windows x64 and on Linux x86-64 (WSL).

Not tested: a real OTLP collector, Prometheus or Jaeger reading the output (the formats are checked against their specifications, not their parsers); ARM (nothing
here is native - the only C calls are Windows' `GetProcessTimes`, so ARM64 / ARM32 Linux take the same Sharp path as x86-64); macOS; behind a reverse proxy.
