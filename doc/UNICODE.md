# Unicode and text utilities (std.text)

Sharp strings are UTF-8 byte arrays. This area adds what a language people put a server on needs around that: real Unicode (properties,
normalization, case, segmentation, width), HTML escaping and a context-aware page template, glob patterns, media types, text diff and patch, and
host names with letters from any language. `unicode.version()` says which version of Unicode the tables are.

The Unicode tables and the decoding of UTF-8 are native (in the VM's native library); the rules of words and sentences (UAX #29), the API, the
segmentation loops, the layout helpers, the template, glob, diff, IDNA and Punycode are Sharp.

## Where things are

| What | Class |
|---|---|
| UTF-8 checking, code points, UTF-16 / UTF-32 | `utf8` |
| One code point: category, script, numeric value, width, case | `unicode` |
| Texts: normalization, case, graphemes, words, sentences, width, cut, pad, wrap | `unicode_text` |
| HTML escaping (text, attribute, URL, JavaScript, CSS), references, strip tags | `html` |
| The named character references of HTML | `html_entities` |
| Page template that escapes by context | `html_template` |
| Glob patterns | `glob`, `glob_pattern` |
| Media types: extension table, sniffing | `mime` |
| Text diff, unified format, patch | `text_diff`, `diff_edit` |
| Host names: IDNA (UTS #46 main steps) and Punycode | `idna` |

All in the module `std.text`.

## The native part and the library choice

**Chosen: utf8proc (MIT) plus tables generated from the Unicode Character Database.** utf8proc is one small C file with its data and no
dependencies. It gives the general category, combining class, East Asian width, case mapping and folding, normalization (NFC, NFD, NFKC, NFKD)
and the grapheme cluster rules. What it does not have - scripts, the word and sentence break classes, numeric values and the one-to-many
"special casing" - comes from tables generated from the Unicode data files of the same version (`runtime/third_party/ucd_tables/`). Each
vendored folder has its `LICENSE` and a `VERSION.txt` (source, version, changes).

Considered and not chosen: **ICU** (everything, with locale support, but tens of MB of data - far too big for a VM that runs on small ARM
boards); **libgrapheme** (no normalization or width); **uni-algo** (C++ templates, much larger); **utf8.h / utf8cpp** (UTF-8 only, no tables).

A deviation from utf8proc: it maps U+00DF (ß) to U+1E9E in upper and title case; the standard gives ß no simple mapping, so
`unicode.to_upper(0xDF)` is `0xDF` here (the full mapping "SS" is what `to_upper` of a text uses).

Without the native library (a VM that does not have it, or `native_library.use = false`): `utf8` still works (it is also written in Sharp),
texts of ASCII only are still answered by `unicode_text` (case, width, grapheme count) and `unicode.is_letter` and the like for ASCII; everything else throws
`illegal_state_exception` saying that the native library is needed.

## What each class gives

**utf8.** `is_valid`, `first_invalid`, `code_points` (an `_int64[]`), `code_points_strict`, `code_point_count`, `from_code_points`, `from_code_point`, `scrub`
(ill-formed parts to U+FFFD, the way the Unicode Standard recommends), `size_of_point`, `is_scalar_value`; UTF-16 and UTF-32 both byte orders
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
`escape_css_string`, `escape_css_identifier`, `unescape` / `unescape_attribute` (the Standard's rules, including the old names without the semicolon),
`strip_tags`, `to_text`. **strip_tags is not a sanitizer**: it makes text from markup for a snippet or a log; its result must still be escaped before it is put in a page.

**html_template.** The `{name}` placeholders of `std.text#template`, but each value is escaped for the place its placeholder stands in: between tags, in a comment (dropped), in an attribute with double, single or no quotes,
in a URL attribute (at the start the scheme is checked; in the path percent-encoded; in the query one component), in an event handler or a `<script>` (inside a string: string escapes; elsewhere a JavaScript literal; numbers, booleans
and JSON keep their kind with `put_int` / `put_bool` / `put_json`), in `style` and `<style>` (inside a string: CSS escapes; elsewhere only a safe set of characters). It refuses at construction a placeholder in a tag name,
an attribute name, a JavaScript template literal or an srcset. `contexts()` shows how a template was read. **Where it cannot be sure** (stated in the class comment): it is not a full HTML parser (no tree), a "/" in JavaScript is read as
division (a placeholder inside a regular expression literal is mis-read), character references written by the template inside an event handler are not decoded, and `put_html` / `put_json` are promises of the caller.

**glob.** `?`, `*`, `**` (as a whole segment, with the Bash / gitignore meaning), `[a-z]`, `[!x]`, `{a,b}` (nested), `\` escapes; `matches`, `matches_ignore_case`, `filter`, `escape`, `is_pattern`, and
`glob_pattern` for a pattern used often. No pattern takes exponential time. Malformed patterns throw when read.

**mime.** The common extensions, in both directions; magic-number sniffing of the common formats; `detect(name, bytes)` that combines them the way a server should (content wins over a wrong name, a precise name wins over a container, HTML in a `.txt` stays text);
`essence`, `charset_of`, `with_charset`. A sniffed type is a guess from the first bytes: never use it to decide that an upload is safe to serve as HTML.

**text_diff.** Myers' algorithm on lines (a line carries its line end) or on words; the shortest script; `unified` (any context, `\ No newline at end of file`), `apply` and
`apply_reverse` that verify every hunk exactly and find it again near where it said (like patch's offset). Memory grows with the square of the number of changes: above `text_diff.max_cost` it stops being minimal (one block out, one in) but stays a correct diff.

**idna.** `to_ascii` / `to_unicode`, `punycode_encode` / `punycode_decode` (RFC 3492), `is_single_script`. The mapping step is
UTS #46 in its main steps (case fold, NFKC, ignorable characters dropped, NFC; the deviation characters ß ς and the joiners kept, or mapped with `transitional`), then checks (empty labels, length, hyphens, `xn--` labels must round trip).
**Not** the full UTS #46 table: characters that the table disallows (emoji, most symbols) are not refused, there are no bidi or CONTEXTJ rules, and confusable look-alikes are not detected beyond the mixed-script check.

## Tests

`tests/suite/library/text2/`. The Unicode tests run the official normalization and break test files of the same Unicode version, plus known answers for every function,
hostile text for the HTML escaping and template, and Punycode and domain vectors. Not tested: the ARM builds were only compiled, not run; HTML templates were not checked against a browser.

Words and sentences are the slow part (their rules run in Sharp); everything else runs at native speed.

## Not done

* Locale-specific case, collation (sorting by a language's rules), dictionary segmentation of Thai / CJK, line breaking (UAX #14), bidirectional text (UAX #9), Script_Extensions, character names.
* The full UTS #46 mapping table, bidi and CONTEXTJ checks.
* A real HTML sanitizer (allow-lists), an HTML parser.
* Directory walking for glob (it matches names; `fs_utils.glob` in std.io walks a file system), diff3 / merge, rename detection.
