# The third wave of ports: candidates

Status: researched 2026-12-14, not decided. Parked while 0.7.7 (UCRT) and 0.7.8 (allocation, parallel marking) were
released. Same rule as `ports.md`: a frozen specification, a permissive license, tests that can be ported, no native
dependencies, foundational rather than niche.

## Already in std (do not propose again)

TOML, INI, env, CSV, CBOR, MessagePack, protobuf, XML, Myers diff, glob, IDNA, MIME, SMTP, Redis, JWT/JWS/JWK, cron
(`std/schedule/cron.sharp`), semver parsing (`std/util/version.sharp`), string distance, Unicode normalization, base32,
ULID.

## The shortlist

| # | Port | Source (license) | Specification | Tests to port | Size |
|---|---|---|---|---|---|
| 1 | jsonpatch | fast-json-patch (MIT) | RFC 6901 / 6902 / 7396 | json-patch-tests (Apache 2.0) | small |
| 2 | semver ranges | node-semver (ISC) | npm ranges | 15 fixture tables | small to medium |
| 3 | jsonpath | python-jsonpath (MIT) | RFC 9535 | the official compliance suite (BSD-2) | medium |
| 4 | jsonschema | python-jsonschema (MIT) | drafts up to 2020-12 | JSON-Schema-Test-Suite (MIT) | large; uses jsonpatch's pointers |
| 5 | mqtt | mqtt-packet + MQTT.js (MIT) | MQTT 3.1.1 / 5.0 | packet tables | medium; never port paho's test broker (EPL) |
| 6 | uritemplate | url-template (BSD-3) | RFC 6570 | uritemplate-test (Apache 2.0) | small |
| 7 | json5 | json5 (MIT) | JSON5 1.0 | its own | small |
| 8 | barcode | JsBarcode (MIT) | Code128, EAN, UPC, Code39 | its own | small to medium |
| 9 | big_decimal | decimal.js (MIT) | | about 45 test files | medium (std's decimal is a double) |
| 10 | sse | eventsource (MIT) | WHATWG event streams | its own | small |
| 11 | geo | geodesy (MIT) + polyline (BSD-3) | | its own | medium |
| 12 | otp | pyotp (MIT) | RFC 4226 / 6238 | the RFCs' vectors | small (std has HMAC-SHA1 and base32) |
| 13 | svg writer | drawsvg (MIT) | SVG | thin | medium |
| 14 | bme280 / ssd1306 / pca9685 | Adafruit CircuitPython (MIT) | the datasheets | none: write them on circuit's test pins | small each |

## Rejected

- CoAP, STOMP, sqids: niche.
- slugify: a GPL dependency.
- fuzzy matching, turndown, email validation: no specification to be faithful to.
- libphonenumber, tz data: the data changes monthly.
- XLSX, cloud SDKs: a vendor owns the contract.

## Suggested split (not decided)

- **std:** semver ranges (hone needs them), otp, sse, RFC 9651 structured headers.
- **packages, in order:** jsonpatch, then jsonpath, then jsonschema; mqtt (pairs with circuit); uritemplate.
- **later:** barcode, svg writer; the hardware drivers one at a time, when the part is on the desk.

## Decided (2026-12-14) and launched

- **Version ranges, Sharp's own format** (std.util, then hone): `1.2.3` exact; `1.2.x` any patch of 1.2; `1.x` anything
  in 1; `^1.2` npm's caret (at least 1.2.0, below 2.0.0); `[A, B]` a window with both ends hard and included, missing
  numbers zero (`[1.0, 2.1]` stops at 2.1.0), an `x` opening the end it is on (`[1.0, 2.1.x]` takes every 2.1 patch,
  `[1.x, 2.2]` starts at 1.0.0). Pre-releases only when named. hone: install picks the newest in range and the lock pins
  it; update moves inside the range only.
- **std.json**: `@pattern("regex")` as a field rule; every `@json` class gets `json_schema()` (draft 2020-12) from its
  fields and rules. No second way of filling an object (from_json is the one). A jsonschema package for other people's
  schemas: parked.
- **std**: big_decimal (port of decimal.js, next to big_integer); server-sent events, server and client.
- **packages**: jsonpath (RFC 9535: `find_all` / `find` up front, the rest underneath), barcode (JsBarcode's symbologies,
  PNG and SVG).
