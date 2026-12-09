# Keystone: a Room-style SQLite API (the design it was built from)

Written 2026-12-09. **BUILT the same day: the manual is `doc/KEYSTONE.md`.** This file is the plan the work followed;
where the two differ, the manual is right. What changed on the way, and why:

* `@dao` and `@keystone` classes are plain classes (Sharp has no `abstract` keyword); a database extends
  `keystone_database`, a DAO may extend `keystone_dao` (for `database().transaction { }`).
* `@transaction` on a function with a body is not possible (only bodiless functions can be overridden); it goes with a `@query`.
* Foreign key actions and conflicts are enums: `foreign_action.cascade`, `conflict.replace`. A composite key is
  `@primary_key(place: 1)`, `@primary_key(place: 2)`.
* A class that rows are made into but that is not an entity is named in `@dao(results: { ... })`; `@embedded` repeats the
  field's class (`@embedded(of: address)`); both because a generator sees only the classes an annotation names.
* A `flow` is a callback (`watch { }`), delivered synchronously after the commit - so tests need no sleeping.
* Tables a query reads and writes come from SQLite's plan (EXPLAIN); Room uses a grammar. Writes by other connections
  are not seen.
* The identity hash is a hash of a canonical description (Room's recipe), not of the CREATE text.
* Schema changed but version not: a warning at compile time, an error at open time (a compile error would fire on
  every edit during development).
* Removed columns are kept only when they cannot hurt (nullable or defaulted); migration path is the shortest chain.
* `test_keystone()` also gives `start_at(path, version)`; `verify_migrations` (replay every exported schema) is not built.
* Not built: `@transaction` wrappers, views, FTS, `@raw_query` as a `flow`, async variants, partial entities for
  insert / update (`entity = ...`), `@embedded` primary keys.

**Keystone** is the standard library module `std.keystone`. You describe your data with plain classes and
annotations - entities, DAOs, a database - and the compiler writes the SQL plumbing and **checks every
query against the real schema while the program is compiled**. The name: a keystone is the one stone that
locks an arch together, and the database class is the one declaration that locks every entity and DAO
into place (and a keystone is the *key* piece, like a primary key).

It is inspired by Android's Room ([entities](https://developer.android.com/training/data-storage/room/defining-data),
[DAOs](https://developer.android.com/training/data-storage/room/accessing-data),
[relations](https://developer.android.com/training/data-storage/room/relationships),
[migrations](https://developer.android.com/training/data-storage/room/migrating-db-versions)); the check of
queries follows Room's compiler: it builds an in-memory SQLite database from the entities and *prepares every
query against it* ([DatabaseVerifier.kt](https://github.com/androidx/androidx/blob/androidx-main/room3/room3-compiler/src/main/kotlin/androidx/room3/verifier/DatabaseVerifier.kt)).
A Sharp generator can do exactly that: it runs as a program while compiling, and SQLite (std.data#sqlite) works
inside it (tried 2026-12-09: `no such column: nope` came back as a compile message).

## What is already there

| Piece | State |
|---|---|
| `std.data#sqlite` (open, prepare, bind, rows, transactions) | exists (stdlib/std/data/sql/sqlite.sharp) |
| Generators (std.generate) with annotations, functions and CLASSES as annotation values | done 2026-12-09 |
| `@data` (std.data_class) for entities that compare by their fields | done |
| `flow<t>` for observable queries | to build (on channels) |

## The shape

```
import ( std.keystone )

@entity
class user {
    @primary_key(auto: true) id : _int64 = 0;
    name : string = "";
    @column(name: "email_address") @index(unique: true) email : string? = null;
    @ignore session : string = "";
}

@entity
class post {
    @primary_key(auto: true) id : _int64 = 0;
    @foreign_key(parent: user, on_delete: cascade) @index owner_id : _int64 = 0;
    title : string = "";
    posted : date = date.of(2026, 1, 1);          // a date: a converter turns it into text
}

@dao
class user_dao {
    @insert(on_conflict: replace) def add(person: user) : _int64;
    @insert def add_all(people: list<user>) : list<_int64>;
    @update def change(person: user) : _int64;
    @delete def remove(person: user);
    @upsert def save(person: user) : _int64;

    @query("select * from user where id = :id")
    def find(id: _int64) : user?;

    @query("select * from user where name like :pattern order by name")
    def named(pattern: string) : list<user>;

    @query("select * from user where id in (:ids)")
    def by_ids(ids: list<_int64>) : list<user>;

    @query("select count(*) from user") def how_many() : _int64;
    @query("select name from user order by name") def names() : list<string>;
    @query("select id, name from user where id = :id") def card(id: _int64) : user_card?;   // some columns
    @query("delete from user where name = :name") def remove_named(name: string) : _int64;  // rows changed

    @query("select * from user order by name")
    def watch_all() : flow<list<user>>;                         // emits again when `user` changes

    @transaction def move(from: user, to: user) { change(from); change(to); }   // a body: all or none
}

@keystone(version: 3, entities: { user, post }, auto_migrate: true)
class app_data {
    def users() : user_dao;
    def posts() : post_dao;
}

data := app_data.open("app.db");           // written for you; app_data.memory() for tests
ana := new user(); ana.name = "Ana";
ana.id = data.users().add(ana);
adults := data.users().named("A%");
data.close();
```

## Annotations

| Annotation | On | Meaning |
|---|---|---|
| `@entity(table: "name")` | class | a table; default name is the class's name; primary_keys: { "a", "b" } for a composite key |
| `@primary_key(auto: bool)` | field | the key; `auto` lets SQLite choose it |
| `@column(name, default, collate)` | field | column name, SQL default (`"0"`, `"'x'"`, `"current_timestamp"`), collation |
| `@index(unique, group)` | field | an index; fields with the same `group` form one composite index (annotations cannot repeat, so groups name them) |
| `@foreign_key(parent, column, on_delete, on_update)` | field | a reference to another entity (a class value: checked, renamable); actions: no_action, restrict, set_null, set_default, cascade |
| `@ignore` | field | not stored |
| `@embedded(prefix)` | field | the fields of another class become columns of this table |
| `@dao` | class / interface | the data access object; `<name>_impl` is written |
| `@insert(on_conflict)` | function | replace, ignore, abort, fail, rollback; parameter an entity or list of them; gives nothing, the row id, or the list of ids |
| `@update`, `@delete` | function | by primary key; may give the number of rows |
| `@upsert` | function | insert, or update when the key is there |
| `@query("sql")` | function | named parameters `:name`; `in (:list)` expands; checked while compiling |
| `@transaction` | function | the body runs in a transaction |
| `@raw_query` | function | a `raw_query` built at run time; not checked |
| `@relation(parent, child, via...)` | field | related entities loaded with the parent (one-to-one, one-to-many, many-to-many) |
| `@keystone(version, entities, auto_migrate, ...)` | class | the database |
| `@migrate(from, to)` | function of the database | a hand-written migration step |
| `@converters`, `@converter` | class / function | how a type that SQLite has no column for is stored |

## Compile-time checks (the point of the module)

For every `@keystone` database the generator

1. builds an **in-memory SQLite database** from the entities (tables, indices, foreign keys, defaults);
2. **prepares every `@query` against it**. A mistake is an error at the function, with SQLite's own words
   and the query:
   `error: in app.sharp:14 (user_dao.named): no such column: nmae   in: select * from user where nmae like :pattern`;
3. maps every `:name` to a function parameter (an unknown one, an unused parameter and a `?` are errors: queries
   take named parameters only);
4. compares the **columns the query returns** with what the function gives back: a scalar result needs
   exactly one column; a class result needs a column for each of its fields that has no default (error), and
   columns it does not use are a warning (`@suppress` silences it);
5. checks the entities themselves (a key, known parents of foreign keys, convertible field types, index
   fields that exist) and that the entities a DAO touches are in the database's list;
6. finds **which tables each query reads and writes** (SQLite's `EXPLAIN`: root pages mapped to table names),
   for observable queries;
7. writes the **schema as JSON** (`schemas/<database>/<version>.json`, to be committed) and compares it with
   the last version's file: *the schema changed but the version did not* is an error naming what differs.

Without a SQLite library on the build machine the checks are skipped with a warning, as Room does.
`@skip_query_check` on a function turns the checks of that one query off.

## What is written

For `@entity`/`@dao`/`@keystone` the generator writes classes: `user_dao_impl` (each function becomes
statements with the SQL known at compile time, row mappers that read by column NAME and then by position,
bindings by the type), `app_data_impl` (the connection, the DAOs, open/close/transaction, migration and the
schema check), and static functions `open(path)`, `memory()` and `builder(path)` on the database class.
A result class is made with its constructor without parameters and its fields set (as `@json` does).

## Types

| Field | Column |
|---|---|
| `_int8`..`_int64`, `_uint8`..`_uint64`, the number classes | INTEGER |
| `decimal` | REAL |
| `bool` | INTEGER 0 / 1 |
| `string` | TEXT |
| `_int8[]` | BLOB |
| an enum | TEXT, by the name of its value |
| `std.time` dates and times | TEXT (ISO), by a built-in converter |
| anything else | `@converter` functions, listed in `@keystone(converters: { ... })` |
| `T?` | the column may be NULL; otherwise NOT NULL |

## Relations

```
class user_with_posts {
    @embedded owner : user = new user();
    @relation(parent: "id", child: "owner_id") posts : list<post> = new list<post>();
}

@dao class user_dao {
    @transaction @query("select * from user")
    def with_posts() : list<user_with_posts>;
}
```

The parent query runs, then the children are fetched once for all parents (`where owner_id in (...)`), inside one
transaction. One-to-one is the same with a single object; many-to-many names the link entity
(`via: song_in_playlist, via_parent: "playlist_id", via_child: "song_id"`). Every query written is checked.

## Observable queries

`flow<t>` is a new standard library type (std.io.coroutines, on channels): `collect { value -> ... }`, `first()`,
`take(n)`, `map`, `filter`. A DAO function that returns `flow<list<user>>` emits the result at once and again
whenever a write through the same database touches a table the query reads (known from the checks above).
Writes made by another program or connection are not seen.

## Migrations

* `@keystone(version: n)` plus a table `keystone_master` (the schema's identity hash) and SQLite's `user_version`.
* Opening: same version and same hash - go on; **a different hash at the same version is an error** (changed
  entities without a version bump); a lower version - the migration path is walked; a higher one - an error.
* **Hand-written steps:** `@migrate(from: 1, to: 2) def add_email(db: migration) { db.run("alter table ..."); }`
  in the database class. Steps are chained; a gap is an error naming it.
* **`auto_migrate: true`:** where there is no hand-written step, the difference between the database as it is
  and the schema the entities say is applied when it is **safe**: a new table, a new column that is nullable or
  has a default, a new index, a renamed table or column (`@entity(renamed_from: "old")`,
  `@column(renamed_from: "old")`). What is not safe - a column that becomes NOT NULL without a default, a changed
  type, a removed column or table - needs a hand-written step, or `fallback: destructive` (rebuild, data lost).
  Removed columns and tables are *kept* by default (nothing is dropped behind your back) unless
  `drop_removed: true`.
* A test helper checks the whole chain: `keystone_testing.verify(app_data, from: 1)` creates the old schema from
  its JSON, fills it, walks the migrations and compares the result with the current schema.

## Testing (a requirement, 2026-12-09)

Three layers, from cheapest to most real, all in the style of the standard library's other stand-ins
(`test_files()`, `test_network()`: std.testing/system_stand_ins.sharp - a `provide<...>()` of an in-memory
version of what the program reaches outside itself, which ends with the test).

**1. No database at all: a mock DAO.** A DAO is an abstract class, so `mock<user_dao>()` already works (class
mocks, mock blocks): code that takes a `user_dao` is tested without SQLite.

**2. An in-memory database, written by hand.** `app_data.memory()` is a real database in memory, schema made
and migrated as for a file, gone when closed.

**3. `test_keystone()`: the program's own code unchanged.** Code under test calls `app_data.open("app.db")`
as it always does. `open` goes through an injected `keystone_engine` (as files go through `file_system`, web
requests through `http_engine`); the real engine opens SQLite files, and `test_keystone()` provides an engine
of in-memory databases for the length of the test:

```
test "a signed-up user is in the database" {
    store := test_keystone();                       // every database `open` makes lives in memory

    signup := new signup_service();                 // the program's own code: opens app_data.open("app.db")
    signup.register("Ana", "ana@example.com");

    data := store.database<app_data>("app.db");     // the very database the code opened
    expect(data.users().how_many()).should_be(1);
    expect(data.users().find_by_email("ana@example.com")!!.name).should_be("Ana");
}
```

* A path is a name: opening `"app.db"` twice in one test gives the same data, as a disk would; another path is
  another database. Nothing is read from or left on the disk.
* `store.database<app_data>("app.db")` hands the open database to the test (to fill it before the code runs,
  or to look at it after).
* `store.sql("app.db", "select ...")` asks the raw database; `store.tables("app.db")`; `store.dump("app.db")` for a
  failing test's message.
* **Queries made:** `store.queries("app.db")` lists every statement run with its values, so a test can say "no
  N+1": `expect(store.queries("app.db").size()).should_be(2)`; `store.forget_queries()`.
* **Failures on demand:** `store.fail_writes("app.db", "database or disk is full")`, `store.lock("app.db")` (busy),
  `store.corrupt("app.db")` - does the code survive them? They are `sql_exception`s with SQLite's own messages.
* **Starting from an old version:** `store.start_at<app_data>("app.db", 1, { old -> old.run("insert ...") })` makes the
  database as it was at version 1 (its exported schema), fills it, and the code's `open` then migrates it: the
  migrations are tested through the program's own start-up.
* **The whole chain:** `keystone_testing.verify_migrations<app_data>()` builds every exported version, fills it with
  generated rows, migrates it step by step and compares each result with the schema the entities say.
* The suite-wide default: written in `before_each`, `test_keystone()` holds for every test of the group.
* Observable queries (`flow`) deliver on the test's own dispatcher, so a test can `await` a change
  deterministically (std.testing's `test_dispatcher`): no sleeping.

A stand-in only works inside a test (as the others); outside, `test_keystone()` is refused.

## Phases

1. **Runtime core.** SQLite additions (statement metadata, bind by name, column declared types), the database
   base class, transactions, row reading, type mapping, converters. Tests on `sqlite.memory()`.
2. **Entities and schema.** `@entity`, `@primary_key`, `@column`, `@index`, `@foreign_key`, `@embedded`,
   `@ignore`; table SQL; the schema JSON; the in-memory check database; change detection.
3. **DAOs.** `@insert`, `@update`, `@delete`, `@upsert`, `@query`, `@transaction`, `@raw_query`; every query
   prepared at compile time; result mapping and its errors.
4. **The database.** `@keystone`, `open` / `memory` / `builder` (through the injected `keystone_engine`), version
   and hash, hand-written and automatic migrations; **the testing stand-ins** (`test_keystone()` and its helpers,
   `verify_migrations`) are built here with the engine, not afterwards.
5. **Relations.** `@relation`, one-to-one, one-to-many, many-to-many, nested.
6. **`flow<t>` and observable queries.**
7. **Converters, async variants (`@async` as in `@api`), documentation, the showcase project** in the playground
   (every feature, migrated through three versions), tests (suite and generator-error tests), the editor
   (completion of parameter names and table/column names in `@query` text is a later idea).

Left out on purpose: Android's Context, LiveData, Paging, `createFromAsset`, multi-process invalidation.

## Decisions (2026-12-09)

1. `auto_migrate`: removed columns and tables are KEPT; `drop_removed: true` removes them.
2. Table and column names are the class's and field's names as written.
3. Composite indexes: fields with the same `@index(group: "...")` form one index.
4. File databases open in WAL mode by default (`wal: false` on `@keystone` turns it off); in-memory ones are unaffected.
5. Long queries: a backtick text block as the annotation value (to be checked while building).
