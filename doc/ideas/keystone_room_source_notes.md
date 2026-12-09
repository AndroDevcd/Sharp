# Room source notes for Keystone

Source read: github.com/androidx/androidx, branch `androidx-main`, folder `room3/` (Room 3, Kotlin multiplatform).
Files were downloaded raw and read in full unless marked "not read". All paths below are relative to
`room3/room3-compiler/src/main/kotlin/androidx/room3/` unless they start with `room3-runtime`, `room3-migration` or `room3-common`.
Wording in quotes is copied from `processor/ProcessorErrors.kt` (long messages are shortened with "..."). Anything marked
**[uncertain]** I did not verify in the source. The old `room/room-compiler` path no longer exists (404); Room 3 is the live copy.

Not read: the ANTLR SQLite grammar itself (the compiler uses generated `SQLiteLexer` / `SQLiteParser`; the `.g4` file is not in
`room3-external-antlr`, which only holds a build file), FTS processors in detail, Guava / RxJava / Paging adapters, `@RawQuery` internals,
`RewriteQueriesToDropUnusedColumns` implementation.

---

## 1. Validation checks and message wording

### 1.1 Where each check lives

| Area | File |
|---|---|
| All message text | `processor/ProcessorErrors.kt` (about 1300 lines; messages are `const val` or small functions) |
| Entity | `processor/EntityProcessor.kt`, `TableEntityProcessor.kt`, `PropertyProcessor.kt`, `DataClassProcessor.kt` |
| DAO | `processor/DaoProcessor.kt`, `InsertFunctionProcessor.kt`, `UpdateFunctionProcessor.kt`, `DeleteFunctionProcessor.kt`, `UpsertFunctionProcessor.kt`, `ShortcutFunctionProcessor.kt`, `TransactionFunctionProcessor.kt`, `QueryFunctionProcessor.kt`, `QueryParameterProcessor.kt` |
| Database | `processor/DatabaseProcessor.kt`, `DatabaseViewProcessor.kt`, `AutoMigrationProcessor.kt` |
| Query parser errors | `parser/ParserErrors.kt` |
| Query verifier errors | `verifier/DatabaseVerificationErrors.kt` |

Design point worth copying: all checks go through `context.checker.check(condition, element, message)` or `context.logger.e/w(...)`.
Errors do not stop the run; the processor keeps going so the user sees many errors per build. Every warning has a public key
(`vo/Warning.kt`, e.g. `ROOM_QUERY_MISMATCH`) so it can be suppressed one by one.

### 1.2 Entity checks (errors unless said)

* No primary key: "An entity must have at least 1 property annotated with @PrimaryKey".
* Several keys declared in one class: "You cannot have multiple primary keys defined in an @Entity. If you want to declare a composite primary key, you should use @Entity.primaryKeys and not use @PrimaryKey. Defined primary keys: ...".
* Key column not in entity: "$column referenced in the primary key does not exist in the @Entity. Available column names: ...".
* Nullable key: "Primary keys cannot be nullable yet "$property" is nullable. SQLite considers this a bug and Room does not allow it. ..." Rule from the code: a key that is not auto generated and is not a single INTEGER column must be non-null; a single INTEGER key may be nullable (SQLite makes the id). Auto-generate: the column gets NOT NULL in SQL even if the property type is nullable.
* Auto generate on non-integer: "If a primary key is annotated with 'autoGenerate', its type must be Int or Long".
* `WITHOUT ROWID` plus autoincrement: "An entity with WITHOUT ROWID cannot use AUTOINCREMENT on their primary key."
* Embedded key with several properties and autoGenerate: "When the @PrimaryKey annotation is used on a property annotated with @Embedded, the embedded class should only have a single property representing the primary key."
* Embedded primary key silently dropped when merged (warning): "Primary key constraint on $property is ignored when being merged into $entity".
* Table name empty: "Entity table name cannot be blank. ..."; starts with `sqlite_`: "Entity table name cannot start with 'sqlite_'."; backtick or double quote in a table name: "Invalid table name. Room does not allow using ` or \" in table names". Same for column names ("Column name cannot be blank. ...", "Invalid column name. Room does not allow using ` or \" in column names"). The check is `SqlParser.isValidIdentifier` = not blank and no backtick / double quote.
* Same column name twice (also through embedded): "Multiple properties have the same columnName: $name. Property names: ...".
* Default value NULL on non-null property: "Use of NULL as the default value of a non-null property".
* Relations inside an entity: "Entities cannot have relations."
* Index: "List of columns in an index cannot be empty"; "$column referenced in the index does not exist in the Entity. Available column names:..."; orders size: "The number of entries in @Index.orders should be equal to the amount of columns defined in the @Index value."; same index name twice in an entity: "There are multiple indices with name $name. This can happen if you've declared the same index multiple times or different indices have the same name. ..."; same name in two entities of the database: "There are multiple indices with name $name. You should rename N of these to avoid the conflict: ...".
* Index lost by embedding or inheritance (warnings, four variants, `ROOM_EMBEDDED_INDEX_IS_DROPPED` etc.): "The index will be dropped when being merged into $grandParent($path). You must re-declare it in ...".
* Foreign key, entity level: "Classes referenced in Foreign Key annotations must be @Entity classes. $class is not an entity."; "Cannot find parent entity class."; "Invalid foreign key action. It must be one of the constants defined in @ForeignKey.Action"; "Must specify at least 1 column name for the child" / "... for the parent"; "Number of child columns in foreign key must match number of parent columns. Child reference has ... and parent reference has ..."; "The column $c referenced in the foreign key does not exist in the Entity. Available column names: ...".
* Foreign key, database level (needs all entities, so it is in `DatabaseProcessor.validateForeignKeys`): "$parentTable table referenced in the foreign keys of $child does not exist in the database. Maybe you forgot to add the referenced entity in the entities list of the @Database annotation?"; "The column $c does not exist in $parent. Available columns are: ..."; parent columns must be unique: "$child has a foreign key (..) that references $parent (..) but $parent does not have a unique index on those columns nor the columns are its primary key. SQLite requires having a unique constraint on referenced parent columns so you must add a unique index to $parent ...". "Unique" = columns equal the primary key set or equal the column set of a unique index (`Entity.isUnique`).
* Missing index on child columns of a foreign key (warning `ROOM_MISSING_FOREIGN_KEY_CHILD_INDEX`): "$col column references a foreign key but it is not part of an index. This may trigger full table scans whenever parent table is modified so you are highly advised to create an index that covers this column." A column is "covered" when it is the leading prefix of the primary key or of some index (`checkIndicesForForeignKeys`: the column list must be a prefix of the index's column list).
* Duplicate table or view name in one database: "The name '$name' is used by multiple entities or views: ...".
* Constructor problems (Kotlin data classes): "Entities and data classes must have a usable public constructor. ..."; ambiguity messages; getter / setter ambiguity "Ambiguous getter for X. All of the following match: ... You can @Ignore the ones that you don't want to match."
* Recursion: "Recursive referencing through @Embedded or @Relation detected: %s".
* Types: "Cannot figure out how to save this property into database. Consider also adding a @ColumnTypeConverter for the property type." (also "...bind this property into a statement." / "...read this property from a statement.").
* Views: name rules like tables; "Query for @DatabaseView must be a SELECT statement."; "Query for @DatabaseView cannot take any arguments."; "Circular reference detected among views: ...". Views are verified against the in-memory database like queries.
* FTS entities: a whole family (no indices, no foreign keys, key named `rowid` with INTEGER affinity, `languageid` must be INTEGER, `notIndexed` columns must exist, external content entity must exist and be in the same database, "An FTS entity cannot be create WITHOUT ROWID."). Names only; details not read.

### 1.3 DAO checks

* DAO type: "DAO declaration must be an abstract class or an interface"; "DAO declaration must be annotated with @Dao".
* Each abstract function needs exactly one operation annotation: "An abstract DAO function must be annotated with one and only one of the following annotations: ...".
* Shortcut functions need a parameter: "Function annotated with @Insert but does not have any parameters to insert." (and `@Upsert`: "...to insert or update.", `@Delete`: "...to delete.", `@Update`: "...to update.").
* Parameter must be an entity or collection / array of one: "Type of the parameter must be a class annotated with @Entity or a collection / array of it." Nullable parameter: "Functions annotated with [@Insert, @Upsert, @Update, @Delete] shouldn't declare nullable parameters ($param)."
* Entity must be in the database: "$dao is part of $database but this entity is not in the database. Maybe you forgot to add $entity to the entities section of the @Database?" (checked in `DatabaseProcessor` once DAOs are known).
* Insert / upsert return shape (four messages): "Insert function accepts multiple parameters but the return type is a single element. Try using a multiple element return type." and the reverse "Insert function accepts a single parameter but the return type is a collection of elements. Try using a single element return type." Same text for Upsert. Allowed insert returns (from the query-insert message): void / Unit or Long (the rowid). Update / delete: "Not sure how to handle update function's return type. Currently the supported return types are void / Unit or Int."
* Conflict strategy: "On conflict value must be one of @OnConflictStrategy values." Insert accepts NONE..IGNORE range (upsert has no strategy).
* Partial entities (a parameter class that is not the entity, `entity = X::class` given): each property must match a column ("Cannot find a column in the entity $e that matches with this partial entity property. If you don't wish to use the property then you can annotate it with @Ignore."); no relations; at least one column ("The partial entity $p does not have any columns that can be used to perform the query."); for insert / upsert the key columns must be present unless the single key is auto generated ("The partial entity $p is missing the primary key properties (..) needed to perform an INSERT. If your single primary key is auto generated then the properties are optional."); for insert all NOT NULL columns without default must be present ("The partial entity $p is missing required columns (..) needed to perform an INSERT. These are NOT NULL columns without default values.").
* Same DAO returned by two database functions: "The following functions: [..] return the same DAO class ($dao). A database can use a DAO only once so you should remove N of these conflicting DAO functions. ..."
* DAO constructor: "$dao needs to have either an empty constructor or a constructor that takes $db as its only parameter."
* `@Transaction`: "Function annotated with @Transaction must not be private, final, or abstract. It can be abstract only if the function is also annotated with @Query."; must not return a deferred (async) type, with a long explanation about thread-confined transactions and deadlock.
* Suspend plus deferred return type: "DAO functions that have a suspend modifier must not return a deferred / async type ($type). Most probably this is an error. ..."
* Nullable collection return: "The nullable 'List' (..) return type in a DAO function is meaningless because Room will instead return an empty 'List' if no rows are returned from the query." (warning `ROOM_UNNECESSARY_NULLABILITY_IN_DAO_RETURN_TYPE`). Nullable type argument: "... with the nullable type argument is meaningless because for now Room will never put a null value in a result."
* Blocking functions on non-Android targets: only suspend allowed.
* Unbound generics are refused in DAO classes, query, insert, upsert functions.

### 1.4 @Query checks (`QueryFunctionProcessor.kt`, `parser/`)

Order of work in `InternalQueryProcessor.processQuery`:
1. Parse with ANTLR (`SqlParser.parse`). Syntax errors are reported joined by newline. If there are syntax errors, no other parser error is reported ("they might be misleading").
2. Parser-level errors (`ParsedQuery.errors`):
   * "Room does not support ? as bind parameters. You must use named bind arguments (e..g :argName)"
   * "Cannot use variable indices. Use named parameters instead (e.g. WHERE name LIKE :nameArg and lastName LIKE :lastName). Problem: $name at $position" (for `?1`)
   * "Must have exactly 1 query in the value of @Query or @DatabaseView"
   * "$TYPE query type is not supported yet. You can use:SELECT, DELETE, UPDATE, INSERT" (EXPLAIN is parsed but not supported; anything else is UNKNOWN).
3. Verify with the in-memory database unless `@SkipQueryVerification` is on the function: "There is a problem with the query: %s" (with SQLite's text).
4. Return type: cannot resolve -> "Cannot resolve return type for %s"; no adapter -> "Not sure how to convert the query result to this function's return type ($type). ..." For INSERT / UPDATE / DELETE queries (called "prepared" queries) the message says: "INSERT query functions must either return void / Unit or Long (the rowid of the inserted row)." / "UPDATE query functions must either return void / Unit or Int (the number of updated rows)." / "DELETE ... Int (the number of deleted rows)."
5. Parameter mapping (`processQueryFunction`):
   * bind variable without parameter: "Each bind variable in the query must have a matching function parameter. Cannot find function parameters for :a, :b."
   * parameter not in query: "Unused parameter: x" (plural "Unused parameters: x, y"). This is an error.
   * parameter name starting with `_`: "@Query / @Insert function parameters cannot start with underscore ('_')."
   * parameter type not bindable: "Query function parameters should either be a type that can be converted into a database column or a List / Array that contains such type. Consider also adding a @ColumnTypeConverter for the parameter type." (only checked when the parameter is actually used in the SQL).
   * Mapping is by NAME: `query.bindSections.firstOrNull { it.varName == parameter.name }`. A name used twice in the SQL maps to the same parameter, and the generated code binds it at each position.
6. Result columns vs return class (only when the verifier delivered column info and the return type is a class):
   * Each class property is matched with the FIRST unmatched result column of the same name (case sensitive, by `columnName`). A column is "used" once.
   * Error (`dataClassMissingRequiredColumns`): "The columns returned by the query does not have the properties [..] in $class even though they are non-null, primitive or have no default value. Columns returned by the query: [..]". Properties with a constructor default value are not required; nullable properties are not required.
   * Error if no column matched at all: falls to "Not sure how to convert the query result to this function's return type".
   * Warning `ROOM_QUERY_MISMATCH` (`queryPropertyDataClassMismatch`): unused columns ("The query returns some columns [..] which are not used by $class. You can use @ColumnInfo annotation on the properties to specify the mapping. You can also annotate the function with @RewriteQueriesToDropUnusedColumns ...") AND class properties that no column fills ("$class has some properties [..] which are not returned by the query. If they are not supposed to be read from the result, you can mark them with @Ignore annotation."), then "You can suppress this warning by annotating the function with @Suppress(RoomWarnings.QUERY_MISMATCH). Columns returned by the query: ...".
   * Warning `ROOM_AMBIGUOUS_COLUMN_IN_RESULT`: the result has two columns of one name and a class property matches it ("The column '$c' in $class and in the query result is ambiguous because it is a duplicate column in the query result which can lead invalid values. ...").
7. Single-column array: "If a DAO function has a primitive array or an array of String return type, a single column must be returned. ..."; Pair / Triple: "Query returns less than N columns but $type expects at least N."
8. Observable return type (Flow): "Observable query return type (i.e. Flow) can only be used with SELECT queries that directly or indirectly (via @Relation, for example) access at least one table. For @RawQuery, you should specify the list of tables to be observed via the observedEntities annotation value."
9. Relation without `@Transaction` (warning): "The return value includes a data class with a @Relation. It is usually desired to annotate this function with @Transaction to avoid possibility of inconsistent results between the data class and its relations. ..."
10. Single-row result with non-null return type and no row: generated code calls `error("The query result was empty, but expected a single row to return of type ...")` (found in `solver/query/result/SingleItemQueryResultAdapter.kt`; runtime, not compile time).

### 1.5 Relation checks

Messages: "Cannot have empty 'parentColumns' in @Relation."; "Cannot have empty 'entityColumns' in @Relation."; "In @Relation both 'parentColumns' and 'entityColumns' must have the same number of columns."; "Cannot find the child entity columns [..] in $entity. Available columns are: ..." (and parent variant, and junction variants); junction column without index (warning) "The column $c in the junction entity $e is being used to resolve a relationship but it is not covered by any index. This might cause a full table scan ..."; affinity mismatch "The affinity of parent column ($p : INTEGER) does not match the type affinity of the child column ($c : TEXT)." (three variants incl. junction); projection check "$entity does not have the following columns: ...". A relation inside a partial entity or entity is an error.

How a relation is loaded (`writer/RelationQueryWriter.kt`): the compiler builds the SQL `SELECT <cols> FROM `child` WHERE `child_col` IN (:args)` (junction: `FROM junction AS _junction INNER JOIN child ON _junction.x = child.y`; composite key: `WHERE (a, b) IN (VALUES (:p0, :p1))`), and ALSO sends this SQL through the verifier, so a bad relation is a query error. The real query is built at run time because the number of IN arguments is dynamic; it is run in batches of at most 999 keys (`room3-runtime/.../util/RelationUtil.kt`, `MAX_BIND_PARAMETER_CNT = 999`).

### 1.6 Database checks

* "Classes annotated with @Database should extend RoomDatabase" (Keystone: n/a, but same idea: must be the right base).
* "@Database annotation must specify list of entities"; "Invalid entity type: $t. An entity in the database must be a class."
* "Abstract database functions must return a @Dao annotated class or interface."
* "Database version must be greater than 0".
* Schema export: default `exportSchema = true`; when no directory was given the warning `ROOM_MISSING_SCHEMA_LOCATION`: "Schema export directory was not provided to the annotation processor so Room cannot export the schema. ... OR set exportSchema to false." When the schema is exported to the jar resource: warning "Schema export is set to be outputted as a resource ... must only be used for generating the schema file ...".
* Order inside `DatabaseProcessor.doProcess`: entities, views, foreign keys, FTS content entities, base class check, expand views, create verifier (skipped with `@SkipQueryVerification` on the database class), verify views, unique table / view names, DAO functions, unique indices, DAO duplicate check, entities used by DAOs are listed, version, schema bundle + auto migrations.
* `@SkipQueryVerification` can be put on the database class (no verifier at all), on a view, or on one function.
* Verifier cannot start (no JDBC / native library): warning `ROOM_CANNOT_CREATE_VERIFICATION_DATABASE`: "Room cannot create an SQLite connection to verify the queries. Query verification will be disabled. Error: %s". Queries are then not checked at all, and the "unused column" checks are skipped too (they need `resultInfo`).

### 1.7 Type converter checks (column converters)

"Cannot use unbound generics in column type converters."; "Invalid return type for a column type converter."; "Column type converters must receive 1 parameter."; "Class is referenced as a converter but it does not have any converter functions."; "Classes that are used in @ColumnTypeConverters must have no-argument public constructors. Use a @ProvidedColumnTypeConverter annotation if you need to take control over creating an instance ..."; "@ColumnTypeConverter function must be public or internal"; "Multiple @ColumnTypeConverter functions define the same conversion. Conflicts with these: ..."; "Invalid column type converter type: $t. Column type converters must be a class."

---

## 2. Query parser, bind variables, tables

### 2.1 What the ANTLR grammar is used for

Room parses every query with an ANTLR grammar for SQLite (`SQLiteLexer`, `SQLiteParser`, visitor `QueryVisitor` in `parser/SqlParser.kt`). It does NOT use SQLite itself to find tables or bind variables. The visitor computes:

* **query type**: from the statement node: select / delete (also "delete limited") / insert / update (also "limited") / the terminal `EXPLAIN`.
* **bind variables** (`visitExpr`): every expression that is a `BIND_PARAMETER` token, kept with its source position and sorted by position. Text `:name` -> name; `?` -> error; `?1` -> error.
* **collection (multiple) flag**: a bind variable is "multiple" when its parent node is a comma separated expression list (i.e. it appears like `IN (:ids)` or `(:a, :b)`), UNLESS that list is the argument list of a function from a fixed list of scalar SQL functions (abs, coalesce, glob, hex, ifnull, iif, instr, length, like, likelihood, likely, load_extension, lower, ltrim, nullif, quote, randomblob, replace, round, rtrim, soundex, sqlite_compileoption_get / used, sqlite_offset, substr, trim, typeof, unicode, unlikely, upper, zeroblob). Reason in the comment: so a list-valued parameter given to a function can bind as ONE converted value (a type converter) instead of being expanded. Lesson: `in (:ids)` is decided by the syntax position, not by the parameter type alone.
* **tables**: set of (name, alias) pairs from every `table_or_subquery` node that has a table name; names that are CTE names from a `WITH` clause (`common_table_expression`) are skipped. Identifiers are unescaped by stripping surrounding `"`, `'` or backtick. So observed tables = tables named after FROM / JOIN (also inside sub-queries), for INSERT / UPDATE / DELETE targets I did not verify which node supplies the target table **[uncertain]** (the visitor only overrides `visitTable_or_subquery`, so write targets may not be listed; Room only needs tables for SELECT observation).
* **top-level star projection** (`visitResult_column`): `*` or `x.*` in the outermost select core sets `hasTopStarProjection`. Use: with `select *` the column order at run time is not guaranteed, so the generated code looks columns up BY NAME at run time; with an explicit column list it fixes column indexes at compile time (`AmbiguousColumnResolver` gives the indexes; `solver/query/result/AmbiguousColumnIndexAdapter.kt`).

### 2.2 Section model and expansion

`ParsedQuery.sections` cuts the original text into `Text`, `NewLine`, `BindVar(text, isMultiple)` pieces using line / column positions of each bind token. `queryWithReplacedBindParams` joins them with every bind var replaced by `?`.

* No collection parameter: the final SQL is a constant string with `?` (compile time).
* A collection parameter: generated code builds the SQL with a `StringBuilder` at run time: text pieces appended, and for the collection bind var `appendPlaceholders(sb, count)` (writes `?,?,?`). Total argument count = number of single placeholders + sizes of the collections. Binding resets the argument index per section (`writer/QueryWriter.kt`).
* The verifier receives the ORIGINAL text with `:ids` (SQLite accepts named parameters, so `in (:ids)` with one parameter verifies fine; the number of elements does not matter for verification).
* The compiler has NO limit handling for the number of expanded items in a plain `@Query` (I grepped; the only `999` is in the relation loader). SQLite's variable limit (999 old / 32766 new) will fail at run time. **Pitfall for Keystone.**
* The same name used twice binds twice.
* An empty list expands to `IN ()` which SQLite accepts (not verified in Room source; SQLite behaviour) **[uncertain]**.

### 2.3 Result info

`verifier/DatabaseVerifier.analyze(sql)`: `connection.prepareStatement(sql)`, then read `metaData`: for each result column `name`, declared type -> affinity (`SQLTypeAffinity.valueOf(typeName.capitalize())`, unknown -> NULL), `originTable` (`getTableName(index)`, empty -> null). On `SQLException`, it returns `QueryResultInfo(emptyList(), error)`. No rows are ever run. For statements without a result set the `metaData` call throws and is treated as zero columns ("no-result query").

Important: column NAMES come from the JDBC driver (the name of the result column as SQLite reports it: alias if given, else the column name; for expressions without an alias the expression text). Room therefore expects the user to alias computed columns (`count(*) as total`) when mapping to a class.

### 2.4 Other verifier facts

* In-memory database `jdbc:sqlite:memory:` via the xerial SQLite JDBC driver (native library extracted to a temp dir; `verifyTempDir` checks the temp dir is a readable, writable, executable-capable directory and tells the user to set `org.sqlite.tmpdir`).
* It creates each entity's `CREATE TABLE` (the same text the real database runs) and each index, then each view's `CREATE VIEW`. A failing create statement is reported as an error ON THE ENTITY with SQLite's message (`context.logger.e(entity.element, e.message)`).
* Custom FTS tokenizers: create statement WITHOUT the tokenizer for verification (the check database does not have it). Collations `LOCALIZED` and `UNICODE` (Android only) are rewritten to `COLLATE NOCASE` with a regex (comment says it is inaccurate on purpose but good enough). **Lesson: the check database may lack features of the real one; strip them in the check copy.**
* Index creation statements for the check database are executed WITHOUT try / catch, so a failing index create throws (a crash rather than a pretty error) **[observed in code, impact unverified]**.
* The driver registration and class-loader cleanup code exists because the driver is registered statically and leaked class loaders in the Gradle daemon. Not relevant to Sharp.
* `verifier/ColumnInfo.kt` holds `name`, `type` (affinity), `originTable` (not read in detail beyond that).

### 2.5 `@RewriteQueriesToDropUnusedColumns` and `QueryRewriter`

Interface `processor/QueryRewriter.kt` (`rewrite(query, resultAdapter)`); `QueryFunctionProcessor.process` first runs the query WITHOUT reporting messages (collects logs), asks the rewriter for a better SQL, and if it changed, processes again with the new text. If it did not change, the collected logs are replayed. Idea: first pass silent, second pass real. Implementation of the rewriter (it rewrites `select *` into the used columns) not read.

---

## 3. Schema export and identity hash

### 3.1 JSON (`room3-migration/.../migration/bundle/*.kt`, `kotlinx.serialization`, pretty printed, 2-space indent, no class discriminator)

File: `schemas/<fully qualified database class>/<version>.json` (from `DatabaseProcessingStep`: `Path.of(schemaOutFolder, qName, "${version}.json")`). The existing file is read first and the new one is only written if `isSchemaEqual` says something differs (so build tools see "no output" when nothing changed).

```
SchemaBundle   { formatVersion: 1 (SCHEMA_LATEST_FORMAT_VERSION), database: DatabaseBundle }
DatabaseBundle { version, identityHash, entities: [EntityBundle | FtsEntityBundle], views: [DatabaseViewBundle] (default empty),
                 setupQueries: [ "CREATE TABLE IF NOT EXISTS room_master_table (id INTEGER PRIMARY KEY,identity_hash TEXT)",
                                 "INSERT OR REPLACE INTO room_master_table (id,identity_hash) VALUES(42, '<hash>')" ] }
EntityBundle   { tableName, createSql (table name replaced by the placeholder ${TABLE_NAME}), fields: [FieldBundle],
                 primaryKey: PrimaryKeyBundle, indices: [IndexBundle], foreignKeys: [ForeignKeyBundle], withoutRowId (default false) }
FieldBundle    { fieldPath, columnName, affinity (TEXT|INTEGER|REAL|BLOB), notNull (default false), defaultValue (nullable) }
PrimaryKeyBundle { autoGenerate, columnNames, algorithm (AUTOINCREMENT|ROWID) }
IndexBundle    { name, unique, columnNames, orders (ASC|DESC, optional), createSql (with ${TABLE_NAME}) }
ForeignKeyBundle { table, onDelete, onUpdate, columns, referencedColumns }
DatabaseViewBundle { viewName, createSql (with ${VIEW_NAME}) }
FtsEntityBundle: entity fields plus ftsVersion, ftsOptions (not read in detail). Reader picks it when "ftsVersion" is in the JSON object.
```

Notes:
* `createSql` is stored with the placeholder `${TABLE_NAME}` so the same text can build the real table or the temp `_new_<table>` table (used by migrations).
* `setupQueries` makes the file self contained: `buildCreateQueries()` = entities (FTS after their content table), views, then setupQueries. So an old version can be built from its JSON alone. That is exactly what Keystone's `test_keystone` / `start_at` wants.
* New JSON fields have defaults (`notNull`, `defaultValue`, `withoutRowId`, `views`, `orders`, `algorithm`) so old files still read. Equality treats a missing `orders` as all ASC.
* Entities are looked up by table name; fields by column name.

### 3.2 Schema equality rules (`isSchemaEqual`)

* Field: columnName, affinity, notNull and defaultValue must be equal (default compared as text, null equals null only).
* Primary key: column names (ordered) and autoGenerate equal; algorithm compared only when autoGenerate.
* Index: unique equal; names equal EXCEPT that a name starting with `index_` (the auto generated name prefix) only needs to match another name starting with `index_`; column names and orders (ordered) equal.
* Foreign key: table, onDelete, onUpdate, columns and referenced columns, all ordered.
* Lists of indices / foreign keys: same size and every item of list 1 equals SOME item of list 2 (order of items is free).
* Entity: tableName, withoutRowId, fields (map), primary key, indices, foreign keys. Views: name and createSql text equal.
* Collation is NOT in the field bundle and not compared (comment in `Property.getIdKey`: "we don't get the collate information from sqlite so ignoring it here").

### 3.3 identityHash

`vo/Database.identityHash` = MD5 (hex, lower case digest of `MessageDigest("MD5")` over the UTF-8 bytes; `util/Hashing.kt`) of a `SchemaIdentityKey`:

* `SchemaIdentityKey` appends each part followed by the separator `?:?`.
* Database: `appendSorted(entities)` then `appendSorted(views)`. `appendSorted` takes each item's key string and sorts with a case-insensitive English comparator.
* Entity key = MD5 hex of: tableName, primaryKey key, sorted property keys, sorted index keys, sorted foreign key keys, and `"1"` only if `withoutRowId` ("withoutRowId was newly added; it should affect the ID only when set").
* Property key: `"$columnName-$AFFINITY-$nonNull"` plus `"-defaultValue=$default"` only when a default exists. (Not the Kotlin type, not collation.)
* Index key: `"$unique-$name-$col1,$col2"` plus `"-ASC,DESC"` only when orders were declared.
* Foreign key key: `parentTable-parentCols-childCols-onDeleteSql-onUpdateSql-deferred`.
* Primary key key: `"$autoGenerate-$columnNames"` (+ algorithm name when autogenerate and not AUTOINCREMENT).
* Views are hashed by their own key (view `DatabaseView.getIdKey`, not read; presumably name plus query text) **[uncertain]**.
* `legacyIdentityHash` (older Room): MD5 of the create-table texts sorted by table name, index texts (with the odd "CREATE  INDEX" double space typo kept on purpose) and view name+query, joined by `¯\_(ツ)_/¯`. Still accepted at open time so databases made by old Room do not fail. **Lesson: every field added later to the hash is only appended when set, so old hashes stay valid.**

Why hash parts, not the whole create statement: the new hash does not depend on SQL text formatting or on `IF NOT EXISTS`, so cosmetic changes of the generated SQL do not look like a schema change (comment in `legacyIdentityHash` mentions bug b/139306173 where adding `IF NOT EXISTS` broke old valid hashes).

---

## 4. Migrations

### 4.1 Open time (`room3-runtime/.../RoomConnectionManager.kt`, `RoomOpenDelegate.kt`, `util/*.kt`)

`configureDatabase` on first connection:
1. Set busy timeout (at least 3000 ms), journal mode (WAL or TRUNCATE), synchronous (NORMAL for WAL, FULL otherwise).
2. Read `PRAGMA user_version`. If it differs from the compiled version: `BEGIN EXCLUSIVE TRANSACTION`; version 0 -> `onCreate`, else `onMigrate(old, new)`; then `PRAGMA user_version = <new>`; commit; on any failure ROLLBACK and rethrow. (So migration and version bump are one transaction.)
3. `onOpen` -> `checkIdentity`, then the generated `onOpen` (sets `PRAGMA foreign_keys = ON` if enabled, starts the invalidation tracker). Foreign keys are therefore OFF while migrations run.

`onCreate`: remember whether the file had any tables (`select count(*) from sqlite_master where name != 'android_metadata'`), run `createAllTables`; if the file was NOT empty (pre-populated file with version 0) validate its schema and fail with "Pre-packaged database has an invalid schema: ..."; write identity; callbacks.

`checkIdentity`: if the table `room_master_table` exists, read `identity_hash` where `id = 42`; if it is neither the new hash nor the legacy hash: error "Room cannot verify the data integrity. Looks like you've changed schema but forgot to update the version number. You can simply fix this by increasing the version number. Expected identity hash: X, found: Y". If the master table does not exist (pre-populated database): validate the schema and write identity, in an exclusive transaction.

`onMigrate`:
1. `findMigrationPath(old, new)`.
2. Path found: `onPreMigrate` (drops FTS sync triggers), run each migration, then `onValidateSchema` (compares the real database with the entities using PRAGMAs, see 4.2): invalid -> error "Migration didn't properly handle: <expected / found text>"; `onPostMigrate` (recreates FTS sync triggers); write identity.
3. No path: if migration is required (default) -> error "A migration from $old to $new was required but not found. Please provide the necessary Migration path via RoomDatabase.Builder.addMigration(...) or allow for destructive migrations via one of the RoomDatabase.Builder.fallbackToDestructiveMigration* functions." Otherwise (destructive allowed): drop all tables, call destructive callback, create all tables.
4. `isMigrationRequired`: a downgrade with "destructive on downgrade" allowed -> not required; otherwise required unless the builder said migrations are not required AND the old version is not in the exceptions list (`fallbackToDestructiveMigrationFrom(versions)`).
5. Destructive drop: either the known entity tables and views (default) or ALL tables and views from `sqlite_master` except names starting `sqlite_` and `android_metadata` (when "all tables" flag is set).

Note what the schema check at open time is: after a successful hash match Room does NOT validate tables (hash match is trusted). `onValidateSchema` runs (a) after a migration, (b) for pre-populated files. The master-table hash is the cheap check; PRAGMA comparison is the expensive one.

### 4.2 Migration path search (`util/MigrationUtil.kt`, `findMigrationPathCommon`)

Migrations are stored as `map[start][end] -> Migration`. Search is greedy, not shortest path:
* up: from `start`, take the entry with the HIGHEST target version that is still `<= end` (iterates targets in descending order, first one inside `(start, end]`), set start = that target, repeat until `end`. If at some step no target fits -> null (no path).
* down: the same with the lowest-first order and range `[end, start)`.
* `start == end` -> empty list.
* Consequence: a long jump (1 -> 4) wins over 1 -> 2 -> 3 -> 4; there is no backtracking, so a graph where the greedy choice dead-ends reports "no path" even when a longer route exists. **[inferred from code]**

### 4.3 TableInfo / ViewInfo validation (generated `onValidateSchema` + `util/TableInfo.kt`, `SchemaInfoUtil.kt`)

For each entity the generated code builds the EXPECTED `TableInfo` (columns map, foreign key set, index set) and reads the ACTUAL one from the database, then compares (`equals`); a mismatch message is "<table name>(<entity>).\n Expected:\n<TableInfo>\n Found:\n<TableInfo>" (format from `TableInfo.toString`; wrapper text in `writer/TableInfoValidationWriter.kt`, not read **[uncertain]**).

Reading:
* columns: `PRAGMA table_info(`t`)` -> name, declared type, `notnull`, `pk` position, `dflt_value`.
* foreign keys: `PRAGMA foreign_key_list(`t`)` (rows with `seq != 0` skipped, columns of one key gathered by `id` and sorted by `id` then `seq`; "this seems to return everything in order but it is not documented so better be safe").
* indices: `PRAGMA index_list(`t`)` keeping only origin `c` (created by CREATE INDEX; auto indexes of UNIQUE / PRIMARY KEY are ignored), then `PRAGMA index_xinfo(`name`)` for column names and DESC flag (rows with `cid < 0` = rowid skipped). If the pragma columns are missing (very old SQLite) indices are `null` and are not compared.
* views: `sqlite_master` sql text compared exactly (`ViewInfo.equals`: name and sql).

Comparison rules:
* Columns compare: isPrimaryKey flag (not the position), name, notNull, and AFFINITY (computed from the declared type by SQLite's own rules in `findAffinity`: contains INT -> INTEGER; CHAR / CLOB / TEXT -> TEXT; BLOB -> BLOB; REAL / FLOA / DOUB -> REAL; null type -> BLOB; else "undefined"). The declared type TEXT-ish spelling is not compared, only the affinity.
* Default values: compared only if the expected side came from the entity (`createdFrom`): if the entity declares a default, the database default must equal it; if the entity has NO default, a database default is ignored (bug b/136019383). A default wrapped in parentheses equals the unwrapped one ("encountered in b/182284899"; SQLite reports `dflt_value` without the outer parentheses).
* Foreign keys compare as sets: table, onDelete, onUpdate, ordered columns, ordered referenced columns.
* Indices: unique flag, columns, orders (empty orders = all ASC), and name; names starting with `index_` only need the other name to start with `index_`; skipped if either side is null.
* `TableInfo.hashCode` ignores indices and default values (kept consistent with equals).
* Collation, `WITHOUT ROWID`, check constraints are NOT validated at run time.
* The generated validation is split over several methods of `validateChunkSize` statements (`room.validationSplitSize` option, `OpenDelegateWriter`): a workaround for the JVM 64KB method size limit. Not relevant to Sharp unless generated functions can get too large.

### 4.4 Hand written migrations

`Migration(startVersion, endVersion).migrate(connection)` (runtime `migration/Migration.kt`, not read in detail). Added to the builder with `addMigration(...)`; `MigrationContainer` holds the nested map described in 4.2.

### 4.5 AutoMigration (`util/SchemaDiffer.kt`, `writer/AutoMigrationWriter.kt`, `processor/AutoMigrationProcessor.kt`)

Done at COMPILE time from the two exported JSON files (`from.json`, `to.json`; `to` must have a higher version), not at run time. Generated class runs plain SQL.

What the user declares (annotations on an optional spec class implementing `AutoMigrationSpec`): `@RenameTable`, `@DeleteTable`, `@RenameColumn`, `@DeleteColumn` (repeatable). The `spec.onPostMigrate(connection)` callback runs after the generated SQL.

Diff algorithm summary:

| Change | Result |
|---|---|
| New table (in `to`, not in `from`, not the target of a rename) | "added table": create statements |
| New column | simple change `ALTER TABLE t ADD COLUMN c TYPE [NOT NULL] DEFAULT x` (`DEFAULT NULL` when nullable). Error if the new column is NOT NULL and has no default: "New NOT NULL column'$c' added with no default value specified.Please specify the default value using @ColumnInfo." (If the table is already a complex change the column is not listed, the rebuilt table has it.) |
| Table renamed (annotation) | simple: `ALTER TABLE `old` RENAME TO `new``; but becomes complex when the renamed table also has other complex changes, is an FTS table, or a foreign key points to a renamed table |
| Table deleted (annotation) | `DROP TABLE` |
| Table gone without annotation | error `deletedOrRenamedTableFound`: "AutoMigration Failure in '$spec': Table '$t' has been either removed or renamed. Please annotate '$spec' with the @RenameTable or @DeleteTable annotation to specify the change to be performed: 1) RENAME: ... 2) DELETE: ..." (version without spec class: "Please declare an interface extending 'AutoMigrationSpec', and annotate with ...") |
| Table annotated deleted but still exists | same error (deletedOrRenamed...) |
| Rename target not in new schema | "AutoMigration Failure in '$spec': The table renamed from '$a' to '$b' is not found in the new version of the database." |
| Column renamed (annotation) | COMPLEX (table rebuilt; SQLite older than 3.25 cannot rename columns, Room always rebuilds) |
| Column deleted (annotation) | COMPLEX (table rebuilt; there is no `DROP COLUMN` use) |
| Column gone without annotation | error `deletedOrRenamedColumnFound`: "AutoMigration Failure in '$spec': Column '$c' in table '$t' has been either removed or renamed. Please annotate ... @RenameColumn or @DeleteColumn ..." |
| Column changed (type affinity, nullability, default: `FieldBundle.isSchemaEqual` false) | COMPLEX |
| Primary key changed | COMPLEX |
| Foreign keys changed (matched by child column list) | COMPLEX |
| Index changed (matched by name; added / removed / different) | COMPLEX (indexes are recreated when the table is rebuilt; I did not see a pure "create index" simple path: an added or removed index counts as a mismatch in `isIndexBundlesListEqual`, which makes the table complex **[inferred: a lone index change rebuilds the table]**) |
| Table kind changed (normal <-> FTS) | COMPLEX |
| Two renames of one table / column | "Conflicting @RenameTable annotations found: [..]" / "Conflicting @RenameColumn annotations found: [..]" |
| `to` schema already contains a table named `_new_<t>` | "The new version of the schema contains '_new_x' a table name with the prefix '_new_', which will cause conflicts for auto migrations. Please use a different name." |
| exportSchema = false | "Cannot create auto migrations when the exportSchema annotation value is false." |
| Missing / unreadable old JSON | "Schema '$v.json' required for migration was not found at the schema out folder: ... Cannot generate auto migrations." / "Found invalid schema file '$v.json' ..." |
| Downgrade | "Downgrades are not supported in AutoMigration." (and equal: "The versions provided (to: x, from: y) are invalid. The To version must be greater than the From version.") |

SQL order written (`addMigrationStatements`): drop ALL views of the old version -> simple changes (delete tables, rename tables, add columns, create new tables) -> complex changes -> recreate ALL views of the new version.

Complex change recipe (the standard SQLite "12 step" shortcut):
1. `CREATE TABLE `_new_t` (...)` from the new `createSql` with the new name.
2. `INSERT INTO `_new_t` (cols) SELECT cols FROM `t``, where `cols` = new columns that exist in the old table or are renamed (renamed: select the OLD name, insert into the NEW name). New columns that did not exist rely on their DEFAULT. Deleted columns are simply not selected.
3. `DROP TABLE `t``.
4. `ALTER TABLE `_new_t` RENAME TO `t``.
5. recreate the table's indexes.
6. after all tables: `PRAGMA foreign_key_check(`t`)` for each rebuilt table that has foreign keys; any violation throws an exception with a detailed message (child table, rowid, parent table, constraint index).
All this runs inside the migration transaction with foreign keys OFF (they are switched on in `onOpen` after migration).

FTS tables with an external content table are rebuilt separately and sorted after normal tables.

---

## 5. Type mapping and converters

### 5.1 Built-in column adapters (`solver/types/*`, `TypeAdapterStore.kt`, `solver/ColumnTypeConverterStore.kt`)

| Kotlin type | Column affinity | Bind / read |
|---|---|---|
| Int, Short, Byte, Long, Char | INTEGER | bindLong / getLong (widened to Long; narrowing on read) |
| Float, Double | REAL | bindDouble / getDouble |
| UByte, UShort, UInt, ULong | INTEGER | bound as `toLong()`, read back with `toUByte()` etc. (ULong above 2^63 becomes negative in SQLite; sorting / comparison in SQL is wrong for them **[inferred]**) |
| Boolean | INTEGER | built-in converter to Int (`PrimitiveBooleanToIntConverter`: 0 / 1; boxed variant too) |
| String | TEXT | bindText / getText |
| ByteArray (also a byte array wrapper) | BLOB | bindBlob / getBlob |
| Enum | TEXT | enum NAME (`valueOf`-style generated switch); writing an unknown enum: error "Can't convert enum to string, unknown enum value: "; reading an unknown text: "Can't convert value to enum, unknown value: " (throws at run time) |
| UUID (java.util / kotlin.uuid) | BLOB | 16 bytes |
| ByteBuffer | BLOB | |
| Kotlin value class | affinity of the wrapped type | wrapped (KSP only) |
| anything else | needs a `@ColumnTypeConverter` | |

The enum, UUID and ByteBuffer converters can be switched on / off per scope (`@BuiltInTypeConverters`; `BuiltInConverterFlags` states ENABLED / DISABLED / INHERITED, combined outer to inner, the inner flag wins). Enums, UUID: default on; ByteBuffer: default off except forced on for relation key columns.

Nullability: a column is NOT NULL when the property type is non-null AND (not embedded or every embedded parent is non-null) (`Property.calcNonNull`). `@ColumnInfo(defaultValue = ...)` adds `DEFAULT`. The column SQL is: `` `name` AFFINITY [PRIMARY KEY [AUTOINCREMENT]] [NOT NULL] [COLLATE x] [DEFAULT y] ``; the primary key is then a table level `PRIMARY KEY(a, b)` unless auto generated (then it is on the column). Default value text rules (`PropertyProcessor.extractDefaultValue`): for TEXT affinity, a value that starts with `(` or is one of `null, current_time, current_date, current_timestamp, true, false` stays as is; any other text is quoted `'...'` (inner quotes at the ends stripped); for other affinities the text is used as is; `"null"` on a non-null property is an error.

Affinity is always one of TEXT / INTEGER / REAL / BLOB (the enum also has NULL meaning unknown). There is no NUMERIC. The declared column type written to SQL is exactly the affinity name.

### 5.2 Converter search

`NullAwareColumnTypeConverterStore`: a breadth first search over converters (shortest chain wins, ties by declared priority) from the property type to ANY known column type (the types that have an adapter), keeping nullability: when the property is nullable it prefers nullable column types, when non-null it prefers non-null ones, and falls back to the other. Converters can chain (A -> B -> String). Reading uses the reverse search with a null check appended. `reverse(converter)` finds the matching converter in the opposite direction. Converter declared scopes: on the database, DAO, entity, property or parameter (innermost wins, in the order listed in the type adapter store, details not read).

---

## 6. Pitfalls and design lessons visible in the source

1. **Hash trusts, PRAGMAs verify only after change.** At open the hash in `room_master_table` is the whole check; the PRAGMA based `TableInfo` comparison only runs after a migration or on a pre-populated file. Cheap open, but a manually altered database with the same hash is not detected.
2. **Version bump forgotten is a RUNTIME error in Room** (message above). The compile time schema export just overwrites `<version>.json` when the schema differs. Keystone's plan to make it a COMPILE error (schema changed, version same) is stricter and better, but needs a stored copy of the last released file; Room keeps old files only because migrations need them.
3. **Everything added to the hash later is appended only when set** (withoutRowId, orders, defaultValue, algorithm), so old hashes survive. Do the same from day one: decide a canonical hash input now and add an explicit `hash_version`.
4. **Verifier database must mirror the real one, minus unavailable features** (custom tokenizers dropped, LOCALIZED / UNICODE collations replaced). In Sharp the check database and the runtime database are the same SQLite, so this is less of a problem, but extensions, collations and `PRAGMA foreign_keys` still need care.
5. **Query result names are SQLite's names.** Column matching to properties is by exact (case sensitive) name, first unmatched column wins. With `select *` Room reads by name at run time because order may change; with an explicit list it fixes indexes at compile time. Duplicate column names (join of two tables with `id`) give an "ambiguous column" warning and Room runs an `AmbiguousColumnResolver` to split columns between several classes.
6. **Two-pass processing** for the query rewriter: first pass silent, second pass real. If something rewrites SQL, report errors against the final SQL only.
7. **Collection parameters are decided by syntax position** (inside a comma list, not inside a scalar function). Room has no cap for the number of expanded placeholders in `@Query` (SQLite fails at run time at 999 / 32766); relations batch at 999.
8. **Observed tables come from the parser, not from SQLite.** Table names = every `table_or_subquery` that is not a CTE name; views are expanded to their underlying tables (`resolveDatabaseViews`: iterative resolution, circular views are an error). Observation is trigger based: temp table `room_table_modification_log(table_id, invalidated)` plus per observed table `AFTER INSERT / UPDATE / DELETE` triggers (`TEMP TRIGGER` normally) that set `invalidated = 1`; triggers are installed only while someone observes the table, and not created when already inside a transaction (they are synced before top-level transactions). A `Flow` query with no tables is an error (message above). Writes through another connection to the same file are seen too because triggers live in the database (non-temp mode) **[uncertain: only temp mode read]**.
9. **Views break observation unless resolved**: a query on a view must observe the base tables (the tracker has a `viewTables` map). Keystone without views can skip this.
10. **Foreign keys**: parent columns must be unique (PK or unique index) or SQLite fails at run time with "foreign key mismatch"; Room checks it at compile time. Missing child index is only a warning. Foreign key enforcement is a connection setting (`PRAGMA foreign_keys = ON` on every connection open), and migrations run with it off, followed by `PRAGMA foreign_key_check`.
11. **Table rebuild migration needs the name `_new_<table>` to be free**; Room reserves the prefix and errors otherwise.
12. **Primary key nuance**: a single INTEGER primary key may be nullable (SQLite assigns the rowid); every other key column must be non-null because SQLite lets NULLs into non-integer primary keys (SQLite "bug", quoted in the message). `WITHOUT ROWID` tables cannot autoincrement. A table with a primary key but nullable id is mapped with `INSERT ... NULL` to get a new id.
13. **Index naming**: default index name `index_<table>_<col1>_<col2>` (prefix `index_`, `createIndexName`); equality ignores the exact name for default-named indexes so renaming a table or column does not count as an index change. User named indexes compare by name.
14. **Inheritance / embedding drop indices and keys silently** unless warned; Room added warnings for each such loss. Keystone's `@embedded` should copy the same warnings (index and primary key on embedded fields are dropped; indices of an embedded entity class are dropped).
15. **Unused result column is a warning, missing required property an error** (decision matches the Keystone plan). Both can be suppressed with `@Suppress(QUERY_MISMATCH)`.
16. **DAO operation rules are strict about plurals**: single param with list result and multi param with single result are errors (insert / upsert). Insert result: void / Long / list of Long (and arrays); update / delete: void or Int.
17. **Error messages carry the available choices** ("Available column names: ...", "Columns returned by the query: ..."). Keep this style.
18. **Mutating `?` / positional parameters is forbidden outright**, so the mapping from `:name` to parameter is by name; and parameters starting with `_` are refused (generated local variable names start with `_`, so a clash is possible; in Sharp the same applies to generator-made names).
19. **`@Transaction` on functions with relations**: Room warns when a query returns a class with `@Relation` and is not in a transaction (consistency between parent query and child queries).
20. **Schema JSON is human readable and committed**; written only when different (build caching).
21. **Method size limit**: validation code is split in chunks (`validateChunkSize`). Only an issue if the Sharp generator emits one huge function.
22. **Legacy kept**: old identity hash still accepted, `legacyIdentityHash`. Because Keystone has no users yet, nothing like this is needed (see the no-compat-leftovers rule).
23. **Pre-populated databases** (version 0 but not empty) are validated and accepted; not needed in Keystone.
24. **Nothing is checked about the DEFAULT expression text at compile time** except null-vs-non-null; the CREATE TABLE in the verifier database does check that the SQL is valid (SQLite error is shown on the entity).
25. **Not checked by Room** (so Keystone could do better): that a `@Query` returning a scalar has exactly one column other than the Pair / array rule and "no column matched" case (I did not find an explicit "scalar needs exactly one column" error; a scalar result adapter reads column 0, and the message list has none for it) **[uncertain: possible check lives in `SingleColumnRowAdapter` selection which I read only briefly]**; that `LIMIT` / `ORDER BY` exist for single row queries; that an UPDATE / DELETE has a WHERE (accident protection).

---

## 7. Things the Keystone design in doc/ideas/keystone.md should change or add

Keystone currently says (summary): checks 1 to 7 at compile time, hash plus `user_version`, `keystone_master`, auto_migrate with safe changes, `keystone_testing.verify`. Comparing with Room's source:

### 7.1 Add (missing in the plan)

1. **Tables come from the SQL parser, not from EXPLAIN.** The plan says "SQLite's EXPLAIN: root pages mapped to table names". Room does not do that; it walks a parse tree and takes every table in FROM / JOIN, skipping CTE names, plus view expansion. EXPLAIN root pages also would work (and sees through views and triggers) but it needs the schema to hold, gives only tables READ (opcodes `OpenRead`) vs `OpenWrite`, and costs a prepared plan; it has one decisive advantage: it is exact, no parser needed. Sharp has no SQL grammar. **Recommendation:** keep EXPLAIN (`EXPLAIN` output opcodes `OpenRead` / `OpenWrite` with `p2` = root page, mapped through `sqlite_master.rootpage`; indices have their own root pages and map to their table through `sqlite_master.tbl_name`) and add a view expansion rule for free (EXPLAIN already opens base tables). Mark: unverified in Room; this is a Sharp design choice to test.
2. **Bind variable discovery without ANTLR.** Room needs the positions of `:name` for (a) mapping, (b) detecting `in (:list)`. With SQLite alone: `sqlite3_bind_parameter_count / _name / _index` give names (one entry per distinct name), but NOT the context, so Sharp cannot know whether `:ids` is inside an IN list. Options: a small hand-written tokenizer (strings `'..'`, quoted identifiers, comments `--` and `/* */`, `:name`, `@name`, `$name`, `?`) plus the rule "a parameter whose function parameter type is a list expands in place" (decide by the PARAMETER TYPE, which Room could not since it also supports list-valued converters). Use SQLite's `sqlite3_bind_parameter_name` as a cross-check ("prepare says N parameters, tokenizer found M" = tokenizer bug). Reject `?`, `?NNN`, `@x`, `$x` (Room only rejects `?` and `?1`; `@x` and `$x` also are named parameters in SQLite and are accepted by Room's lexer, so not rejected there; Keystone should say "use :name").
3. **Expanded list limit.** Room has no handling; Keystone should (a) refuse an empty list or define it (`in ()` is valid in SQLite and gives no rows; `not in ()` gives all rows), and (b) chunk or fail clearly when the list exceeds SQLite's variable limit (`sqlite3_limit(SQLITE_LIMIT_VARIABLE_NUMBER)`; 32766 since 3.32, 999 before). Relations loaded with `in (...)` must batch (Room: 999).
4. **Column-name rules for result mapping** (copy Room's list): match by exact name, first unmatched wins; `select *` is read BY NAME at run time while an explicit list can be fixed at compile time; duplicate result column names are a warning ("ambiguous"); computed columns need aliases; no `rowid` unless selected. Mention in the generator: warn when the query uses `select *` for a class result if columns may change order after a migration.
5. **A missing-required-column message that lists what the query returned** (`Columns returned by the query: [...]`). Add the same list to every mapping error.
6. **Primary key rules** to include: non-integer or composite keys must be NOT NULL; only a single integer key may be auto generated; auto generate not allowed with WITHOUT ROWID; `sqlite_` prefix reserved for table names; names with backtick or double quote refused (Keystone quotes with double quotes or backticks in generated SQL); duplicate column names across `@embedded` (with prefix) are an error.
7. **Foreign key checks to add:** parent entity must be in the database's entity list; parent columns must be the primary key or covered by a UNIQUE index (SQLite otherwise fails with "foreign key mismatch" only when a row is written); child columns without an index (warning, recommend an index). Plus: warn on `@embedded` dropping indices and primary key.
8. **DAO checks to add** with Room's wording as a model: "needs at least one parameter"; nullable parameter in insert / update / delete / upsert refused; return shape vs parameter plural mismatch; function with `@query` and none of the supported return types lists what is supported; the DAO's entities must be in the database; one DAO type returned once per database; `@transaction` functions must not return async types (relevant when `flow` is added).
9. **Query type restrictions:** only select / insert / update / delete as the single statement ("Must have exactly 1 query"); Room reads statements through a list parser and reports "exactly 1 query". With SQLite `prepare` the unused tail is returned (`pzTail`); Keystone must check that the tail is empty or only whitespace / comments, else a second statement is silently ignored. (Room needs this check because its parser takes a statement list; for Sharp's prepare based design it is an extra step to add explicitly.)
10. **Scalar result checks:** Room does not check "exactly one column" visibly; Keystone plan already requires it. Keep (stricter than Room). Also add: `: user?` with a query that can return several rows is allowed in Room (first row) but error-prone; Keystone should consider requiring `limit 1` or a unique key lookup as a WARNING. Room's non-null single result with no row throws at run time: "The query result was empty, but expected a single row to return of type X" (copy that message).
11. **Views**: Room supports `@DatabaseView` (SELECT only, no parameters, circular reference detection, views dropped and recreated around every auto migration, hashed by their SQL text). Decide explicitly: out of scope in phase 1, but then the SQL check database and the auto migration must not break if a user creates a view by hand. Say so in "left out".
12. **`@skip_query_check`** exists for functions; also add it at database level (Room: `@SkipQueryVerification` on the database class disables the verifier entirely, and on views).
13. **Warning keys and suppression**: Room gives every warning a stable key and a way to suppress it (`@Suppress(...)`); Keystone has `@suppress` but should name the keys: `query_mismatch`, `ambiguous_column`, `missing_foreign_key_index`, `embedded_index_dropped`, `relation_without_transaction`, `unnecessary_nullability`.
14. **The verifier cannot start** case: Room downgrades to a warning and then skips ALL checks including the unused column ones. Keystone does the same ("skipped with a warning"); add the exact text and make it visible in the build output, since it silently removes the whole point of the module.
15. **Identity hash definition** (see 3.3). The plan says "the schema's identity hash" without a definition. Use Room's recipe: MD5 (or SHA-256; no compatibility need) over a canonical string: for every entity (sorted by table name) table name, primary key (auto flag, columns), each column as `name-AFFINITY-notnull[-default=x]` sorted, each index as `unique-name-cols[-orders]` sorted, each foreign key as `parent-parentcols-childcols-ondelete-onupdate-deferred` sorted, `withoutRowId` flag, separated by an unlikely string (`?:?`). Do NOT hash the CREATE TABLE text, so formatting changes of the generator never change the hash. Do not include collation (Room excludes it because PRAGMA table_info cannot report it; but then a collation change is invisible to migration: decide whether Keystone includes it; if yes, the open time check can not verify it and must rely on the hash). Store `hash_version` in the JSON.
16. **Master table fixed row**: Room's `room_master_table(id INTEGER PRIMARY KEY, identity_hash TEXT)` with `id = 42` and `INSERT OR REPLACE`; Keystone's `keystone_master` should be the same single row design. Also write it in the same transaction as the migration and `user_version` (Room does).
17. **Open sequence to copy**: busy timeout, journal mode (WAL for files, but `:memory:` ignores it), synchronous, read `user_version`, one EXCLUSIVE transaction for create or migrate, version bump inside it, rollback on failure, foreign keys ON after migration, then identity check. Versions below 1 refused.
18. **After a migration validate the real schema** with PRAGMAs (`table_info`, `foreign_key_list`, `index_list`, `index_xinfo`, and view text) and fail with "Migration didn't properly handle: expected / found". The plan's `verify_migrations` test helper does this in tests; Room ALSO does it in production after every migration. Recommend Keystone does it in production too (cheap, only on migration). Rules to copy exactly: compare AFFINITY not declared type text; ignore default value unless declared by the entity; treat `(x)` and `x` defaults as equal; ignore indices whose origin is not `c` (auto indexes); default-named indices only need matching prefix.
19. **Open-time checks after hash match**: Room trusts the hash. Keystone could cheaply run the PRAGMA validation also in debug builds, since a hash match does not prove the file was not altered by hand.
20. **Auto migration details** to adopt or to decide (Room's rules):
    * Simple changes: add table, add column (nullable or with default), rename table, drop table (only when annotated), pure.
    * Complex (table rebuild with `_new_` prefix and copy): any rename or delete of a column, changed column (type, nullability, default), changed primary key, changed foreign keys, changed or added or removed index (rebuild also recreates indexes), table kind change. Rebuilt tables then need `PRAGMA foreign_key_check`.
    * Order: drop views, simple changes, complex changes, recreate views.
    * Errors must be raised for an unannotated disappearance of a column or table (ambiguous rename or delete) with a message that shows the annotation to add. The Keystone plan says removed columns are KEPT by default and `drop_removed: true` opts in. That contradicts Room, which refuses to guess: "has been either removed or renamed. Please annotate ...". Keeping a removed NOT NULL column without default makes later inserts fail (the entity no longer writes it), and a kept column silently stays in `select *`. **Recommend:** a removed column or table is an error unless `@column(removed_from...)`-style declaration or `drop_removed: true` is given AND, when kept, the column must be nullable or have a default (check at diff time), else error.
    * Renames need explicit annotations (Room never detects renames; the plan has `renamed_from`, matching).
    * A NOT NULL column added without default: error with Room's message (the plan says "a new column that is nullable or has a default", same).
    * A table named `_new_<x>` clashes: reject entity table names starting with `_new_`.
    * Room's AutoMigration is compile time and uses the old JSON; Keystone's plan (diff between "the database as it is" and entities at RUN time) differs: Room never diffs a live database. Run time diffing from the live `PRAGMA` data is fine for Sharp but is a much larger risk (a hand-altered database is then "fixed" silently). If kept, diff the exported JSON of the stored version (which the plan already writes) against the current schema and only trust `user_version` + hash, as Room does.
21. **Migration path search**: copy Room's greedy search or, better, shortest path / any path (Room's greedy search can fail on graphs where a longer route exists; a plain BFS over versions avoids that). Error text: "A migration from X to Y was required but not found. ..." Name the missing step instead (the plan says "a gap is an error naming it": good).
22. **Downgrade**: Room: error unless destructive-on-downgrade; auto migrations refuse downgrades. State the Keystone rule explicitly (plan: "a higher one - an error": keep).
23. **Destructive fallback**: Room offers drop known tables only vs drop everything except `sqlite_%` tables, and a per-version exception list. Keystone's `fallback: destructive` should say which of the two and whether it ignores specific start versions.
24. **Schema JSON content**: add `setupQueries` (create master table, insert hash), `fieldPath` (dotted path of the Sharp field through embedded classes), `affinity`, `notNull`, `defaultValue`, `primaryKey {autoGenerate, columnNames, algorithm}`, `indices {name, unique, columnNames, orders, createSql}`, `foreignKeys {table, onDelete, onUpdate, columns, referencedColumns}`, `views`, `withoutRowId`, `formatVersion`. Use the `${TABLE_NAME}` placeholder in stored create statements so a rebuild can reuse them. Write the file only if the content differs. Directory: `schemas/<database class>/<version>.json`.
25. **Foreign-key-safe drop order**: Room's `Entity.shouldBeDeletedAfter` sorts entity drops by foreign keys (a child must be dropped before its parent when the key has RESTRICT or NO ACTION and is not deferred). Needed for `drop_all_tables` in the destructive fallback and `clear_all_tables` in tests.
26. **Entity table creation order**: parents before children is NOT required by SQLite for creating tables (foreign keys are only checked at DML), so any order works; Room sorts only FTS after content tables.
27. **Enum storage**: the plan stores the NAME as TEXT (same as Room); add the two run time messages for unknown values, and decide what happens with an old row whose enum value was removed (Room throws at read time: "Can't convert value to enum, unknown value: x"). Consider an error at compile time when an enum is used as a column and a later schema version removed a value (needs the enum values in the JSON).
28. **Unsigned numbers**: the plan maps `_uint64` to INTEGER; Room does the same via `toLong()`, so values above 2^63-1 are stored negative and compare wrongly in SQL. Add a warning (or refuse `_uint64` in indexed / compared columns).
29. **Boolean**: INTEGER 0 / 1 matches Room. Add: `where flag = :flag` verification passes whatever the value is; only 0 and 1 are written.
30. **Defaults**: copy Room's default text rules (quote plain text for TEXT columns, keep expressions in parentheses and the SQLite constants `null, current_time, current_date, current_timestamp, true, false`), and the compile time error "Use of NULL as the default value of a non-null property".
31. **Where Room is weaker and Keystone already plans better**: (a) compile time error for version bump forgotten; (b) tables read AND written known for observation; (c) tests stand-ins; (d) named `group` for composite indices. Keep.
32. **Flow / observation design from Room to carry over**: trigger based change log in a TEMP table, triggers only while observed, resync outside transactions, `Flow` of a query with no table is an error, invalidation delivers after the write transaction commits (Room checks the invalidated rows after a write transaction) and emits again only if some observed table was invalidated, version counter per table to avoid missed updates. The plan's "writes made by another connection are not seen" fits TEMP triggers (per connection) exactly; using normal triggers would see other connections of the same file at the cost of a persistent log table.
33. **Generator robustness**: Room runs the whole check before writing any code and keeps reporting after the first error. Keystone's generator should collect all errors and report them together, each tied to a source position, instead of stopping at the first.

### 7.2 Change (contradictions or risks in the current plan)

* "finds which tables each query reads and writes (SQLite's EXPLAIN...)": say it is a Sharp choice; Room uses a grammar. Test EXPLAIN with CTEs, subqueries, views, triggers, `INSERT ... SELECT`, `WITHOUT ROWID` tables, FTS virtual tables (EXPLAIN shows virtual table opcodes `VOpen`, not a root page).
* "`auto_migrate`: removed columns kept (my choice)": see 7.1 item 20; Room refuses to decide.
* "schema changed but the version did not is an error": good, but make sure the stored JSON of the previous version is compared with the CURRENT version's file; a developer who edits an entity during development (version not yet released) will hit this constantly. Room avoids the problem by overwriting the same `<version>.json`; consider a `@keystone(version: n)` rule "the file for version n may be rewritten until marked released", or an explicit `keystone --accept-schema` step.
* The plan's open-time rule "a different hash at the same version is an error" is the same as Room's runtime error; keep, and keep it in the compile step too.
* Type table: add `char` handling if Sharp has one (Room: INTEGER), `float` as REAL, and state that all integer widths share INTEGER.
* Parameters named with a leading underscore are refused in Room; if Sharp generates helper locals with a prefix, refuse that prefix too.

### 7.3 Open questions (the source does not answer them)

* How Room's grammar reports the target table of INSERT / UPDATE / DELETE (needed for invalidation); only `visitTable_or_subquery` is overridden, so write targets may come from the same node type in the grammar. If Sharp uses EXPLAIN this does not matter.
* Whether `sqlite3_column_origin_name`-style metadata (JDBC `getTableName`) is used: Room stores `originTable` per result column but I did not find where it is used outside the ambiguous column resolver.
* What Room does for `select count(*)` columns without alias when mapped to a class (name is `count(*)`): the property would need a `@ColumnInfo(name = "count(*)")`; effectively users alias. Keystone should say this in its error text.
