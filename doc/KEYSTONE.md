# Keystone

A Room-style database layer for Sharp: `import std.keystone`. You describe your data with plain classes and
annotations - **entities** (tables), **DAOs** (the queries), one **database** class - and the compiler writes the SQL
plumbing and **checks every query against the tables while your program is compiled**. A column that is not there, a
parameter that is missing, a result that does not fit the function: errors of the build, in SQLite's own words, not
surprises at run time.

The name: a keystone is the stone that locks an arch together. The database class is the one declaration that locks
every entity and DAO into place. The model is Android's Room (entities, DAOs, queries checked while compiling,
migrations); the design and what was learned from Room's source are in `doc/ideas/keystone.md` and
`doc/ideas/keystone_room_source_notes.md`.

It runs on SQLite (`std.data#sqlite`: `libsqlite3` on Linux, `winsqlite3.dll` on Windows). Without the library on the
build machine the checks are skipped with a warning and the program is written as it is.

```
import ( std.keystone )

@entity
class user {
    @primary_key(auto: true) id : _int64 = 0;
    name : string = "";
    @index(unique: true) email : string? = null;
    age : _int32 = 0;
}

@dao
class user_dao {
    @insert def add(person: user) : _int64;                                  // the id SQLite gave it
    @update def change(person: user) : _int64;                               // rows changed
    @delete def remove(person: user) : _int64;
    @query("select * from user where id = :id") def find(id: _int64) : user?;
    @query("select * from user where name like :pattern order by name") def named(pattern: string) : list<user>;
    @query("select * from user where id in (:ids)") def by_ids(ids: list<_int64>) : list<user>;
    @query("select count(*) from user") def how_many() : _int64;
    @query("select * from user order by name") def everyone() : flow<list<user>>;
}

@keystone(version: 1, entities: { user }, daos: { user_dao })
class app_data base keystone_database {
    def users() : user_dao;
}

data := app_data.open("app.db");          // made when it is not there, migrated when it is older
ana := new user();
ana.name = "Ana";
ana.id = data.users().add(ana);
adults := data.users().named("A%");
data.close();
```

## Entities

`@entity` on a class makes a table (named after the class; `@entity(table: "people")` to say otherwise). Each public
field is a column. The class is made with `new` and its fields are set, so it needs a constructor without
parameters (or none).

| annotation | on | meaning |
|---|---|---|
| `@primary_key(auto: bool, place: n)` | field | the key. `auto: true` lets SQLite choose (a single `_int64` key; a key of 0 is "not given yet"). A key of several fields: `place: 1`, `place: 2` ... |
| `@column(name, default_value, collate, renamed_from)` | field | the column's name, what SQLite fills in when the column is left out (`"0"`, `"'none'"`, `"CURRENT_TIMESTAMP"`: SQL as written), its collation, its old name |
| `@index(unique, group, name)` | field | an index. Fields that share a `group` make ONE index over all of them (a composite index); a field alone makes its own |
| `@foreign_key(parent: user, column, group, on_delete, on_update)` | field | the column refers to another entity (its key unless `column:` says another). Actions: `foreign_action.no_action / restrict / set_null / set_default / cascade` |
| `@ignore` | field | not stored |
| `@embedded(of: address, prefix: "home_")` | field | the fields of the class the field holds are columns of this table (`of:` repeats the field's class). The class is made with `new`. Keys, indices and foreign keys inside it are not carried over |

What a field can be, and what SQLite stores:

| field | column |
|---|---|
| `_int8` ... `_int64`, `_uint8` ... `_uint64` | INTEGER (exact to the last digit) |
| `decimal` | REAL |
| `bool` | INTEGER 0 / 1 |
| `string` | TEXT |
| `_int8[]` | BLOB |
| an enum | TEXT, by the name of its value (`role.admin` is `admin`) |
| `date`, `date_time`, `instant` of `std.time` | TEXT (ISO) |
| `T?` | the column may be NULL; every other column is NOT NULL |
| any other type | a converter (below) |

Checked while compiling, in Room's words: a missing primary key, a nullable key (but a single `_int64` key may be),
`auto` on a key that is not a whole number or has several fields, two columns of one name, an index over a column that
is not there, a foreign key to an entity that is not in the database or to columns that are not unique, a field no
column can hold. A foreign key whose column has no index is a warning.

## DAOs

`@dao` on a class whose functions have no body: Keystone writes them. (Sharp has no `abstract` keyword: a class with
bodiless functions is abstract.) Each function has exactly one of:

| annotation | the function |
|---|---|
| `@insert(on_conflict: conflict.replace)` | takes an entity or a list of them; gives nothing, the id (`_int64`), or the ids (`list<_int64>`). Conflicts: `abort` (default), `replace`, `ignore`, `fail`, `rollback` |
| `@update` | by primary key; gives nothing or the number of rows changed |
| `@delete` | by primary key; gives nothing or the number of rows deleted |
| `@upsert` | updates the row of the key, or inserts; gives the id of an inserted row, `-1` for an updated one |
| `@query("sql")` | the SQL, with `:name` for each parameter |
| `@raw_query` | takes one `raw_sql`: SQL made when it is called (`new raw_sql("select ... where age > ?").with(18)`); nothing about it is checked |

A list given to an `@insert` / `@update` / `@delete` runs as one transaction. `@transaction` goes with a `@query` (the
function then runs as one). A function you write yourself - with a body - can ask for the database to run several
as one: give the class `base keystone_dao`, and call `database().transaction { ... }`.

### Queries

* Values go in with `:name`; each is a parameter of the function of that name. `?` is refused. A name used twice binds
  twice. A parameter that is a list expands for `in (:ids)` (an empty list is `in ()`: no row).
* A parameter is a type a column holds (or a converted one), or a list of them.
* **What a function gives**: one value (`_int64`, `string`, a converted type ...; `?` for "maybe no row"), a list of
  values, an entity or a class from `@dao(results: { ... })` (a column fills the field of its name), `?` of that,
  a list of them. A non-null result with no row throws `keystone_exception: The query result was empty, but expected a
  single row ...`.
* **A class for some of the columns**: `@dao(results: { user_card })` and `class user_card { id : _int64 = 0; name : string = ""; }`.
  The query's columns are matched with the fields by name; columns the class does not use are a warning.
* For an `insert` query the function may give the new id, for `update` / `delete` the rows changed.

### Checked while the program is compiled

The way Room does it: an in-memory SQLite database is made from the entities, and each query is prepared there.

```
error: `broken_column`: There is a problem with the query of `broken_column`: no such column: nope
    in: select nope from person
error: `two_columns` gives a list of values, so its query returns one column: it returns 2 (id, name)
error: `unused_parameter`: unused parameter `extra`: it is not in the query as `:extra`
error: `missing_parameter`: each bind variable in the query must have a matching function parameter. Cannot find function parameters for :id.
```

Also: more than one statement in a `@query`, a `@insert` that is not given an entity, a result no column of the query
fits, a `flow` of a query that reads no table, one DAO given out by two functions of a database.

## The database

```
@keystone(version: 3, entities: { user, post }, daos: { user_dao, post_dao },
          auto_migrate: true, wal: true, schema_dir: "schemas")
class app_data base keystone_database {
    def users() : user_dao;                 // a function with no parameters that gives a DAO has no body: written for you
    def posts() : post_dao;
}
```

| parameter | |
|---|---|
| `version` | 1, 2 ... what the tables look like; raised whenever the entities change |
| `entities`, `daos` | the classes (`class_info`: written as plain names) |
| `converters` | classes with `@converter` functions |
| `auto_migrate` | migrate by itself what loses nothing, where no `@migrate` step covers it |
| `drop_removed` | with `auto_migrate`: also remove the columns and tables the entities no longer have (they are kept otherwise) |
| `destructive` | when there is no way to migrate: start again from empty tables - the data is lost |
| `wal` | write-ahead mode for files (on) |
| `schema_dir` | the schema as JSON for each version, kept with the program (`schemas/<database>/<version>.json`; `""` for none) |

`app_data.open(path)` opens (made when it is not there); `app_data.memory()` is a database in memory, gone when it is
closed. `data.transaction { ... }` is all or nothing; `data.close()` is safe twice. `data.connection()` is the SQLite
connection, to ask anything.

### What a file says about itself

SQLite's `user_version` is the schema's version, and the table `keystone_master` holds one row, the identity of the
schema (a hash of a canonical description of the tables: not of the SQL text). Opening:

* new file: made from the entities;
* same version, same identity: used as it is;
* same version, **other identity**: an error - the entities changed and the version did not;
* older version: migrated (below), then the real schema is compared with the entities;
* newer version: an error (a program older than its file), or - `destructive` - a new start.

### Migrations

```
@keystone(version: 3, entities: { user }, daos: { }, auto_migrate: true)
class app_data base keystone_database {
    @migrate(from: 1, to: 2)
    static def add_email(db: migration) {
        db.run("alter table user add column email TEXT");
    }
}
```

* A step is a static function of the database class that takes a `migration` (`run(sql)`, `sql(sql).with(v).run()`).
  The shortest chain of steps from the file's version is taken; each runs in a transaction with foreign keys off, and
  a foreign key check at the end. A step that throws leaves the file as it was.
* With `auto_migrate: true`, what no step covers is made by Keystone, **in the ways that lose nothing**: new tables,
  new columns that are nullable or have a default, renamed columns and tables (`@column(renamed_from: "old")`,
  `@entity(renamed_from: "old")`), a column made nullable or given another default (the table is rebuilt, the rows
  copied), indices and foreign keys. A column that becomes NOT NULL, another type, another key, a new NOT NULL column
  without a default: an error that says what to write as a step.
* A column or table the entities no longer have is **kept**, unless `drop_removed: true` - and a kept column that is
  NOT NULL without a default would stop every insert, so that is an error too.
* No step and no `auto_migrate`: `a migration from version 1 to version 3 was required but not found: write
  @migrate(from: 1, to: 3), or use auto_migrate: true`.

## Observable queries

```
@query("select * from user order by name") def everyone() : flow<list<user>>;

watching := data.users().everyone().watch { people -> show(people); };
...
watching.stop();
```

`watch` runs the block at once and again after every committed write to a table the query reads (found while
compiling, from SQLite's plan). In a transaction it waits for the commit and runs once; a rollback runs nothing. The
block runs on the thread that wrote, before the write returns - so a test can look at the result on the next line.
A write through any handle on the same file in this program wakes the watches of the others; a write by another program is not seen. `first()` is the answer now.

A `@raw_query` may give a `flow` too. The SQL is not known while compiling, so the tables it reads are found when the
function is called - from SQLite's plan of the text - or named by you with `reading`, which wins (use it for a view, which
hides its table):

```
@raw_query def search(asked: raw_sql) : flow<list<user>>;

data.users().search(new raw_sql("select * from user where age > ?").with(18)).watch { adults -> show(adults); };
data.users().search(new raw_sql("select * from adult_view").reading("user")).watch { ... };
```

A raw flow over SQL that reads no table is a `keystone_exception` when the flow is made.

## Without waiting

`database.background<t>({ ... })` runs the block on another thread (`dispatchers.io()`) and gives a `deferred<t>`;
`await()` gives the answer, or throws what went wrong. `background_job { }` is the same for a block that gives nothing
(a `job`: `join()`). `background_transaction<t>({ })` makes everything the block does one transaction. `flow.background()`
asks a flow for its answer now, on another thread.

```
people := data.background<list<user> >({ -> (list<user>) return data.users().everyone(); });
...
show(people.await());

data.background_job({ -> data.users().add(ana); }).join();
```

The block takes the database's turn (a lock): background blocks, and transactions, do not interleave. A plain DAO call from
another thread outside any `background` is not guarded: it shares the connection and so a transaction another thread has
open. `t` is an object type, as for any `deferred` - a class, a list, a string, not a bare number.

## Relations

A class that rows are made into (`@dao(results: ...)`) can have fields filled with rows of other tables, in one more
query for all the parents (500 keys at a time, inside one transaction):

```
class author_with_books {
    id : _int64 = 0;
    name : string = "";
    @relation(entity: book, parent_column: "id", child_column: "author_id") books : list<book> = new list<book>();
}

class book_with_tags {
    id : _int64 = 0;
    title : string = "";
    @relation_via(entity: tag, parent_column: "id", link: book_tag, link_parent: "book_id", link_child: "tag_id", child_column: "id")
    tags : list<tag> = new list<tag>();
}
```

A `list<book>` is one to many; a `writer : author?` is one to one. `@relation_via` goes through a table of links
(many to many). The columns are checked while compiling.

## Types no column holds: converters

```
class money_converter {
    @converter static def to_cents(value: money) : _int64 { return value.cents; }
    @converter static def from_cents(value: _int64) : money { return new money(value); }
}

@keystone(version: 1, entities: { invoice }, daos: { invoice_dao }, converters: { money_converter })
```

A field `total : money` is stored as a whole number. A `money` can be a parameter of a query (or a list of them), a
result, a field. Both directions are needed.

## Testing

Three layers, from cheapest to most real.

**1. No database at all: `mock<user_dao>()`.** A DAO is a class with bodiless functions, so class mocks already work.

**2. A database in memory, made by hand: `app_data.memory()`.**

**3. `test_keystone()` (std.testing): the program's own code runs unchanged.** The code under test calls
`app_data.open("app.db")` as it always does; for the length of the test every open is a SQLite database in memory.

```
test "a signed-up user is in the database" {
    store := test_keystone();

    signup := new signup_service();                    // the program's own code
    signup.register("Ana", "ana@example.com");

    data := store.database<app_data>("app.db");        // the very database the code opened (open again, when it closed it)
    expect(data.users().how_many()).should_be(1);
    expect(store.queries("app.db").size()).should_be(3);   // no more statements than it needed
}
```

| | |
|---|---|
| a path is a name | opening `"app.db"` twice gives the same data, as a disk would; another path is another database; nothing is left on the disk |
| `store.queries(path)` | every statement run since the program opened the database, with its values: ``insert into `note` (`id`, `text`) values (?, ?)  [null, 'hello']``; `forget_queries(path)` |
| `store.fail_writes(path, "database or disk is full")` | writes fail with that message until `heal(path)` - does the program survive a full disk? |
| `store.busy(path)`, `store.corrupt(path)` | everything fails: a locked file, a damaged one |
| `store.start_at(path, 1)` | a file as version 1 of the program made it, for the program's own `open` to migrate: make its tables with the connection that comes back |
| `store.connection(path)`, `store.sql(path, text)`, `store.tables(path)` | ask SQLite anything |

The stand-in is `replaceable<keystone_engine>` (like `http_engine` and `file_system`): the edges of the program are
replaceable, the logic in the middle is not.

## Left out on purpose

Android's `Context`, LiveData and Paging, `createFromAsset`, multi-process invalidation, views (`@DatabaseView`), FTS
tables, `WITHOUT ROWID`. A `flow` is a callback you `watch`, not a coroutine channel (yet). The async helpers are on the
database (`background`), not one extra `_async` function written per DAO function. The checks of an
`@embedded` class's own keys and indices are a warning, not carried over. `@transaction` on a function that has a
body cannot be done (only functions without a body can be overridden): `database().transaction { }`.

## Where it is

`stdlib/std/keystone/` - `annotations.sharp` (the annotations, documented), `keystone_generator.sharp` (the
compiler's side), `entities.sharp`, `dao_reader.sharp`, `dao_checks.sharp`, `dao_writer.sharp`, `mapping_writer.sharp`
(what it writes); `shapes.sharp`, `opening.sharp`, `schema_checks.sharp`, `database.sharp`, `flow.sharp`,
`engine.sharp`, `mock_keystone_engine.sharp` (what runs). Tests: `tests/suite/library/keystone/`,
`compiler/tests/backend/fail/keystone_rules.sharp`.
