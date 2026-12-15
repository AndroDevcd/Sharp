# What nine ports found in Sharp (2026-12-13)

Nine packages (doc/ideas/ports.md) were written in one day, each by an agent that had never seen the language, each
about 3,000 to 7,000 lines. Their reports name the same faults again and again; this is that list, grouped by how
much each one costs a newcomer. Reproductions: `build/ports-repros/<package>/...` (copied from the agents' scratch
folders; not in git).

## Fix first: silent, or wrong, or hit by several ports

1. **Block comments nest, and an unterminated comment is not an error.** A `/*` inside a doc comment (a glob
   like `test/fixtures/*.txt`) silently turns the rest of the file into a comment: in a `-tests` build the file's
   tests vanish with no diagnostic; alone it says only "no main". Hit by markdown and mustache, both lost builds to it.
   Either no nesting, or an error at end of file inside a comment (Rust nests and reports).
   `markdown/repro_nested_comment.sharp:4`, `mustache/findings/unclosed_comment.sharp:9`.
2. **A ternary of two text literals has type `_int8[]`, not `string`.** `(flag ? "a" : "b") + "x"` is E0513
   "`+` cannot be used on an array"; with string variables it works. Hit by markdown and cli.
   `markdown/repro_ternary_literals.sharp:6`, `cli/exp4/ternary_literals.sharp:16`.
3. **`string_builder.append(n)` with an `_int64` appends the CHARACTER with that code**, silently taking the
   `append(_int8)` overload. qrcode lost a fixture to it. A number should append its digits, or the narrowing should
   be refused. `qrcode/append_number.sharp:10`.
4. **No way to write a control character in a string.** `"\x1b"`, `"\u001b"`, `"\e"`, `"\u0000"`, `"\u0001"`,
   `"\u0080"`, `"\xEF"` are all E0114 "not an escape", while `"é"`, `"�"` compile: `\u` is refused by code
   point, and the note under E0114 does not list `\u` at all. ANSI sequences have to be built with `character.to_string(27)`.
   Hit by qrcode, terminal, html5, markdown, pdf. `qrcode/escapes.sharp:8`, `terminal/probe/string_escapes.sharp:10`,
   `html5/repro/escape/escape.sharp:9`.
5. **`v is ()(string)` on an `object` is an internal compiler error** (E0970 "code generation has no code for")
   instead of a result or a plain refusal; `as` is refused cleanly. A closure stored as `object` can never be
   recognised again. `mustache/findings/is_function_type.sharp:12`.
6. **A same-name class in a package and in std loses silently.** A package class `calendar` with a program that
   also imports std.time: std.time's wins, and the error reads "expected `calendar` ... found `calendar` ... does not
   inherit from `calendar`" with no module named. ics renamed its class to `ics_calendar`. (The third time a
   same-name import costs a port: see the abyssal findings.) `ics_repro/same_name/`.
7. **`list<decimal[]>` (an array as a generic argument) silently stops the generators.** In the package build
   build/generators was never made and `@embed` classes lost `text()` / `bytes()`, reported only as "has no member
   named text"; the reduced case also shows E0357, the package build did not. pdf lost a long bisection.
   Related: E0357's six errors point into stdlib's list.sharp / loopable.sharp, not at the user's line (fulltext).
   `pdf/repro_list_of_arrays/src/repro.sharp:11`, `fulltext/probe/array_in_generic.sharp:9`.
8. **A generator that cannot run leaves a bogus follow-on error.** With any unrelated semantic error, an
   `@embed_dir` class also reports E0402 "`files_here` has no member named `files`", pointing away from the real
   cause. html5 hit it twice. `html5/repro/embed_cascade/cascade.sharp:17` (real) and `:22` (bogus).
9. **A module-level `const` copying another class's `static const` object is null at run time** (static consts are
   initialised later; a static call or an enum member is fine). `pdf/repro_const_order/src/a_globals.sharp:8`.

## Found by wave 2 (sanitize, mdns, circuit; 2026-12-14)

- **std.net dns_message: a name read from the wire cannot be written back.** The reader escapes a space as `\032` (and
  `\.`, `\\`), the writer writes labels as raw bytes, so a read name grows a backslash per round. `write_name` should
  undo the escapes. `mdns/repro_name_roundtrip/roundtrip.sharp:17`.
- **A package that says `"sharp": "0.7.7"` cannot be built by 0.7.6 even with `-stdlib` of the next library**: the
  version check reads the compiler's number. A development install, or a `-stdlib`-aware check, would let an author
  build against the next library before it is released.
- **hone refuses a settings.json with a UTF-8 byte order mark** ("not JSON ... character with code 239"); Windows
  editors and `Set-Content -Encoding utf8` write one. hone should skip it.
- hone's author flow: `hone add` needs settings.json to exist first (HONE.md does not say); no `hone add` form for a
  linked unpublished package; a package named only in settings.json builds without a lock entry.
- Findings #2 (ternary of literals) and #19 (`expect_true(cond, why)` guessed) were hit again.
- **`hone install` exits 1 after a successful install** when the current folder holds a settings.json that is not
  JSON: it installs, then reads the folder to suggest `hone add`, and that read fails the command. The suggestion
  should never fail an install. Run from `C:\Users`, `hone packages` also prints "Access is denied." seven times.
- `when` is reserved as a lambda parameter name too (circuit).

## Fix next: the word pattern the library itself uses is punished

10. **W1001 "function and class share a name" fires on the trailing-block word pattern** (`event { }` and class
    `event`) that guikit and the plan ask for: ics got it 7 times, terminal needed `@suppress("W1001")` and
    `terminal#table` qualification everywhere because the bare class name becomes unreachable inside the facade.
    Either the pattern is blessed (no warning when the function returns or builds that class) or it is not.
11. **A static function in a subclass with the base's static's signature gets W1041 "hides"**, though statics never
    override. `ics_repro/static_hides_base_static.sharp:9`.
12. **A function with a body cannot be overridden** (E0342; only a bodiless `def f();` can), so a base class cannot
    offer a default implementation. html5 and cli dispatched with `is` instead.
13. **`((string)(string))?` is refused**; the spelling is `(string)(string)?`, and E0101 does not say so.
    `fulltext/probe/nullable_function_type.sharp:8`.
14. **Annotation values must be all positional or all named** (E0983): cli needed `@off("no-shout", "S")` and
    `@takes(2)` as separate annotations instead of extra values.
15. **A block inside call parentheses parses as an array literal**: `run({ ... })` is E0101; only `run() { ... }`
    works, and GETTING_STARTED does not say so. `markdown/repro_block_argument.sharp:11`.
16. **A text block with text on its opening line keeps the continuation lines' indentation**; only a block that
    starts on the next line is de-indented. `cli/exp2/exp2.sharp:18`.

## Missing, small

17. **No bitwise not** (`~`): `x & ~bit` is E0116; written as `x - (x & bit)`. `terminal/probe/bitwise_not.sharp:10`.
18. **Nothing in the standard library answers the terminal's width**; terminal wrote externs
    (GetConsoleScreenBufferInfo / ioctl TIOCGWINSZ). Worth a `console.width()`.
19. **`expect(bool)` has no `should_be`**; `expect(x).should_be_null()` does not exist (expect_true / expect_false /
    expect_null are the way). Fine, but every port guessed the other first.
20. **`new uchar(true)` is ambiguous** (E0503) although the compiler's own help for boxing a bool suggests it;
    `new boolean(true)` works.
21. **`nano_time()` returns a `long` object** needing `.value` (E0410 says so).

## Reserved words that are ordinary domain names

`get`, `set`, `single`, `mod`, `inline`, `base` (even as a parameter), `object`, `is`, `component`, `local`, `when`,
`decimal` (as a function name), `alias` (hit while writing hone's help). Every port renamed something; `get`/`set`/`single`/`component`/`local`/`base` were
the surprises. The errors (E0100/E0101) are clear and suggest a name.

## Facts, not faults, that cost time

- Strings are UTF-8 bytes: every "character before the marker" rule decodes a code point by hand (markdown);
  std.text's unicode answers categories and case mappings.
- Statements inside a trailing block need `;`, and a block inside a block is `event { ... };` (every agent's first
  build).
- A number on the left of `+ " text"` is E0511; an enum too.
- A field and a function cannot share a name (W1001 then E0504).

## Wave 3 (2026-12-14)

From jsonpath (reproductions under the session scratchpad wave3/jsonpath/repro):
- `"$$"` in a plain string literal is ONE dollar sign and `"\$"` is refused (E0114), while text blocks take `\$`;
  `"xa$y"` interpolates `y`. GETTING_STARTED does not say so (only doc/IO_AND_RESILIENCE.md:73 in passing).
  `jsonpath.of("$$")` silently became `"$"`.
- `println(list<json_value>)` prints `null`: list has no useful to_string.
- A regex whose pattern starts with `(*UTF)` goes through std regex's own compiler first, which throws a
  parse_exception before PCRE2 takes it: one exception (~2 us) per new regex.
- `single` reserved (known).

From barcode (reproductions under the session scratchpad wave3/barcode/repro):
- `f(path: string)` beside `f(target: file)`: `f("x")` is E0503 "2 functions fit (a text literal) equally well", so a
  library cannot offer both a path and a file form (barcode takes a path; qrcode takes a file: inconsistent).
- A literal `$` followed by a letter: `"$A"` interpolates (E0400), `"\$A"` was E0114 (`"$$A"` did give `$A`).
  FIXED 2026-12-14: `\$` is an escape in every string.
- Known again: `single` reserved; `"" + an _int8` appends a character; a lambda inside call parentheses.

From big_decimal (reproductions under the session scratchpad wave3/big_decimal):
- THE BUILD CACHE IGNORES A CHANGED @embed FILE: change the embedded file, rebuild, the program still holds the old
  content until build/ is deleted (repro_embed_cache). The suite's own cache may do the same with embedded data.
- A bare enum value loses to a module-level function of the same name (E0501) even where the parameter's type is that
  enum: a rounding mode cannot be called `floor` (probe/p2.sharp).
- Known again: `*/`-like globs inside `/** */` swallow the rest of the file ("no tests were run" the only sign).
- A library error is reported only in code the program uses: unused library code is unchecked until the full suite.

From sse:
- The comment at stdlib/std/net/http/http_server.sharp:1203 (assigning a quoted text "changes the string it shares")
  does not reproduce on 0.7.8 (locals, fields, method results, split parts; -O and not): stale since immutable strings.
- `new string(_int8[]?, _int64, _int64)` refused (E0506) in test code but accepted in unused library code (same cause
  as above).
