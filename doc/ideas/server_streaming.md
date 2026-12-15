# Streaming answers from a server (not built)

Set aside on 2026-12-08: "no streaming, at least right now. File it away as a future update."

Server-sent events were built on 2026-12-14 (`it.events()`, std.net#event_stream; the client std.net#event_source):
the answer is chunked and written as each event is sent; the after hooks run once before the head goes out; a
client that goes away is noticed by a write that fails and by `is_open()` / `wait()`. Large downloads and
reading a request in pieces are still not built.

## What it is

A route of `std.net#http_server` (and so of `@server`, std.net.api) builds its whole answer in
memory and the server writes it once the route's function has returned. That is right for JSON and
pages. It does not fit:

- a large download (a file of some hundred megabytes, a report written row by row);
- server-sent events (`text/event-stream`): a connection that stays open and is written to whenever
  something happens;
- an answer whose first part should reach the reader before the rest is worked out.

## What it would take

1. **The server.** `http_exchange` gets a way to write the answer in pieces: the status and headers
   go out with the first piece, `Transfer-Encoding: chunked` when the length is not known, and the
   worker keeps the connection until the route says it is done. The parts that assume "the answer
   is one array of bytes" are `answer_one` and the pipelined write in `http_server.sharp`.
2. **Reading in pieces too**, for an upload that should not be held in memory whole: today
   `http_form` reads the body as one array (http_form.sharp).
3. **`@server`.** A result type that means "written in pieces" - for example a function that takes
   an `http_stream` parameter and returns nothing - and for events a small class with
   `send(event, data)`.
4. **The client.** `http_response` gives its body whole as well; a streamed answer needs a way to be
   read piece by piece (`@api`: a result that is a stream).

## Open questions

- One name for both directions (`http_stream`), or two?
- Does a streamed route still run `after { }` hooks, and when?
- How a client that goes away mid-answer is noticed (a write that fails), and what the route sees.
- Whether `files(prefix, folder)` should stream large files by itself, with no change for the
  programmer. This is the cheapest first step and may be all most programs need.
