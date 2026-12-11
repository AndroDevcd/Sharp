# Rate limits

`@rate_limit` in front of a route of a `@server` says how often it may be called. The limit is asked before
anything else - before the guards, before the request is read - so what is turned away costs the server nothing more.

```
@api @server
interface todo_service {
    @GET("/todos") @rate_limit(1000, 3600000)               // 1000 calls an hour, from each client address
    def all() : list<todo>;

    @POST("/todos") @status(201)
    @rate_limit(limit: 100, per_ms: 3600000, bucket: "todo_add", config: { it ->
        it.burst(10, 1000)                                  // and at most 10 in any second
          .key_by_header("X-Api-Key")                       // counted by API key (by address when there is none)
          .limit_for({ call -> call.header("X-Plan") == "pro" ? 1000 : 100 });
    })
    def add(@body wanted: new_todo) : todo;
}
```

A call over its limit is answered `429` with `Retry-After` (whole seconds) and

```
{"error":"rate_limited","bucket":"todo_add","reset_at_sec":1790000000,"scope":"burst"}
```

`scope` says which window refused, `burst` or `window`. Nothing says how large the limit is or how many calls the caller
has made: that only helps whoever is trying to stay just under it.

## The annotation

```
annotation rate_limit(limit: _int64, per_ms: _int64, bucket: string = "", config: (rate_settings)() = no_rate_config)
```

| | |
|---|---|
| `limit`, `per_ms` | `limit` calls in `per_ms` milliseconds: the **long window**. Only these two are needed. |
| `bucket` | the name of the limit; the route's class and function without saying. **Routes with one bucket share their counts** and must say the same `limit` and `per_ms`. |
| `config` | a lambda that is given the `rate_settings` and says everything else (below). It runs once, when the server's routes are made. |

Values are written all by position (`@rate_limit(100, 3600000, "todo_add", { it -> ... })`) or all by name. In front of
the class or interface the annotation is the limit of every route that has none of its own (a `bucket` there is shared by
all of them). Anywhere but a class or interface with `@server` it is an error of the build.

## What the lambda can say

Every function returns the settings, so the calls chain.

| | |
|---|---|
| `burst(max, per_ms)` | at most `max` in any `per_ms` ms, on top of the long window (held between 10 ms and 5 minutes) |
| `burst_percent(p, per_ms)` | `p` percent of the limit (never fewer than 3 calls) |
| `no_burst()` | only the long window counts |
| `burst_shadow()` | the burst window counts and reports, but refuses nothing |
| `sliding()` | the long window slides, like the burst window, instead of being fixed from the caller's first call |
| `key_by_ip()` | what there is without saying: one client address is one caller |
| `key_by_header(name)` | the calls with one value of the header (an API key) are one caller; a call without it is counted by its address |
| `key_by({ call -> ... })` | any text; `""` falls back to the address |
| `cost(n)`, `cost_by({ call -> ... })` | what a call weighs (at least 1). The **server** decides, never the client. A call that does not fit is refused whole |
| `limit_for({ call -> ... })` | the limit of this call: plans and tiers |
| `exempt({ call -> ... })` | a call for which this says true is not counted |
| `shadow()` | do the arithmetic and report what would be refused, refuse nothing: measure before enforcing |
| `off()` | the kill switch |
| `expose_limits()` | `RateLimit-Limit`, `-Remaining` and `-Reset` on every answer, and on the refusal |
| `fail_open()` | when the store fails the call goes on (it is refused with 500 otherwise) |
| `also(bucket, limit, per_ms, { more -> ... })` | a second limit on the route, with a name and settings of its own - per address AND per API key. A call goes on only when every limit lets it |

A long window of at least two minutes has, without saying, a burst window of **40% of the limit per minute**, enforced.
A shorter window is a burst window already.

## The two windows

A call is let through only when **both** windows have room, and a refusal by either counts nowhere.

* The long window is **fixed and anchored**: it opens with the caller's first call (not at a clock hour) and counts up to
  the limit until `per_ms` have passed. With `sliding()` it is the counter below instead.
* The burst window is a **sliding-window counter**: the count of the current sub-window and of the one before are kept,
  the older one decays linearly, and `estimate = previous * (W - elapsed) / W + current` is the estimate of the calls in
  the last `W` ms. Two numbers per caller, no log of calls, no double spending at the edge of a window.

This is the design of the rate limiter of Rolling Record; `rate_algorithm.sharp` is its Sharp form (numbers in, a decision
out, nothing else) and the tests of the burst window are those of its `burst_test.ts`.

## Where the counts are kept, and who the client is

The server's choices, not a route's: `served.rate_limits()` (`std.net.api#rate_limiting`).

```
limits := served.rate_limits();
limits.use_memory();                                // what there is without saying: this process, at most 100,000 callers
limits.use_file("limits.db", true);                 // a SQLite file all the processes of the server share
limits.use_file("limits.db", false);                // a file for each process (limits.db-<process>)
limits.use_keystone(data.connection());             // the connection of a Keystone database
limits.use_store(my_store);                         // any std.net.api#rate_store
limits.trust_proxy("10.0.0.0/8");
limits.on_event({ e -> println(e.kind + " " + e.bucket + " " + e.who); });
```

* **Memory** is the fastest and is each process's own: with `processes: 4` a limit of 100 is 100 in each. A full store
  forgets the callers idle longest first, so an attacker who sends a different key every time cannot fill the memory.
* **A file or a Keystone connection** makes each check one `begin immediate` transaction, so processes that share the
  file share one limit. Keys that are secrets (API keys) are stored as their SHA-256 fingerprint, never as they are.
  Callers idle longer than their windows are deleted, at most once a minute. In a Keystone database whose `@keystone`
  says `drop_removed`, a migration would remove this table: use a database of its own or `use_file`.
* **The client's address** is the one the connection came from. Only when that is a proxy named with `trust_proxy` (one
  address, or an IPv4 range like `10.0.0.0/8`) is `X-Forwarded-For` read - from the right, to the first address that is not
  one of those proxies. Without `trust_proxy` the header is never read: anyone can write it.
* **Events** (`on_event`): `blocked`, `would_block` (shadow), `near_limit` (90% of the long window, once), `burst_hit`
  (once for each sub-window, so a log cannot be flooded) and `store_failed`. `e.who` is `ip:...`, or the first 8 characters
  of the fingerprint of a key - never the key.
* **A failing store** refuses the call with 500, unless the settings say `fail_open()`: a store that breaks must not open
  every limit at once.

## One limit for many servers - on any platform

Processes and machines that must share one limit need somewhere they all can read and write. Which platform that is - Redis,
Postgres, MySQL, DynamoDB, memcached, etcd, a REST service, a shared file - changes, and so do the rules about what it can do. So
the shared limit stands on **two small contracts** (`rate_backend.sharp`), and a platform needs only ONE of them:

| contract | the platform can | what it gives | store built on it |
|---|---|---|---|
| `rate_cas_backend` | **change a value atomically**: replace it only if nobody changed it meanwhile (SQL `update ... where version = ?`, DynamoDB conditional puts, etcd transactions, memcached `cas`, Redis `WATCH`, HTTP `If-Match`, S3 conditional writes) | **the exact limit**: every rule, the fixed window anchored at the first call too | `cas_rate_store` |
| `rate_counter_backend` | **add to a number atomically** (Redis `INCRBY`, memcached `incr`, DynamoDB `ADD`, SQL upsert `n = n + ?`) | **sliding windows** (both): the fixed anchored window needs the first call's time, which counters cannot keep, so it is carried out as a sliding window | `counter_rate_store` |
| `rate_store` (neither of the above, or one round trip for the whole check: a stored function, a Lua script) | do the whole check atomically | anything | yours |

```
limits.use_cas(my_backend.exact());                 // a rate_cas_backend
limits.use_counters(my_backend.counters());         // a rate_counter_backend
limits.use_redis("redis://:secret@cache:6379/2");   // Redis, the exact one (WATCH / MULTI / EXEC)
limits.use_redis_counters("redis://cache:6379");    // Redis, sliding, one command a step
limits.use_store(new cas_rate_store(backend, "myapp:limits:", false));   // other key prefix, this machine's clock
```

**A backend is three or four small functions.** `rate_cas_backend` is `update(key, ttl_ms, change)` - give `change` the value now there
(null when none), keep what it answers if nobody changed the key meanwhile, ask again with the new value if somebody did - plus
`clock_ms()` and `close()`. `rate_counter_backend` is `add(key, delta, ttl_ms)`, `read(key)`, `clock_ms()`, `close()`.
`memory_backend` is the reference (it shares nothing: a stand-in for tests and the shortest code that does it), `redis_backend` a
real one, and `tests/suite/library/net/rate_backends.sharp` has a SQL backend of 25 lines as the example of a third.

**Then run the conformance kit**, which says in words what is wrong:

```
problems := rate_backend_kit.check_cas(my_backend.exact());        // or check_counters(...)
// an empty list: it does what a limit relies on - values and counters, ttl, the clock, and THREADS CANNOT LOSE AN UPDATE
```

The clock: machines differ about the time by a little, and a limit several share must not. The algorithm is given the backend's
clock (`clock_ms()`, asked again each minute and kept as its difference to this machine's; -1 when the backend has none). A caller's key
that is a secret (an API key) is kept as its SHA-256 fingerprint. The backend forgets idle callers by itself (their keys expire).

**Redis** (`std.net.redis`, a client of its own: `redis_client.open("redis://[user:password@]host[:port][/db]")`, `rediss://` for TLS,
`command(...)`, pipelined `exchange(...)`, RESP2) is checked against a fake server in the tests that speaks RESP and does WATCH conflicts,
and against the protocol's published examples; **it has not been run against a real Redis server**.

## Testing a limit: setting what a caller has used

Every store of std.net.api (memory, SQLite, the two shared stores - so Redis and any backend of yours too) is a `rate_fillable`: a
test can put a caller at any count in ONE step, to see that nobody gets over the limit without making thousands of calls.

```
limits := served.rate_limits();
limits.fill("todo_add", rate_limiting.address_key("127.0.0.1"), 99);     // 99 of 100 used
http.POST(...)                                                            // 200: the hundredth
http.POST(...)                                                            // 429

limits.fill("todo_add", rate_limiting.header_key("my-api-key"), 1000000);       // far over: refused, and stays refused
limits.fill("todo_add", rate_limiting.address_key("127.0.0.1"), 1, 10);  // ... and 10 in the burst window
```

`fill(bucket, who, used)` and `fill(bucket, who, used, burst_used)` use the numbers of `@rate_limit` for the bucket (a limit that is
not known is an error, not a silent nothing); `address_key`, `header_key` and `custom_key` are the keys the three ways of telling callers
are counted under. Below that, `store.fill(bucket, key, rule, used, burst_used, now_ms)` on any store. Time can be moved by hand too:
`limits.set_clock({ -> my_clock })`. Nothing in a server calls any of this.

## What it does not do

* The counts of one route's limits are not taken back when a later limit (`also`) refuses: the earlier ones have counted.
* A counter backend carries out the fixed window as a sliding one, and is a little STRICTER than said when many calls hit it at once
  (a call that is counted and taken back is counted for a moment) - never looser.
* Limits are not read from a database at run time. (Rolling Record's `rate_limit_config` table changes limits and flips the
  kill switch without a deploy; a `rate_store` of your own can do that.)

## Where it is

`stdlib/std/net/api/`: `rate_limit.sharp` (the annotation), `rate_settings.sharp` (the lambda's settings),
`rate_algorithm.sharp` (the decision), `rate_store.sharp` (memory, SQLite, `rate_fillable`), `rate_backend.sharp` (the two contracts and the
conformance kit), `cas_rate_store.sharp` and `counter_rate_store.sharp` (the shared stores), `memory_backend.sharp`, `redis_backend.sharp`,
`rate_limiting.sharp` (the check, the 429, the proxies, the events, `fill`), `rate_limit_generator.sharp` (where the annotation may stand),
the routes themselves in `server_generator.sharp`; the Redis client in `stdlib/std/net/redis/`. Tests:
`tests/suite/library/net/rate_limit.sharp`, `tests/suite/library/net/rate_backends.sharp`, `compiler/tests/backend/fail/rate_limit_rules.sharp`.
