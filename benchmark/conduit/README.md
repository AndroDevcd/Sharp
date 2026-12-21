# Conduit in Sharp

Front: direct

The server of the [multicore server challenge](https://github.com/arjaythedev/multicore-server-challenge): RealWorld's
"Conduit" (a Medium clone, 19 routes) on PostgreSQL, written the plain way with the standard library only.

| | |
|---|---|
| HTTP | `std.net`'s `http_server` |
| PostgreSQL | `std.sql` (the driver and the pool) |
| JSON | `std.data`'s `json_value` |
| bcrypt, HMAC | `std.crypto` |

One handler for a route, the reference statements of the challenge's SPEC.md as they are, nothing kept between
requests.

```
bash build.sh
DATABASE_URL=postgres://conduit:conduit@127.0.0.1:5432/conduit JWT_SECRET=... HOST=0.0.0.0 PORT=3000 bash start.sh
```

It needs a Sharp with `pool.batch()` (after 0.8.1): the lists send their page and their count together.

`build.sh` and `start.sh` use the Sharp that is in use (`hone sharp use <version>`), or the one `SHARP_VERSION` names:
the same source is built with a released Sharp and with the one being worked on, to see what the library's changes do.

The challenge's own checks (its conformance suite) and its load generator are run from a checkout of the challenge:
`bash test/run.sh <this folder>`.
