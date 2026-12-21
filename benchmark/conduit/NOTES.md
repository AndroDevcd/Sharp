# Conduit benchmark: what was measured and what it found

The night of 2026-12-19/20, in WSL on the development machine (Ryzen 9700X). The server and Postgres 18 on 8 hardware
threads, the challenge's load generator on the other 8, the full seed. Numbers compare builds on THIS machine; they
are not the challenge's leaderboard numbers.

## Results (highest probe that passed: 60 s ramp + 60 s measured, p95 < 500 ms, p99 < 1 s, errors < 1 %)

| build | users | note |
|---|---|---|
| Sharp 0.8.0, stock | 3,300 | held 5 minutes; fails above it with the CPU nearly idle |
| + the server's connections watched by the system (epoll) | 5,000 | |
| + the pool hands a connection to the one who waits | 19,000 | |
| + password hashes out of the collector's way, a larger young memory, the scheduler | 34,000 | `-youngmem 128M`; with 32M it is 28,000 |
| + statements without values kept by the server, a socket's two timeouts | 36,000 | 8,800 requests a second; the processor is the limit (app 42 %, Postgres 42 %) |
| + a list's page and its count sent as one batch (`pool.batch()`; the app's one change) | 38,000 | 9,200 requests a second |
| + the tags, an article and its comments answered in batches across requests (`answer_later`, `batcher`) | 48,000 | 12,300 requests a second; Postgres is the limit (50 %, the app 37 %) |
| + three settings of the session for the statements that take arrays | 54,000 | 13,250 requests a second |
| Java example (Spring Boot), for reference | above 40,000 | 40,000 passed at 10,600 requests a second (app 36 %, Postgres 43 %); 64,000 overloads the load generator |

The app's code is the same down to 36,000: what changed is the standard library and the VM. From there on the app uses what the library gained (src/reads.sharp is the batching).

## What was wrong, in the order found

1. **http_server (0.8.0)**: under connection churn some connections were not answered for up to 10 s while the rest
   took 1 ms. On Linux the workers no longer own connections: `socket_watch` (epoll), `http_server.event_loop`.
   Windows keeps the old loop, and with it whatever caused this (not proven which line).
2. **db_pool**: callers that had to wait looked again every millisecond, in ticket order - once a queue formed, the
   pool gave out about one connection a millisecond whatever its size. Now a queue of sleepers; the connection that
   comes back is handed to the first of them.
3. **The collector, with a few hundred threads**: half of every second was spent stopped.
   - a bcrypt check (33 ms, inside the VM) made every collection wait for it: bcrypt, scrypt, Argon2 and PBKDF2 now
     run in a safe region on copies of their input;
   - the young memory was a fixed 8 MB, filled a hundred times a second: `sharp -youngmem <size>` sets it. The right
     size depends on the load: 32M looked best in a short run and tipped over in a long one (slower requests live
     through a collection, are kept as old, and bring full collections every few seconds); 128M held.
   - `-gclog` now says how long stopping the threads took (it was invisible: the "pause" is only the collection).
   - **The scheduler**: a thread with nothing to run looked for work for 100 microseconds before it slept - right for
     coroutines handing work over, an eighth of the server's processor time for threads that wait for a database
     connection. A thread that waited long the last time now sleeps at once. (The coroutine stress rows are level
     with it, but for launch and mutex on 8 workers, about 5 % slower.)
4. **pg driver**: `sslmode` not given (prefer) failed on a server whose certificate is not accepted (any database on
   127.0.0.1). It now falls back to no TLS, as for a server that offers none.
5. **std.pki JWT** refuses HS256 secrets shorter than 32 bytes (the challenge's is 26). Not changed: the app signs
   and checks its tokens with `hmac.sha256` itself.

## Not done

- The strategy of the challenge's winners proper: statements sent together (pipelining), a batcher, answering
  without holding a thread. What is here is the plain app on a library with its faults taken out.
- Per request the app makes about 2,400 objects (a JSON tree, a value object for every cell of every row, a new
  string for every text in quotes that is used).
- A socket's 8 KB read buffer is kept for every open connection: 32,000 connections hold 256 MB of them.
- Windows has the old loop of http_server.
- std.pki's JWT refuses the challenge's secret (26 bytes): the app signs its tokens with hmac.sha256 itself.

## How to run it again (WSL; scripts in build/bench_numbers/conduit, not in git)

    conformance.sh 0.8.0 | dev        the challenge's 197 checks (dev: the 0.8.0 compiler with the repository's stdlib)
    search.sh <label> <folder> <first users> probes       (SHARP_VM=<vm> SHARP_OPTIONS="-youngmem 128M" for a build of the repository)
    diag.sh, gcsum.py, perf_run.sh, stacks.sh    one load run with the collector's log / a CPU profile / every thread's stack
