# The first packages: ports of settled libraries

Status: planned 2026-12-13; the nine repositories exist (public, Apache 2.0) and are cloned; no code yet. The first set of packages for the index after `yaml`.

## The rule

One person maintains these, so only things whose specification is frozen are ported: formats with a dated
standard and a conformance suite, or tools whose design is ours and changes only when we choose. Nothing whose
contract belongs to a company (S3, OAuth providers, Excel's behaviour) - those break on someone else's schedule.

Two sources of maintenance: the thing implemented changes (rare, by this rule), or Sharp changes (often, before
1.0). So the count stays small, and every port carries its suite, so that a language change is a red test and
not a report from a user.

What a port is:

- **behaviour one-to-one with the source** on everything that processes information: the same tree for the
  same Markdown, the same bytes for the same QR text, the suite proves it;
- **the API in Sharp's own shape**: method chaining with `: self`, trailing blocks on the word the way guikit
  does it (`qrcode.of(text).size(320).to_png(file)`, `pdf.document { page { ... } }`), annotations where a
  class describes the thing (`@command`), the least words that keep every option reachable;
- **the source's tests ported, not only its code**: the tests are most of the value;
- **a permissive source only** (MIT, BSD, ISC, Apache 2.0, PSF): the notice stays in the package. GPL and LGPL
  are out (a port is a derivative work); MPL is awkward (file-level) and avoided;
- pure-language sources: a library whose engine is C has nothing to port.

Layout and conventions follow `yaml` (github.com/androdevcd/yaml): `mod <name>;` in `src/`, tests in `tests/`
(one group per behaviour with named rows), `settings.json` with description / tags / license, README with
Install and Use, LICENSE, a tag per version, listed in the index by `tools/package.py add`.

## The packages

All under `github.com/androdevcd/<name>`, cloned at `C:\Users\Braxton Nunnally\Documents\Github\<name>`.
The name is the module name and the word after `import`.

| name | what | port of (license) | the suite | shape of the API |
|---|---|---|---|---|
| `markdown` | CommonMark to HTML and to a tree; tables, task lists, footnotes as extensions; fenced blocks reach a handler the caller gives (that is where a diagram renderer plugs in) | markdown-it (MIT); mistune (BSD) for reference | CommonMark `spec.json`, ~650 examples; markdown-it's extension tests | `markdown.to_html(text)`; `doc := markdown.parse(text)`, `doc.headings()`, `doc.links()`; `markdown.render(text) { tables(); task_lists(); on_fence("mermaid") { ... } }` |
| `mustache` | logic-less templates: `{{name}}`, sections `{{#items}}...{{/items}}`, inverted, partials, lambdas; data from a map, a `json_value` or a `@json` class | mustache.js (MIT) | mustache/spec (MIT), the official YAML test files | `mustache.render(text, data)`; `t := mustache.compile(text)`, `t.render(data)`, `t.partial("row", text)` |
| `html5` | an HTML5 parser (the WHATWG algorithm: tokenizer, tree builder, error recovery) and CSS selectors over the tree; serialising back | parse5 (MIT) for the parser, css-select (BSD-2) for selectors | html5lib-tests (MIT): tokenizer and tree-construction files; css-select's own | `doc := html5.parse(text)`; `doc.select("article a[href]")`, `doc.first("title")`, `e.text()`, `e.attribute("href")`, `e.children()`, `doc.to_html()` |
| `qrcode` | QR codes: the ISO 18004 encoder (modes, versions 1-40, error correction, masks); out as PNG, SVG, text blocks for the terminal, or the module matrix | node-qrcode (MIT); python qrcode (BSD) | the ISO vectors; node-qrcode's tests; round trip through a decoder in the tests | `qrcode.of(text).size(320).margin(2).correction(high).to_png(file)` / `.to_svg()` / `.to_text()` / `.modules()` |
| `pdf` | a PDF 1.7 writer: pages, text with the 14 standard fonts and embedded TrueType, lines and shapes, images (PNG, JPEG), links, metadata; no reader | pdfkit (MIT) | pdfkit's tests; files opened by two readers in the checks | `pdf.document { page { text("Hello").at(72, 720).font(helvetica, 12); line(72, 700, 540, 700); image(file).at(72, 400).width(200) } }.save(file)` |
| `ics` | iCalendar (RFC 5545): events, to-dos, alarms, recurrence rules, time zones; read and write | python `ics` (Apache 2.0) and `icalendar` (BSD); ical.js is MPL and not used | the RFC's examples; icalendar's test files; recurrence expansion cases | `ics.calendar { event { title("Standup"); starts(when); lasts(minutes(15)); repeats(weekly).on(monday, wednesday) } }.write(file)`; `ics.parse(text).events()`, `event.occurrences(from, to)` |
| `cli` | command line options and sub commands declared on classes: options, flags, arguments, defaults, help text, completion | click (BSD-3); commander (MIT) | its own, with named rows per parsing rule | `@command("serve") class serve { @option("port", "p") port : _int64 = 8080; @argument folder : string; def run() { ... } }`; `cli.run(args) { command<serve>(); command<build>(); }` |
| `terminal` | tables, progress bars, spinners, trees, panels and styled text for the terminal; widths measured, colours off when not a TTY | rich (MIT): the renderers, not the whole library | its own, rendering to text and comparing | `terminal.table { column("name"); column("size").right(); row("yaml", "12 kB") }.print()`; `p := terminal.progress("Downloading", total)`, `p.advance(n)`, `p.done()` |
| `fulltext` | an in-process full text index: fields with weights, tokenising, stemming, prefix and fuzzy search, ranked results, save and load | minisearch (MIT) | its own | `index := fulltext.index { field("title").weight(2); field("body") }`; `index.add(id, document)`; `index.search("quick fox").prefix().fuzzy(1).hits()` |

Mermaid-style diagrams are NOT a port target: `markdown` gives fenced blocks a handler, and a diagram renderer
would be its own package later, if at all.

## Order

Markdown first (the showcase needs it, the suite is the best), then `mustache` and `html5` (a site tool is
those three), then `cli` and `terminal` (every tool's face), then `qrcode`, `pdf`, `ics`, `fulltext`.

## Each package, the steps

1. `gh repo create androdevcd/<name> --public --license apache-2.0 --description "..."`, clone next to the others.
2. Read the source library and its suite; write down what is ported and what is left out (README, "What is not here").
3. Port the suite first as `tests/` (named rows), then the code until it passes.
4. settings.json with description / tags / license; README; tag v0.1.0; `python tools/package.py add github.com/androdevcd/<name>` in sharp-packages and merge.
5. A release of Sharp runs every official package's suite (release.yml step: fetch each at its tag, run its tests) - to be added when the first two exist.
