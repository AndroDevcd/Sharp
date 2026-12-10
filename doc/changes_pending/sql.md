# Pending changes of the area `sql` (2026-12-10)

## (a) Lines for doc/CHANGELIST.md

Under "Standard library":

* `std.sql`: databases through one interface (like Go's database/sql and JDBC), all of it Sharp code: `databases.open("postgres://user:pw@host/db?sslmode=require")` (also `mysql://`, `sqlite:///file.db`, `sqlite::memory:`) gives a `db_pool`; `pool.sql("... ?").with(v).run() / list() / rows() / all<t>() / first<t>() / whole() / text() / exists()`, `pool.transaction { tx -> }` (isolation levels, read only, `tx.savepoint { }`, `transaction_retrying`), `pool.with_connection { c -> }`; `?` is the placeholder for every database
  * `db_pool`: max open / idle, idle timeout, max lifetime, health check (ping before hand-out), waiting in order of arrival with a timeout, `on_connect`, `stats()`, `prune()`; a connection that broke, was left in a transaction or half-read is thrown away
  * results stream: `db_rows` reads the rows off the connection as `next()` asks; `db_row` reads by name or position, typed (`whole` is exact to the last digit, `text`, `number`, `flag`, `bytes`, `date_value`, ...) and refuses NULL unless asked (`maybe_text`, `text_or`); `all<t>()` maps rows to objects of a class
  * `db_error` carries the SQLSTATE, the vendor code, the server's message, detail and hint, and the statement; `is_unique_violation()`, `is_deadlock()`, `is_retryable()` and others; `db_connection_lost`, `db_timeout`, `db_protocol_error`, `db_pool_error`
  * a driver interface (`db_driver`, `db_connection`, `db_prepared`, `db_cursor`) and `databases.register(driver)`
* `std.sql` PostgreSQL driver (`pg_connection`): wire protocol 3 over tcp / tls: SSL request, logins cleartext, md5 and SCRAM-SHA-256, simple and extended protocol with a prepared statement cache, results in the text and the binary format (bool, ints, floats, numeric as exact text, text, bytea, dates, times, timestamps, uuid, json, jsonb, arrays), notices, `LISTEN` / `NOTIFY`, `COPY` in and out, cancel requests, timeouts
* `std.sql` MySQL / MariaDB driver (`mysql_connection`): client protocol over tcp / tls: handshake v10, `mysql_native_password`, `caching_sha2_password` (fast path; full path over TLS), authentication switch, text protocol and prepared statements (binary protocol) with a cache, common types, several results, `KILL QUERY` cancel, timeouts; LOCAL INFILE is never answered
* `std.sql` SQLite driver (`sqlite_driver`) over the `sqlite` class: streaming rows, exact types, SQLSTATEs worked out from SQLite's result codes
* Not in the drivers: the RSA key exchange of MySQL's `caching_sha2_password` without TLS, SASLprep, SCRAM channel binding, GSS / Kerberos; the network drivers were checked against the documented messages and fake servers, not a real PostgreSQL or MySQL (doc/SQL.md lists the smoke test)

Under "Virtual machine": none (no native code).

## (b) Block for doc/THIRD_PARTY_LICENSES.txt

None: no library of others was added. The drivers are written in Sharp from the public protocol documentation of PostgreSQL
(https://www.postgresql.org/docs/current/protocol.html) and MySQL (https://dev.mysql.com/doc/dev/mysql-server/latest/PAGE_PROTOCOL.html);
SCRAM follows RFC 5802 / 7677. No code was copied.

## (c) Changes needed in shared files

None required. Optional, for Keystone later (not done, Keystone and sqlite.sharp were not touched): `db_prepared` could get a `columns()`
accessor so that Keystone's compile-time query checks can run through `std.sql`; see doc/SQL.md, "Keystone on std.sql".
Also optional: a `tcp_socket.connect(host, port, timeout_ms)` in std.net would give the drivers a connect timeout (they have none).
The test files are in `tests/suite/library/sql/` (entry.sharp declares the parent group `suite.library.sql`).
