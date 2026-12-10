# Pending changes of the area `serial` (2026-12-10)

## (a) Lines for doc/CHANGELIST.md

Under "Standard library":
* YAML is a package, not part of the standard library: `github.com/androdevcd/yaml` (`hone install github.com/androdevcd/yaml`, then `import ( yaml )`; YAML 1.2 read into and written from the `json_value` tree like the other data formats, with its own tests; manual: its README)
* Data formats, all in Sharp, all on the `json_value` tree (so a class with `@json` goes through any of them with `to_json_value()` / `from_json()`); manual: doc/FORMATS.md
  * `std.data` TOML 1.0 (`toml`, `toml_reader`, `toml_writer`, `toml_document`): the whole grammar, all string kinds, integers in every base with 64 bit range checks, floats with inf / nan, offset / local date-times, dates and times (checked), inline tables, arrays of tables, the redefinition rules of the specification, line/column errors; dates and whole floats keep their type through `toml_document`; a writer
  * `std.data` MessagePack (`msgpack`, `msgpack_writer`, `msgpack_reader`, `msgpack_ext`, `msgpack_timestamp`): every type and width in the smallest form, the timestamp extension (4, 8, 12 bytes), float32, typed streaming reads (`has_value()` / `value_length()` cut a stream of pieces into values), strict bounds checks on every length, depth limit, UTF-8 validation
  * `std.data` CBOR (`cbor`, `cbor_writer`, `cbor_reader`): RFC 8949 with the preferred serialization (shortest heads, shortest exact float16 / 32 / 64), indefinite lengths, tags, simple values, big numbers; every example of Appendix A is a test
  * `std.proto` Protocol Buffers: `proto_writer` / `proto_reader` (the wire format: varints, zigzag, fixed, packed, groups, unknown fields, strict bounds, depth limit 100); `@proto_message` / `@proto_field(number, kind)` write `to_proto()`, `from_proto(bytes)`, `write_proto`, `read_proto`, `proto_unknown()` for a class (every scalar type, enums, messages, repeated with packing, maps, proto3 presence, unknown-field preservation); `proto_schema` reads a `.proto` file (proto2 / proto3) and encodes / decodes messages as `json_value`s without classes, `to_sharp(module)` writes the Sharp classes for it
  * `format_text` (`std.data`): the few helpers the formats share (UTF-8 append and validation, hex digits, the line and column of a byte)
  * `msgpack_floats`: float16 / float32 bits and numbers, used by CBOR, MessagePack and Protocol Buffers

Under "Virtual machine":

* none (the native area `serial`, `which` 351 - 399, `runtime/interrupts/native/area_serial.cpp`, is not used: measured, the Sharp codecs are fast enough, see doc/FORMATS.md)

## (b) Block for doc/THIRD_PARTY_LICENSES.txt

none: no library of others was vendored.

## (c) Changes in shared files

none.
