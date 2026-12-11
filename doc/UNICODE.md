# Unicode and text utilities (std.text)

Sharp strings are UTF-8 byte arrays. This area adds what a language people put a server on needs around that: real Unicode (properties,
normalization, case, segmentation, width), HTML escaping and a context-aware page template, glob patterns, media types, text diff and patch, and
host names with letters from any language. Written 2026-12-10. The tables are Unicode **18.0.0** (`unicode.version()` says so).

All of it is Sharp code except the Unicode tables and the decoding of UTF-8, which are native (the `text` area of the VM's native library, `which`
250 - 299, `runtime/interrupts/native/area_text.cpp`, reached through `stdlib/platform/kernel/native/door_text.sharp`). The rules of words and
sentences (UAX #29), the API, the segmentation loops, the layout helpers, the template, glob, diff, IDNA and Punycode are Sharp.

## Where things are

| What | Class | File |
|---|---|---|
| UTF-8 checking, code points, UTF-16 / UTF-32 | `utf8` | `stdlib/std/text/unicode_utf8.sharp` |
| One code point: category, script, numeric value, width, case | `unicode` | `unicode.sharp` |
| Texts: normalization, case, graphemes, words, sentences, width, cut, pad, wrap | `unicode_text` | `unicode_text.sharp` |
| UAX #29 word and sentence rules on classes | `unicode_boundaries` | `unicode_boundaries.sharp` |
| HTML escaping (text, attribute, URL, JavaScript, CSS), references, strip tags | `html` | `html.sharp` |
| The 2125 named character references | `html_entities` | `html_entities.sharp` (generated) |
| Page template that escapes by context | `html_template` | `html_template.sharp` |
| Glob patterns | `glob`, `glob_pattern` | `glob.sharp` |
| Media types: extension table, sniffing | `mime` | `mime.sharp` |
| Text diff, unified format, patch | `text_diff`, `diff_edit` | `diff.sharp` |
| Host names: IDNA (UTS #46 main steps) and Punycode | `idna` | `idna.sharp` |

All in the module `std.text`.

## The native part and the library choice

**Chosen: utf8proc 2.12.0 (MIT) plus tables generated from the Unicode Character Database.** utf8proc is one C file with its data (`utf8proc.c`,
`utf8proc_data.inc`, `utf8proc.h`; 356 KB of object code with the tables), no dependencies, no allocation beyond `malloc` for one function (`utf8proc_map`)
that the area frees at once. It gives the general category, combining class, East Asian width, simple case mapping, full case folding, normalization (NFC,
NFD, NFKC, NFKD) and the grapheme cluster rules of Unicode 18 (emoji sequences, Indic conjuncts). What it does not have - scripts, the word and sentence break
classes, numeric values and the one-to-many "special casing" - comes from `runtime/third_party/ucd_tables/` (`generate.py` reads Scripts.txt,
WordBreakProperty.txt, SentenceBreakProperty.txt, emoji-data.txt, DerivedNumericValues.txt and SpecialCasing.txt of the same version; 98 KB of object code).
The area file itself is 21 KB. Together about 475 KB on top of the 8.8 MB VM.

Considered and not chosen:

* **ICU** (Unicode licence, permissive): everything, with locale support, but tens of MB of data and a build system of its own; far too big for a VM that runs on small ARM boards.
* **libgrapheme** (ISC): small and has grapheme, word, sentence, line break and case - but no normalization or width;
  words and sentences would have needed the same tables as here anyway (I did not measure it).
* **uni-algo** (MIT / public domain, C++ header-only): normalization, case, segmentation; C++ templates and a much larger object than utf8proc (not measured here).
* **utf8.h / utf8cpp** (public domain / Boost): UTF-8 handling only, no tables.

Licences: utf8proc is MIT, its data is the Unicode Licence V3, the generated tables are Unicode data (Unicode Licence V3), the named references of HTML are the
WHATWG's `entities.json` (CC BY 4.0 for the data; only names and code points are used). Source, `LICENSE` and `VERSION.txt` (url, version, sha256, changes) are in each folder.
Two changes were made to utf8proc and are listed in its `VERSION.txt`: `utf8proc_data.c` is renamed `.inc` (the build compiles every `.c` file by itself and the data is not a translation unit),
and `UTF8PROC_STATIC` is defined in the header (no `dllimport` on Windows).

The native functions (numbers `which`): 250 present, 251 UTF-8 check, 252 decode, 253 encode, 254 properties of a code point, 255 simple case, 256 normalize,
257 grapheme boundaries, 258 full case mapping of many, 259 classes of many code points (word break, sentence break, script, category, width, all), 260 / 261 numeric value,
262 full case of one, 263 script name, 264 version. Each is documented at the top of `area_text.cpp`.

A deviation from utf8proc that the tests found: it maps U+00DF (ß) to U+1E9E in upper and title case; the standard's UnicodeData.txt gives ß no simple mapping, so
`unicode.to_upper(0xDF)` is `0xDF` here (the full mapping "SS" is what `to_upper` of a text uses).

Without the native library (a VM that does not have the area, or `native_library.use = false`): `utf8` still works (decode, encode, validate are also written in Sharp and the tests compare the two),
texts of ASCII only are still answered by `unicode_text` (case, width, grapheme count) and `unicode.is_letter` and the like for ASCII; everything else throws
`illegal_state_exception` saying that the native library is needed.

## What each class gives

**utf8.** `is_valid`, `first_invalid`, `code_points` (an `_int64[]`), `code_points_strict`, `code_point_count`, `from_code_points`, `from_code_point`, `scrub`
(ill-formed parts to U+FFFD, one per "maximal subpart" as in Unicode 3.9 - the Standard's own example is a test), `size_of_point`, `is_scalar_value`; UTF-16 and UTF-32 both byte orders
(`to_utf16`, `from_utf16`, `utf16_units`, `from_utf16_units`, `to_utf32`, `from_utf32`, each with `_strict` where it matters). Overlong forms, surrogates, values above U+10FFFF and
cut-short sequences are refused.

**unicode.** `category` / `category_name` ("Lu"), `is_letter`, `is_upper`, `is_lower`, `is_digit`, `is_number`, `is_punctuation`, `is_symbol`, `is_space`, `is_mark`, `is_control`...,
`script` (one script per code point; no Script_Extensions), `numeric_value`, `digit_value`, `width` (0, 1, 2) and `is_ambiguous_width`, `combining_class`, `is_default_ignorable`,
`is_mirrored`, simple `to_upper` / `to_lower` / `to_title`, `version`.

**unicode_text.** `nfc`, `nfd`, `nfkc`, `nfkd`, `normalize`, `is_normalized`, `equivalent`, `compatibly_equivalent`, `remove_marks`; `to_upper`, `to_lower` (final sigma),
`to_title` (by words), `case_fold`, `caseless_equals`, `search_key`; `graphemes`, `grapheme_count`, `grapheme_offsets`, `slice_graphemes`, `truncate_graphemes`, `reverse_graphemes`;
`words`, `word_tokens`, `word_count`, `sentences`; `display_width`, `display_width_east_asian`, `truncate_width` (with an ellipsis), `repeat`, `pad_left`, `pad_right`, `center`, `wrap`, `fill`.
Locale-neutral: no Turkish i, no Lithuanian rules, no collation, no dictionary word breaks for Thai / CJK (those scripts are cut by the default rules).
Display width: the widest code point of a grapheme cluster, emoji presentation (U+FE0F) and flags as two columns, controls and marks zero.

**html.** `escape_text`, `escape_attribute`, `escape_attribute_unquoted`, `escape_url_component`, `escape_url`, `unescape_url_component`, `safe_url`, `escape_javascript`, `javascript_string`,
`escape_css_string`, `escape_css_identifier`, `unescape` / `unescape_attribute` (the Standard's rules, including the old names without the semicolon and the Windows-1252 numbers),
`strip_tags`, `to_text`. **strip_tags is not a sanitizer**: it makes text from markup for a snippet or a log; its result must still be escaped before it is put in a page. It repeats until nothing is left that looks like a tag.

**html_template.** The `{name}` placeholders of `std.text#template`, but each value is escaped for the place its placeholder stands in: between tags, in a comment (dropped), in an attribute with double, single or no quotes,
in a URL attribute (at the start the scheme is checked; in the path percent-encoded; in the query one component), in an event handler or a `<script>` (inside a string: string escapes; elsewhere a JavaScript literal; numbers, booleans
and JSON keep their kind with `put_int` / `put_bool` / `put_json`), in `style` and `<style>` (inside a string: CSS escapes; elsewhere only a safe set of characters). It refuses at construction a placeholder in a tag name,
an attribute name, a JavaScript template literal or an srcset. `contexts()` shows how a template was read. **Where it cannot be sure** (stated in the file's header): it is not a full HTML parser (no tree), a "/" in JavaScript is read as
division (a placeholder inside a regular expression literal is mis-read), character references written by the template inside an event handler are not decoded, and `put_html` / `put_json` are promises of the caller.

**glob.** `?`, `*`, `**` (as a whole segment, with the Bash / gitignore meaning), `[a-z]`, `[!x]`, `{a,b}` (nested, up to 4096 alternatives), `\` escapes; `matches`, `matches_ignore_case`, `filter`, `escape`, `is_pattern`, and
`glob_pattern` for a pattern used often. Matching is a table walk: O(text x pattern), no pattern takes exponential time (tested). Malformed patterns throw when read.

**mime.** About 150 extensions, in both directions; magic-number sniffing of about 40 formats; `detect(name, bytes)` that combines them the way a server should (content wins over a wrong name, a precise name wins over a container, HTML in a `.txt` stays text);
`essence`, `charset_of`, `with_charset`. A sniffed type is a guess from the first bytes: never use it to decide that an upload is safe to serve as HTML.

**text_diff.** Myers' O(ND) algorithm on lines (a line carries its line end) or on words; the shortest script (checked against a plain LCS table on random texts); `unified` (any context, `\ No newline at end of file`), `apply` and
`apply_reverse` that verify every hunk exactly and find it again near where it said (like patch's offset). Memory grows with the square of the number of changes: above `text_diff.max_cost` (2000) it stops being minimal (one block out, one in) but stays a correct diff.

**idna.** `to_ascii` / `to_unicode`, `punycode_encode` / `punycode_decode` (RFC 3492; all the sample strings of section 7.1 pass, with expected values from Python's punycode codec), `is_single_script`. The mapping step is
UTS #46 in its main steps (case fold, NFKC, ignorable characters dropped, NFC; the deviation characters ß ς and the joiners kept, or mapped with `transitional`), then checks (empty labels, length, hyphens, `xn--` labels must round trip).
**Not** the full UTS #46 table: characters that the table disallows (emoji, most symbols) are not refused, there are no bidi or CONTEXTJ rules, and confusable look-alikes are not detected beyond the mixed-script check.

## Tests

`tests/suite/library/text2/`, run with `rt.py`; 181 tests (many assertions and thousands of data rows each):

* `unicode_official.sharp` + `unicode_data.sharp` (generated by `generate_unicode_data.py` from the Unicode 18.0.0 files; nothing from Python's older unicodedata): NormalizationTest.txt (Parts 0, 2 and 3 whole, Part 1 every seventh row; every column of every row), GraphemeBreakTest.txt, WordBreakTest.txt and SentenceBreakTest.txt (every line), CaseFolding.txt (C and F), SpecialCasing.txt, every simple case mapping and a sample of letters that must not map, a sample of categories, scripts, numeric values and widths.
* `unicode_basics.sharp`: the UTF-8 matrix (well-formed, overlong, surrogates, too large, cut short, stray, the Standard's replacement example) each checked with the native area and in Sharp, random bytes native against Sharp, UTF-16 / UTF-32, behaviour without the native library, four threads using the tables at once.
* `unicode_api.sharp`: known answers for every function (ß, final sigma, İ, flags, family emoji, Hangul, Devanagari, widths, truncation, padding, wrapping).
* `html_escaping.sharp`, `html_template_tests.sharp`: every context, malformed references, round trips on random hostile text, "no value however hostile adds a tag".
* `glob_tests.sharp` (matrices, escapes, errors, many stars on a long text), `mime_tests.sharp` (extensions both ways, every signature, random bytes never throw), `diff_tests.sharp` (minimality against an LCS table, diff then patch and reverse on random edits, offsets, errors), `idna_tests.sharp` (Punycode vectors, domain vectors from Python's idna codec, checks).

Not tested: the ARM builds were only compiled (`crosscheck.py`), not run; the Unicode data files are samples, not the whole of UnicodeData.txt (the official break and normalization tests are complete); HTML templates were not
checked against a browser; no test has the Windows-only or Linux-only behaviour of the native library switched off by the VM itself.

## Numbers (Windows x64, this machine; 77 KB of mixed ASCII / accented / CJK / emoji text)

| | time |
|---|---|
| decode to code points, native / Sharp | 0.49 ms / 0.46 ms (the allocation of the 520 KB result dominates; native is no faster) |
| validate, native / Sharp | 0.12 ms / 0.21 ms |
| NFC / NFD / case_fold | 1.5 / 1.0 / 1.0 ms |
| to_upper / to_lower | 1.4 ms |
| grapheme_count / display_width | 0.76 / 2.8 ms |
| words / sentences (the rules are Sharp) | 14 / 4 ms |
| 5000-line diff with 50 changed lines | 3.2 ms |
| glob match, one pattern with braces and `**` | 4 us |
| idna `to_ascii` of one name | 10 us |

Words are the slow one (5 MB/s) because the rules run in Sharp over arrays; if that matters the loop of `unicode_boundaries.word_breaks` is the thing to move into the area.

## Not done

* Locale-specific case, collation (sorting by a language's rules), dictionary segmentation of Thai / CJK, line breaking (UAX #14), bidirectional text (UAX #9), Script_Extensions, character names.
* The full UTS #46 mapping table, bidi and CONTEXTJ checks.
* A real HTML sanitizer (allow-lists), an HTML parser.
* Directory walking for glob (it matches names; a `files.glob` can be written on top), diff3 / merge, rename detection.
