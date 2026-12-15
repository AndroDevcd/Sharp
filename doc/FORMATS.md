# Data formats: TOML, MessagePack, Protocol Buffers, CBOR

Next to JSON (`std.data` json, `@json`), XML, CSV, INI and .env the standard library reads and writes four more formats (YAML is a package, see the end of this page).
All of them are written in Sharp - there is no native code in this area, and nothing to build for another machine.

| format | module | what you call | a class goes through |
|---|---|---|---|
| TOML 1.0 | `std.data` | `toml.parse(text)` / `toml.write(value)` | its `json_value` (`@json`) |
| MessagePack | `std.data` | `msgpack.encode(value)` / `msgpack.decode(bytes)` | its `json_value` (`@json`) |
| CBOR (RFC 8949) | `std.data` | `cbor.encode(value)` / `cbor.decode(bytes)` | its `json_value` (`@json`) |
| Protocol Buffers | `std.proto` | `@proto_message` classes, `proto_schema` | its own annotations, or a schema |

The text and byte formats read into a `json_value` - the tree the JSON classes use - so a class that has `@json` is read
from and written to any of them with the functions it already has:

```
import ( std.data, std.json )

@json
class server { host : string = ""; port : _int64 = 0; tags : list<string> = new list<string>(); }

s := server.from_json(toml.parse("host = \"example.org\"\nport = 8080\ntags = [\"a\", \"b\"]"));
text := toml.write(s.to_json_value());                      // host = "example.org" ...
bytes := msgpack.encode(s.to_json_value());                 // the same class as MessagePack
s2 := server.from_json(cbor.decode(bytes));        // or from CBOR
```

The names of the fields in the text are the ones `@json` / `@key` give. Anything a tree cannot say - a TOML date, a MessagePack
extension, a CBOR tag, bytes, a number of 2^53 or more - has its own typed calls in the reader and writer of the format.

Every reader is made for bytes that come from outside: errors are exceptions that say where (`toml_exception`: line and column; `msgpack_exception`, `cbor_exception`, `proto_exception`: the byte), all of them `parse_exception`s;
nesting and lengths have limits that fail with a clear message; no length read from the input allocates before it
has been checked against the bytes that are left.

## TOML

```
config := toml.parse(text);                           // a json_value (always an object)
doc := toml.parse_document(text);                     // a toml_document: the table, and which strings are dates, which numbers floats
text := toml.write(config);   text := toml.write_document(doc);
w := new toml_writer().set_skip_nulls(true);
```

The whole of TOML 1.0: every kind of key and string, integers in every base, floats with `inf` / `nan`, the four date and time kinds (checked),
arrays over lines, inline tables, `[tables]` and `[[arrays of tables]]`. What the specification calls invalid is an error: a key or table defined twice,
an inline table that is extended, bad escapes, numbers with leading zeros or misplaced underscores, text that is not UTF-8, and so on.

Dates are strings in the tree (`"1979-05-27T07:32:00Z"`, the delimiter normalised to `T`), which is what `@json` reads into a `std.time`
field. `toml_document.date_kind(node)` says which of the four kinds a string was (and `is_float(node)` which numbers were floats that are whole, `2.0`),
so `toml.write_document(doc)` writes them as dates and `2.0` again; `toml.write(tree)` has no way to know, and writes a quoted string and `2`.
TOML integers are exact in range but are held as native numbers in the tree (exact to 2^53). TOML has no null: the writer throws, or leaves a table's
null members out with `set_skip_nulls(true)`.

## MessagePack

```
bytes := msgpack.encode(doc);   doc := msgpack.decode(bytes);   msgpack.save(doc, file);   msgpack.load(file);
w := new msgpack_writer();                             // piece by piece
w.write_map_header(2).write_string("id").write_int(7).write_string("at").write_timestamp(new msgpack_timestamp(1764547509, 123000000));
r := new msgpack_reader(bytes);                        // ... and back
n := r.read_map_header();  key := r.read_string();  id := r.read_int();  r.skip();
```

Every type: nil, bool, ints of every width (written in the smallest form; `read_int` is exact for 64 bits), float32 and float64, str, bin, array, map, the
extension types (`msgpack_ext`) and the timestamp extension (`msgpack_timestamp`, `to_iso()`). The reader is strict: every length is checked against the
bytes left before anything is made of it, nesting is limited (`set_max_depth`), texts have to be valid UTF-8, a key twice in a map is refused.
`has_value()` / `value_length()` say whether a whole value is there, which cuts a stream that arrives in pieces into values.

The tree mapping: `bin` is a Base64 string, a timestamp an ISO 8601 text, another extension an error (read it with `read_ext()`), an integer key becomes its text.
Whole numbers are exact to 2^53 in the tree and exact to 2^63 with the typed calls.

## CBOR

The same shape as MessagePack, RFC 8949: `cbor.encode` / `cbor.decode`, `cbor_writer` / `cbor_reader`. The writer produces the preferred serialization (shortest
integer heads, and the shortest float that holds the number *exactly*); the reader accepts every form, including indefinite length items (joined), tags
(`read_tag()`; the tree drops them except the big numbers), simple values and half floats. Bytes the RFC calls not well-formed are errors, and so are the
hostile cases of MessagePack (lengths, depth, UTF-8, keys twice).

## Protocol Buffers

The runtime is `proto_writer` and `proto_reader` (module `std.proto`): the wire format byte for byte - varints, zigzag, fixed widths, floats,
length-delimited fields, packed runs and groups. On top of it there are two ways to use messages.

**Classes with annotations.** The compiler writes the code, as `@json` does:

```
import ( std.proto )

@proto_message
class person {
    @proto_field(1) name : string = "";
    @proto_field(2) id : _int32 = 0;
    @proto_field(3) email : string? = null;                       // optional: written when not null
    @proto_field(4) phones : list<phone> = new list<phone>();     // repeated (numbers packed)
    @proto_field(5) status : status = status.active;              // an enum, as the number of its place
    @proto_field(6, "sint64") balance : _int64 = 0;               // another encoding of the number type
    @proto_field(7) labels : hash_map<string, string> = new hash_map<string, string>();   // map<string, string>
}

bytes := someone.to_proto();      back := person.from_proto(bytes);      someone.proto_unknown();
```

The table of types, the proto3 rules (a default is not written; `T?` is `optional`; a message that is not null is always written), unknown-field
preservation and the errors the build gives are in the comments of `std.proto#proto_message`. Reading keeps what the class does not know (the fields a newer
.proto added) and writes it out again; a field with the wrong wire type is kept, not read; an enum number the enum does not have is kept.

**A schema, no classes.** `proto_schema.parse(text)` reads a `.proto` (proto2 and proto3: messages, nested messages and enums, maps, oneofs, options, `reserved`, comments; services skipped)
and reads and writes messages as `json_value`s by it:

```
schema := proto_schema.load(new file("shop.proto"));
bytes := schema.encode("Order", json_parser.parse(`{"id":150,"lines":[{"sku":"a","count":-3}]}`));
doc := schema.decode("Order", bytes);
new file("shop_messages.sharp").write_text(schema.to_sharp("shop_messages"));       // the classes, with @proto_message
```

`to_sharp` was chosen over a compiler generator: a function that a build script or a tool calls once, and whose result is a source file that is read
and edited, is simpler and cannot surprise a build. A few constructs cannot be written as classes (repeated bytes, for one); `proto_code` lists them.
The JSON of a message follows protobuf's JSON mapping where the tree can: enums by name, bytes in Base64, `set_int64_as_text(true)` for 64 bit numbers as texts.

Not carried: the generated classes do not keep a `oneof` exclusive (all its members are fields); proto2 `required` is a nullable field, not enforced;
extensions, groups as fields, `default` values, `import` of other files (give the texts to `proto_schema.parse_all` together) and services.
Strings are checked to be UTF-8 on both sides.

## Decisions

* **No native code.** It was measured before deciding: none of these formats was slow enough to justify a C library, and a pure Sharp
  implementation builds on every target the VM does.
* **One tree for the text formats.** Reusing `json_value` means `@json` classes work with all of them. What the tree cannot hold is the job of the typed calls (and, for TOML, `toml_document`).
* **Refuse rather than guess.** Duplicate keys everywhere, lengths longer than the input, depth beyond a limit and invalid UTF-8 are errors, not repairs.

## Tests and limits

The tests are in `tests/suite/library/formats/`. They are built from the specifications' own examples and rules (the official conformance suites
were not run), so they are a good net, not a proof of conformance. The readers and writers hold state: use one per thread (a `proto_schema` is only
read once it is made).

## YAML

YAML is not part of the standard library: it is the package `github.com/androdevcd/yaml`. Install it with `hone install github.com/androdevcd/yaml` and add it to the project with `hone add github.com/androdevcd/yaml`, then
`import ( yaml )`; it reads into and writes from the same `json_value` tree as the formats above.
