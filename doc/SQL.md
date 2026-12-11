# std.sql: databases (a generic layer, a pool, SQLite, PostgreSQL, MySQL / MariaDB)

`std.sql` is Sharp's answer to Go's `database/sql` and Java's JDBC: one set of interfaces for a database driver, one connection
pool, one way to run a statement and read rows, and three drivers that ship with it. Everything is Sharp code. The two network
drivers speak the databases' wire protocols themselves over `std.net` (tcp and tls); SQLite sits on the `sqlite` class that was
already in `std.data`.

> **Honest status.** The PostgreSQL and MySQL drivers were checked against the documented messages (known-answer byte vectors,
> RFC 7677 for SCRAM) and against FAKE servers written for the tests, over real sockets. They have **not** been run against a
> real PostgreSQL, MySQL or MariaDB: none was installed. The list of what a real-server smoke test must cover is at the end.

## Quick start

```
import ( std.sql )

pool := databases.open("postgres://app:s3cret@db.internal:5432/shop?sslmode=require");

pool.sql("insert into items (name, price) values (?, ?)").with("lamp").with(19.5).run();

class item { id : _int64 = 0; name : string = ""; price : decimal = 0; in_stock : bool = false; }
cheap := pool.sql("select * from items where price < ?").with(20).all<item>();          // list<item>
one   := pool.sql("select * from items where id = ?").with(7).first<item>();            // item? (null: no such row)
count := pool.sql("select count(*) from items").whole();                                // _int64

pool.transaction { tx ->                                    // all of it, or - when the block throws - none of it
    tx.sql("update accounts set balance = balance - ? where id = ?").with(50).with(1).run();
    tx.sql("update accounts set balance = balance + ? where id = ?").with(50).with(2).run();
};

pool.with_connection { c ->                                 // several statements on ONE connection
    c.sql("set search_path to tenant_7").run();
    rows := c.sql("select * from invoices").rows();         // streaming: read row by row
    while(rows.next()) { use(rows.row().text("number")); }
};
pool.close();
```

The same code runs on `mysql://app:secret@host/shop?tls=require` and `sqlite:///var/data/app.db` (or `sqlite::memory:`).
**`?` is the placeholder for every database**; the PostgreSQL driver turns it into `$1, $2 ...` (leaving quotes, comments,
dollar quotes and `??` alone). Never paste a value into the statement text.

## The pieces

| class | what it is |
|---|---|
| `databases` | the way in: `open(url)`, `open(settings)`, `connect(url)`, `register(driver)`; the driver registry |
| `db_settings` | host, port, user, password, database, TLS mode, timeouts, options; `parse(url)` |
| `db_pool` / `db_pool_settings` / `db_pool_stats` | the connection pool, its limits, its numbers |
| `db_query` | one statement with its values: `with(...)`, then `run / execute / rows / list / first_row / each / all<t> / first<t> / whole / number / text / exists`, `timeout(ms)` |
| `db_lease` | a connection held for a while (`pool.with_connection`); `sql`, `begin_transaction`, `transaction` |
| `db_transaction` | `sql`, `commit`, `rollback`, `savepoint { }` |
| `db_rows` / `db_row` / `db_value` / `db_column` / `db_outcome` | results: streaming rows, a row, a value, a column, what a statement without rows did |
| `db_error` and subclasses | failures with SQLSTATE, vendor code, server message |
| `db_driver`, `db_connection`, `db_prepared`, `db_cursor` | the driver interface (SPI) |
| `sqlite_driver`, `pg_driver` / `pg_connection`, `mysql_driver` / `mysql_connection` | the three drivers |

Naming: the classes are `db_*` and not `sql_*` because `std.data` already has `sql_exception`, `sql_row`, `sql_value`,
`sql_statement` (the SQLite class's own); the two can be imported together.

## URLs and settings

```
driver://user:password@host:port/database?key=value&...
```

User, password and database may be percent-encoded (`p%40ss`); an IPv6 host goes in brackets; the last `@` ends the login.
Default ports: 5432, 3306. Keys: `sslmode` or `tls` (`disable`, `prefer` = the default, `require`, `verify`; PostgreSQL's
`allow`, `verify-ca`, `verify-full` and MySQL's `true`, `false`, `skip-verify`, `ssl-mode=VERIFY_IDENTITY` are read too),
`connect_timeout` (seconds), `application_name`, `statement_timeout` (ms; the default query timeout); anything else is an
*option* handed to the driver (PostgreSQL sends it as a run-time parameter, e.g. `search_path`). Driver options:
`statement_cache` (0 turns the prepared statement cache off, default 64), `max_message_bytes` (the largest message accepted
from the server, default 256 MiB), PostgreSQL `binary=false` (results as text), MySQL `multi_statements=true`.

SQLite: `sqlite:///abs/path.db`, `sqlite:relative.db`, `sqlite::memory:`.

**TLS.** `disable`: never. `prefer`: ask, fall back to plain text when the server declines (a downgrade by someone in the
middle is possible: use `require` or `verify` whenever the network is not your own). `require` and `verify`: ask, fail when the
server declines. **In both the certificate and host name are checked**, because `std.net`'s `tls_socket` cannot skip that for one
connection (libpq's `require` does not check). For a server with a self-made certificate, call
`tls_socket.trust_everyone(true)` first: it is process-wide, for test servers only.

## Values, rows and NULL

A `db_value` has a *kind*: `NOTHING` (NULL), `BOOL`, `WHOLE` (exact `_int64`), `REAL`, `EXACT` (a decimal as its digits),
`TEXT`, `BYTES`, `DATE`, `TIME`, `TIMESTAMP`, `TIMESTAMP_ZONE`, `UUID`, `JSON`, `INTERVAL`, `ARRAY`. Dates and times are ISO
text that `std.time` reads (`row.date_value("born")`, `date_time_value`, `offset_date_time_value`).

| PostgreSQL | MySQL / MariaDB | SQLite | comes out as |
|---|---|---|---|
| bool | | | BOOL |
| int2, int4, int8, oid | tinyint .. bigint, year | INTEGER | WHOLE (exact; BIGINT UNSIGNED above 2^63: EXACT) |
| float4, float8 | float, double | REAL | REAL (float4 with its 7 digits; NaN and infinities as TEXT) |
| numeric | decimal | | EXACT |
| text, varchar, bpchar, name | char, varchar, text, enum, set | TEXT | TEXT |
| bytea | binary, blob (charset 63), geometry | BLOB | BYTES |
| date, time, timestamp, timestamptz, timetz | date, time, datetime, timestamp | | DATE, TIME, TIMESTAMP, TIMESTAMP_ZONE |
| uuid, json, jsonb, interval | json | | UUID, JSON, INTERVAL |
| arrays of the above (any depth, NULL items) | | | ARRAY (nested) |
| anything else | | | TEXT |

**Typed reads do not guess.** `text()`, `whole()`, `number()`, `flag()`, `bytes()` ... throw `db_error` when the column is NULL or
cannot be read as that (a text that is not a number, 2.5 as a whole number). For columns that may be NULL: `is_null(name)`,
`maybe_text(name)` (a `string?`), `text_or(name, otherwise)` and the same for whole, number, flag. Conversions that do hold: a
whole number as text, a text as a number when it is one, a real without a fraction as a whole number, a flag as 0 and 1, bytes
as their UTF-8 text. The scalar helpers on a query (`whole()`, `number()`, `text()`) give 0 / "" when there is no row or the
value is NULL (`select max(x)` on an empty table).

Mapping to classes: `all<t>()`, `first<t>()`, `row.to_object<t>()` fill an object of a class of yours: a column fills the field
of its name (`created_at` fills `created_at` or `createdAt`); a `string?` field takes NULL. It goes through `std.data`'s json
mapping, so a NUMERIC with more than 15 digits is read as a decimal there: read such a column with `text()`.

Values going in: `with(text | decimal | _int64 | bool | date | date_time | offset_date_time)`, `with_bytes`, `with_null`,
`with_maybe(string?)`, `with_json(text)`, `with_array(list<db_value>)` (PostgreSQL: `where id = any(?)`), `with_value(db_value)`.
Arrays have no MySQL or SQLite form (`db_error`).

## Results are streams

`rows()` gives a `db_rows`: the network drivers read each row off the connection when `next()` asks, so a million rows are not
held. The connection is busy until the result is read to its end or `close()`d (a pool connection goes back then); `list()`,
`all<t>()`, `first_row()`, `each { }` read and close for you. A statement while a result of the same connection is open is
refused with a `db_error` that says so. SQLite reads its rows one at a time too (it is in-process).

## Transactions

`pool.transaction { tx -> }`, `transaction(level, read_only, work)`, `lease.begin_transaction()` (then `commit()` / `rollback()`
yourself), `tx.savepoint { }` (undone when the block throws, the transaction goes on). Isolation: `db_isolation.READ_UNCOMMITTED,
READ_COMMITTED, REPEATABLE_READ, SERIALIZABLE` (PostgreSQL: `BEGIN ISOLATION LEVEL ... READ ONLY`; MySQL: `SET TRANSACTION
ISOLATION LEVEL ...` then `START TRANSACTION [READ ONLY]`; SQLite is serializable always and runs read-only transactions with
`PRAGMA query_only`). `pool.transaction_retrying(attempts, level, work)` runs the block again, with a growing pause, when it
fails with something a second try can cure (`db_error.is_retryable()`: serialization failure 40001, deadlock 40P01 / MySQL 1213,
lock timeout 55P03 / 1205). The block must be safe to run again: what it did outside the database is not undone.
A transaction left open when a connection goes back to the pool is rolled back; one whose connection died is lost and the
connection is thrown away. In PostgreSQL a failed statement fails the transaction (25P02 until rollback) and `COMMIT` of a failed
transaction does not commit: the driver throws instead of reporting success.

## Errors

Every failure is a `db_error` (an `io_exception`): `sqlstate` (five characters; PostgreSQL and MySQL send it, SQLite's is worked
out from its result code: 23505 unique, 23502 not null, 23503 foreign key, 23514 check, 42601 syntax, 42P01 no such table,
42703 no such column, 55P03 locked, HY000 the rest), `code` (MySQL's error number, SQLite's extended result code),
`severity`, `server_message`, `detail`, `hint` (PostgreSQL), `statement` (the text that failed). Tests for a kind of
failure: `is_unique_violation()`, `is_foreign_key_violation()`, `is_not_null_violation()`, `is_constraint_violation()`,
`is_syntax_error()`, `is_serialization_failure()`, `is_deadlock()`, `is_retryable()`, `is_connection_failure()`.
Subclasses: `db_connection_lost` (the connection is gone; the pool discards it), `db_timeout` (a lost connection too),
`db_protocol_error` (the server's bytes are not the protocol), `db_pool_error` (no connection could be had).

## The pool

`db_pool_settings`: `max_open` (10), `max_idle` (4), `idle_timeout` (10 min), `max_lifetime` (30 min), `health_check_after`
(30 s: a connection idle that long is pinged before it is handed out; one that does not answer is replaced without the
caller noticing), `acquire_timeout` (30 s; 0 = forever), `on_connect { c -> }` (session setup), `set_clock` (tests).

* Connections are opened when needed, never beyond `max_open`; a failed open frees its place.
* When all are in use the caller **waits in order of arrival** (a ticket queue; a caller that gave up is skipped) and gets
  a `db_pool_error` after `acquire_timeout`.
* A connection that fails, closes, was left in a transaction or with a half-read result is closed, not reused.
* `stats()`: open, in use, idle, waiting, handed out, waited (count and total / longest ms), timeouts, opened, and why connections
  were closed (idle, lifetime, over the idle limit, broken), failed pings and opens.
* `prune()` closes idle connections that have expired; `close()` closes idle ones at once and the rest as they come back.

Limits: no thread of its own, so idle time and lifetime are looked at when a connection is taken or given back (call `prune()`
from a timer if the pool sits idle); waiting is by polling every millisecond (the VM has no condition variable), the order is
exact but hundreds of waiting threads cost a little CPU; a statement is never retried automatically; a `db_lease` is for one
thread at a time.

## Timeouts and cancellation

`query_timeout_ms` of the settings (or `statement_timeout` in the URL), or `.timeout(ms)` on one statement, is the longest the
server may be silent. When it runs out the driver tells the server to stop (PostgreSQL: a CancelRequest on a second plain
connection with the process id and key from login; MySQL: `KILL QUERY <id>` on a second connection with the same login) and the
connection is closed: `db_timeout`. `lease.cancel()` does the same on demand, from another thread (SQLite: `sqlite3_interrupt`).
For SQLite the timeout is the busy timeout (how long to wait for a lock), not a limit on a running statement.
There is no connect timeout: `tcp_socket.connect` has none.

## PostgreSQL (`pg_*`)

Protocol 3.0. Startup, `SSLRequest` (bytes after the one-byte answer are refused: CVE-2021-23222), logins cleartext, md5 and
SCRAM-SHA-256 (the client checks the server's signature, refuses a server nonce that does not continue its own and iteration
counts above 1,000,000). Statements without values go in the simple protocol (several statements per text are fine); with values in
the extended protocol: Parse / Describe / Sync once, then Bind / Execute / Sync, with the statement kept by name in an LRU cache
(64), so the second run is one round trip. Parameters travel as text (bytea as raw bytes); results come in the **binary** format
for every type `pg_types.binary_ok` lists and in text for the rest. Notices are kept (`notices()`), `LISTEN` / `NOTIFY`
(`listen`, `unlisten`, `notify`, `take_notifications`, `wait_for_notification(ms)`), `COPY ... FROM STDIN` (`copy_in`) and
`TO STDOUT` (`copy_out`). A FATAL error ends the connection at once. "cached plan must not change result type" re-prepares once.
Reach the extras with `lease.connection() as pg_connection`.

Not done: SASLprep of non-ASCII passwords (the password is used as its UTF-8 bytes), channel binding (`-PLUS`), GSS / SSPI /
Kerberos, replication, large objects, the function-call message, protocol 3.2, unix sockets, several hosts, binary *parameters*
other than bytea (the server parses the text), a `?` that is a JSON operator inside a statement *with* values must be written `??`.

## MySQL / MariaDB (`mysql_*`)

Handshake v10, TLS (the SSL request), `mysql_native_password`, `caching_sha2_password` (fast path; the full path over TLS with
the password inside the encrypted connection), authentication switch, `mysql_clear_password` and `sha256_password` over TLS only.
Statements without values: `COM_QUERY` (text results converted by column type). With values: `COM_STMT_PREPARE` / `EXECUTE`
(binary protocol, values and rows), cached by text (64), `COM_STMT_CLOSE` when they leave the cache. Several results (with
`multi_statements=true`): the first is read, the others read away. LOCAL INFILE is never answered with a file. Packets over 16 MB
are split and joined.

Not done: the RSA key exchange of `caching_sha2_password` / `sha256_password` **on a connection without TLS** (Sharp has no RSA:
use TLS; a server that does not have the password cached answers with an error that says so), `ed25519` and other plugins, the
compressed protocol, session tracking, `COM_STMT_SEND_LONG_DATA` (a value must fit one packet: the server's
`max_allowed_packet`), unix sockets, a connect timeout. `tinyint(1)` is a WHOLE number (MySQL has no bool type); `DATETIME` and
`TIMESTAMP` come without a zone (the session's time zone).
`mysql_connection.over(wire, settings, true)` logs in over a wire the caller says is encrypted (an ssh or stunnel tunnel) and
allows the cleartext methods on it.

## SQLite (`sqlite_driver`)

The `sqlite` class of `std.data` opens the database; statements run through SQLite's own C functions, so rows stream, every value
has its exact SQLite type, and a mistake in the SQL is a `db_error` with a SQLSTATE. `sqlite::memory:` is a database of ONE
connection: a pool of them has one empty database per connection, so use a file or `max_open(1)`. A BLOB comes out as BYTES,
TEXT as TEXT; a flag goes in as 1 / 0 and comes back WHOLE.

## Writing a driver

Implement `db_driver` (`name`, `open(db_settings)`), `db_connection` (`execute`, `query`, `prepare`, `begin`, `commit`,
`rollback`, `ping`, `close`, `is_open`, `server_version`, `set_timeout`, `cancel`), `db_prepared` and `db_cursor`
(`columns`, `fetch`, `close`, `outcome`). `databases.register(driver)` makes it known by name. The promises are in
`db_driver.sharp`: `?` placeholders, `db_error` with SQLSTATE for server errors, `db_connection_lost` for a dead wire,
`close()` safe twice. `tests/suite/library/sql/sql_pool.sharp` has a small driver for the tests that is a good template.
`db_stream` (bytes off a connection with exact reads and timeouts that lose nothing) is reusable for another wire protocol.

## Keystone on std.sql

`std.keystone` (the Room-style layer) is written against the SQLite class directly (`db.sql(...).with(...)`, `columns()`,
`parameter_names()` to check queries while compiling). To put it on `std.sql` the steps are: (1) take a `db_pool` where it takes a
`sqlite`; (2) its compile-time checks need `columns()` / `parameter_names()` of a *prepared* statement without running it:
`db_prepared` has `parameter_count()`, a `columns()` accessor on it would complete that (the PostgreSQL driver already learns both
from Describe, MySQL from Prepare, SQLite from `sqlite3_prepare`); (3) its migrations use `pool.transaction`; (4) the
placeholder style is already portable. Nothing in `std.sql` needs to change for (1), (3) and (4); (2) is one small addition to
`db_prepared`. Keystone was not touched.

## Where things are

`stdlib/std/sql/`: `db_errors` `db_value` `db_driver` `db_query` `db_pool` `db_stream` (generic) · `sqlite_driver` ·
`pg_connection` `pg_protocol` `pg_types` `pg_scram` · `mysql_connection` `mysql_protocol`.
Tests: `tests/suite/library/sql/` (`sql_core`, `sql_sqlite`, `sql_pool`, `postgres`, `postgres_server`, `mysql`, `mysql_server`,
and the fake servers `fake_postgres`, `fake_mysql`).

## What the tests are, and what a real server must still be asked

* `postgres.sharp`, `mysql.sharp`: known answers - RFC 7677's SCRAM-SHA-256 example, md5 and mysql_native_password /
  caching_sha2_password scrambles computed with Python's `hashlib`, byte-exact startup / handshake messages, binary values from the
  documented formats (numeric, timestamps, arrays, ...), packet framing including the 16 MB split.
* `postgres_server.sharp`, `mysql_server.sharp`: the fake servers (real sockets, threads): login in every method, simple and extended
  queries, text and binary results, transactions, errors, notices, notifications, COPY; hostile servers (cut mid-result, lengths
  that lie, wrong sequence numbers, messages out of order, silence -> timeout and cancel, FATAL errors, a server that restarts).
* `sql_sqlite.sharp`: the generic layer against a real SQL engine (SQLite). `sql_pool.sharp`: the pool against a test driver with a
  clock moved by hand. `sql_core.sharp`: URLs, registry, values, and the pool over both fakes.

A smoke test against REAL servers (PostgreSQL 14, 16 or 17; MySQL 8.0 and 8.4; MariaDB 10.11 and 11) should cover:
1. login with each method the server can be set to (scram-sha-256, md5, password; MySQL native and caching_sha2 with a cold and a
   warm cache, over TLS) and with TLS `require` / `verify` against a real certificate; a wrong password; a missing database;
2. every column type of the table above, in the simple and the extended / prepared protocols, with NULLs, empty strings, very
   large values (above 16 MB for MySQL), unicode, `bigint` extremes, `numeric` of many digits, dates before 1970 and after 2038,
   `timestamptz` in a session with another time zone, arrays with NULLs, `jsonb`;
3. `INSERT ... RETURNING` (PostgreSQL) and `last_id` / affected rows (MySQL), `ON CONFLICT`, multi-statement texts;
4. transactions at each isolation level, savepoints, a serialization failure and a deadlock produced on purpose and retried;
5. a statement cancelled by its timeout (`pg_sleep`, `SLEEP()`), and the server killing a connection (`pg_terminate_backend`,
   `KILL`, `wait_timeout`) between and during statements; a restart of the server under a running pool;
6. `LISTEN` / `NOTIFY`, `COPY` both ways, notices;
7. a pool under load (hundreds of threads on a handful of connections) for a few minutes: no leaked connection, no corrupted
   conversation (`stats()` must end with `in_use` 0 and `waiting` 0);
8. behind pgbouncer (transaction mode: the statement cache must be off: `statement_cache=0`) and a MySQL proxy.
