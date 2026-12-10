# Pending changes: structured logging (area "logging", std.log)

Nothing native was written and nothing was vendored into `runtime/third_party`: std.log is Sharp code only
(`stdlib/std/log/`), so there is no licence block for `doc/THIRD_PARTY_LICENSES.txt`, no door file and no build change.
`stdlib/std/system/logger.sharp` is untouched.

## (a) Lines for doc/CHANGELIST.md, "Current development" > "Standard library"

```
        * std.log: STRUCTURED LOGGING in the manner of Go's log/slog. A record is a time, a level, a message and typed
          attributes (`attr.text / integer / number / flag / elapsed / nanos / millis / moment / problem / group / lazy`);
          `slog` is the logger (`debug info warn error trace`, `log(level, ...)`, `with(attrs)`, `group(name)`, `enabled(level)`,
          `with_source(true)` for the file and line of the call); a lazy attribute is worked out only for a line that is written,
          and a disabled line allocates nothing. Levels are plain numbers (trace -8, debug -4, info 0, warn 4, error 8, and any
          number between: `log_level.info + 2` is "INFO+2"). Handlers: `text_handler` (logfmt, `key=value`, quoted and escaped
          so that a record is always one line), `json_handler` (one object per line, keys in a stable order, correct escaping,
          bytes that are not UTF-8 written as �), `console_handler` (colours with `ansi`), `multi_handler`, `level_filter`,
          `redacting_handler` (values of keys like password / token / authorization are replaced by [REDACTED]),
          `sampling_handler` (the first N of a repeated message per window, then `suppressed=N`), `async_handler` (a queue and a
          worker thread: with `drop_newest`, `drop_oldest` or `block` when it is full, a "log records dropped" note for a hole,
          `flush()` and `close()` write what is queued), and `rotating_writer` (a text_writer that appends to a file and rotates it
          by size, by day, or both, keeping the newest N). `log_context` keeps a request id and attributes per thread (`localized`)
          that every record carries. `access_log.install(server, logger)` adds one access line per request to an `http_server`
          through its before/after hooks (method, path, status, duration, bytes, remote) and a request id (the `X-Request-Id`
          header of the request when it is safe, else a new one; set on the answer too). `system_logger_bridge.attach(old, new)`
          sends a std.system `logger` into a `slog`. `log.info(...)` and the other helpers write to a default logger
          (`log.set_default`, `log.flush_on_exit()`). Manual: doc/LOGGING.md. std.system's `logger` is unchanged.
```

## (b) Licence block

None: no third-party code.

## (c) A change in a shared file that std.log would like (not made)

`stdlib/std/net/http/http_server.sharp`: `dispatch` runs the `after` hooks only when the handler returned. A handler
that throws (`http_error(404, ...)`, an exception answered with 500) skips them, so `access_log` has no line for exactly
the requests one most wants to see, and the request id stays in the thread's context until the next request. Running
the after hooks also on those paths fixes both (and also helps any other `after` hook, such as the CORS header of an error answer).

Old text (`private def dispatch`):

```
    private def dispatch(exchange: http_exchange) {
        try {
            for(i : _int64 = 0; i < before_hooks.size() && !exchange.is_answered(); i++) {
                run := before_hooks.at(i).run;
                run(exchange);
            }
            if(!exchange.is_answered()) { route(exchange); }
            for(i : _int64 = 0; i < after_hooks.size(); i++) {
                run := after_hooks.at(i).run;
                run(exchange);
            }
        } catch(refused: http_error) {
            exchange.status(refused.status);
            exchange.bytes(error_body(refused.get_message()), "application/json");
        } catch(problem: throwable) {
            report(exchange, problem);
            exchange.status(500);
            exchange.bytes(error_body("the server failed to answer"), "application/json");
        }
    }
```

New text:

```
    private def dispatch(exchange: http_exchange) {
        after_started : bool = false;
        try {
            for(i : _int64 = 0; i < before_hooks.size() && !exchange.is_answered(); i++) {
                run := before_hooks.at(i).run;
                run(exchange);
            }
            if(!exchange.is_answered()) { route(exchange); }
            after_started = true;
            for(i : _int64 = 0; i < after_hooks.size(); i++) {
                run := after_hooks.at(i).run;
                run(exchange);
            }
        } catch(refused: http_error) {
            exchange.status(refused.status);
            exchange.bytes(error_body(refused.get_message()), "application/json");
            if(!after_started) { run_after_hooks_after_error(exchange); }
        } catch(problem: throwable) {
            report(exchange, problem);
            exchange.status(500);
            exchange.bytes(error_body("the server failed to answer"), "application/json");
            if(!after_started) { run_after_hooks_after_error(exchange); }
        }
    }

    /** the after hooks for an answer the server made after a throw: a hook that throws here is passed over (the answer is already made) */
    private def run_after_hooks_after_error(exchange: http_exchange) {
        for(i : _int64 = 0; i < after_hooks.size(); i++) {
            run := after_hooks.at(i).run;
            try { run(exchange); } catch(ignored: throwable) { }
        }
    }
```

When this is applied, turn around the test `a handler that throws an http_error has no access line yet` in
`tests/suite/library/log/log_http.sharp` (the count becomes 1, status 404, level WARN) and delete the "LIMITS" paragraph
about it from `access_log.sharp` and `doc/LOGGING.md`.
