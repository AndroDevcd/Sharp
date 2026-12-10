# Pending changes: observability (area "observability")

Metrics, health checks, tracing and published variables. All of it is Sharp code; **nothing native was written and nothing was vendored** into
`runtime/third_party`, and no shared file needs an edit to make the code work (the new folders are under `stdlib/std`, which the build copies whole).
Manual: `doc/OBSERVABILITY.md`. Tests: `tests/suite/library/observability/` (322 tests, 7 files).

## (a) Lines for doc/CHANGELIST.md, "Current development" > "Standard library"

```
        * std.metrics: METRICS for a server, in the Prometheus way. `counter`, `gauge`, `histogram` (the latency buckets, `linear`, `exponential`, or
          your own), `summary` (quantiles over a sliding window in bounded memory - a merging t-digest) and the labelled forms `counter_vec`,
          `gauge_vec`, `histogram_vec`, `summary_vec` (`with("GET", "200").increment()`), made through a `registry` (`registry.shared()`, or the `metrics`
          class, which is the shared one shorter) with metric and label names checked as Prometheus checks them. Counting takes no lock - atomics: two
          threads that count 100,000 each leave 200,000 (30 ns for a counter, 70 ns for a histogram observation). The number of series of a labelled
          metric is capped (2000): the ones after it go to one `overflow` series and are counted, or throw. `exposition` writes the Prometheus text
          format 0.0.4 and OpenMetrics text, with the exact escapes of both. `metrics_http.mount(server)` is `GET /metrics` (OpenMetrics when the request asks for it).
          `http_metrics` counts requests, requests in flight, duration and the size of answers by method, route PATTERN and status,
          either by wrapping the routes (`instrument(server)`, exact, also when a handler throws) or through the server's hooks (`attach`).
          `process_metrics.install(registry)` adds the process (start time, uptime, CPU, resident memory, threads and open files on Linux) and
          the runtime (memory, limit, pressure, collections young and full, pause times). Manual: doc/OBSERVABILITY.md.
        * std.health: HEALTH CHECKS. `health.shared().check("database", { -> check_result.of(ping(), "no answer") })` with a timeout (a check that
          is stuck is "down" at its timeout while the report goes on), `cache_for`, `depends_on` (a check whose dependency is down does not run),
          `kinds("live" | "ready" | "startup")`, `not_critical`; the checks of a probe run at the same time. `health_http.mount(server)` is
          `GET /health /live /ready /startup`: 200 for up and degraded, 503 for down, a JSON report (messages only with `verbose`).
          `set_ready(false)` makes readiness say "draining" for a graceful shutdown.
        * std.trace: TRACING. W3C Trace Context (`trace_context.parse` of `traceparent` with every invalid form of the specification refused,
          `trace_state` for `tracestate`), spans (`tracer.shared().in_span("name") { ... }`: attributes, events, links, status, the current span of
          each fiber, `carry` to hand it to another thread or coroutine), samplers (`always_sampler`, `never_sampler`, `ratio_sampler`,
          `parent_sampler`), exporters (memory, console, JSON lines to a file, OTLP/HTTP JSON for any OpenTelemetry collector) behind a batch
          processor with a bounded queue that DROPS spans instead of making the program wait, and `trace_http.instrument(tracer, server)` /
          `trace_http.send(tracer, request)` to carry a trace from one server to the next. The current span is kept in a `localized` variable.
        * std.vars: PUBLISHED VARIABLES (Go's expvar). `vars.shared().integer("jobs")`, `.text`, `.decimal_number`, `.counts`, `.function`;
          `vars_http.mount(server)` is `GET /debug/vars` (all of them as one JSON object with the runtime's memory and collector figures) and
          `GET /debug/profile` (the table of `-profile`), for requests from this machine only unless you give a rule.
```

## (b) Licence block for doc/THIRD_PARTY_LICENSES.txt

None: no library of others was used.

## (c) Changes needed in shared files

None. Things noticed that belong to others, for the person who owns them:

* `http_server.sharp` does not run the `after` hooks of a request whose handler threw (an `http_error`, and the 404 / 405 the server gives itself), so a
  hook cannot see the status of those. `http_metrics.attach` works around it (counts such a request when the next one on the worker begins); a fix in
  `dispatch` (run the after hooks in a `finally`, or after the catch has made the answer) would make `attach` exact. Not done: that file is someone else's.
* `http_exchange` has no per-request storage and does not know the route pattern it matched; both middlewares therefore wrap handlers they register.
  A `route()` accessor on `http_exchange` (the pattern) would let a hook label by route.
* `stdlib/std/log` (another area) keeps its request id in `localized` variables too; a `log_context.with_trace(span)` could write `trace_id` / `span_id`
  into records using `tracer.shared().current()` - not done here, std.log is not mine.
