---
name: pythonize
description: Make a Sharp API or piece of code read like Python without restricting the language - the hybrid the user wants for every library. Use when asked to "pythonize", "simplify the API", "make it read like Python", "make it easier to use", or when designing a new package's API.
---

# Pythonize: Python's ease, Sharp's power, nothing weird

The user's words (2026-12-13): "the whole point of the language was to write object-oriented programming faster ... have
the libraries and APIs set up like Python, but don't restrict the language ... I have lambda functions, I also have
classes, I also have annotations ... don't avoid classes just because you're trying to make it look like Python. Use
annotations where it makes sense. Really, it's just all about fast, efficient, easy to see, easy to write code without
doing weird stuff. Utilizing the language where you can, making it like Python in other parts." And: approachable
"from both angles, for beginners and experts, for people who want fast, high performance code."

## The rules

1. **The front door is three lines.** A beginner gets a result with one import, one call, one print. Module-level
   functions or static functions on the module's class are the door: `markdown.to_html(text)`, `qrcode.of(text).to_png(file)`,
   `light := new led(17); light.on();`. Every option has a default; nothing has to be configured before the first call.
2. **Read like Python, write in Sharp.** Short names, no `get_` prefixes, questions answer bool, `size()` is a number,
   one name per thing (the library audit rule). A number where the unit is obvious (`sleep(0.5)`) with the typed form
   kept beside it (`sleep(milliseconds(500))`). Named settings as chained calls (`.width(60).plain()`), not option
   objects built by hand and not booleans as parameters (`.plain()`, never `.colors(false)`).
3. **Never hide the language.** Classes for anything with state or identity; annotations where a declaration beats
   code (`@command`, `@json`, `@entity`, `@option`); lambdas and trailing blocks for callbacks and building
   (`button.when_pressed { light.on(); }`, `pdf.document { page { ... } }`); generics for typed collections; `: self`
   chains; enums for choices. Python's shape, not Python's limits.
4. **Two doors, both open.** The easy layer sits on a public, documented lower layer, and the expert can always drop
   down: the pin layer under the devices, the token stream under the HTML renderer, the pdfkit-level canvas under the
   page block. Where speed matters, the lower layer has a fast path: bulk operations in one call, reused buffers, no
   checks inside the hot loop, nothing allocated per iteration. Never remove the expert door to make the beginner door
   prettier, and never make the beginner pay for the expert's options.
5. **No weird stuff.** No `it.` prefixes inside builder blocks when bare words can do it; no enum qualified by its type
   at every call site when an import or an overload makes the bare value work; no builders you must remember to finish
   with `build()`; no `!!` chains in examples (give a default-taking form: `first_or`, `attribute_or`); no magic
   globals; no stringly-typed options where an enum or a method exists; no `new` in the first example when a factory
   reads better (`qrcode.of(...)`, `circuit.led(17)` beside `new led(17)` is fine).
6. **Behaviour and the suite stay as they are.** Pythonizing changes the API, not what the code does. The conformance
   suite stays green; only the API tests change.

## How to do it to existing code

1. Read the README's Use example and the five most-used calls. Write their before / after FIRST, in a scratch file,
   and show it to the user when the change is large or the names are his to choose.
2. Change the API: rename, add defaults, add the module-level door, remove `it.`, make enum values bare, add the
   default-taking forms. Delete the old names - no compatibility leftovers before 1.0 (his rule).
3. Keep the lower layer public and documented; add the fast path where a hot loop exists.
4. Update every doc comment and the README; the Use example must be compiled and run as shown.
5. `sharpc -P . -tests -run` ends in PASS; `hone check` passes; bump the package's patch version; commit, no push.
6. Report: the before / after of the most-used calls, what got shorter, what was deliberately kept and why.

## Smells to look for

- `new x()` as the first line of the first example when a factory would read better
- `it.name(...)` inside a block that could take `name(...)`
- `correction(correction.high)` - the type named twice
- `.colors(false)`, `.sorted(true)` - a boolean where a word is clearer
- `get_x()`, `is_x()` returning something other than bool, `size` as an object
- a required `build()`, `finish()`, `apply()` at the end
- `doc.first("title")!!.text()` in a README
- an options class the user must construct and pass
- a call that cannot be made without first making three other objects
