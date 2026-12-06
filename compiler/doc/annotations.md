# Annotations

How annotations work, from the source text to the running program: what the language accepts, what
each stage of the compiler does with it, what the VM and the library do at run time. For using
them, see the standard library's page of `std.reflect#annotation` and GETTING_STARTED.md.

```
annotation ignore on field
annotation json(name: string = "", optional: bool = false)

class user {
    @json("user_name")              name : string = "";
    @json(optional: true) @ignore   nickname : string = "";
}

foreach(field in reflect.of<user>().fields()) {
    if(field.has<ignore>()) { continue; }
    key := field.name;
    with(field.find<json>()) as how { if(how.name != "") { key = how.name; } }
}
```

## 1. The rules

| | |
|---|---|
| an annotation is | a name with constant values. It does nothing by itself: a program reads it back |
| declared | at the top of a file only (`E0124` inside a class or a function), without modifiers (`E0125`) |
| values | `name: type [= default]`. The type is text (`string`), a plain number, `bool` or an enum (`E0988`); a default is a constant (`E0987`) |
| `on` | `class`, `field`, `function`, any of them. No `on` means everywhere. All three is `W1048` |
| used | in front of a class, an interface, an enum, a field of a class or a function. Anything else is `E0123` (the parser) or `E0989` (a variable of a module) |
| values at a use | all by position or all by name, never mixed (`E0983`). By name is how one with a default is skipped |
| the same name in two modules | `@module#name`, as for a class |
| twice on one declaration | `E0982` at compile time, an `illegal_state_exception` at run time |
| under the hood | a class that extends `std.reflect#annotation`, with `const` fields and one constructor |
| nothing else | extends `std.reflect#annotation` or an annotation (`E0989`); an annotation takes no annotations |

Sharp has no default values for parameters and no named arguments. Both exist for `@name(...)`
only, and the compiler resolves them there: a use becomes a `new name(...)` with every value in
its place. `new json("n", true)` written by hand takes every value.

## 2. Through the compiler

| stage | file | what it does |
|---|---|---|
| parser | `frontend/syntax/parser/parse_annotations.sharp` | `annotation` and `on` are words only in their place. Nodes: `N_ANNOTATION_DECL`, `N_ANNOTATION_PLACES`, `N_ANNOTATIONS` (the first child of the declaration it stands in front of), `N_ANNOTATION`, `N_ANNOTATION_VALUE`. E0123 - E0125 |
| after parsing | `backend/annotations/annotation_classes.sharp` | writes the class of every declaration as Sharp text, one unit per file that declares any (`source_unit.annotations_of`), with the file's module and imports. Needs the syntax tree only |
| type names | (unchanged) | the name after `@` is an `N_TYPE_NAME`: it is looked up, and reported when unknown or ambiguous, like every type name |
| after the bodies | `backend/compiler/annotations/annotation_uses.sharp` | reads each declaration (places, values, defaults) and each use: the annotation named, the place, the values in order with the defaults filled in, each a constant. Makes the typed `new` of every use. E0980 - E0989, W1048 |
| usage | `backend/compiler/program/usage/usage.sharp` | what those objects use (the classes, their constructors, enum values, `annotation_lists.put`) is kept with `platform.annotation_init` |
| layout | `backend/finalizer/layout/kept.sharp` | `platform.annotation_init` is a root. `@keep` makes a class, a field or a function a root |
| after layout | `backend/finalizer/annotations_left_out.sharp` | W1049: a function with an annotation that was not kept |
| generation | `backend/finalizer/generation/setup/annotation_parts.sharp` | the body of `platform.annotation_init`: for every kept class, field and function, one call of `annotation_lists.put` per annotation |

What is found where: `sharp_file.annotations[node]` holds the uses in front of the declaration at
that tree node (`annotations_of` in `backend/types/program/annotation_use.sharp`). A class of a
generic instance, a member of one and an instance of a generic function are asked through the
declaration they were made from (`as_written`), so every instance has the annotations of its
blueprint.

## 3. At run time

`platform.srt_init` calls `static_init()`, `tls_init()` and then `annotation_init()`, before
`main`. The compiler fills `annotation_init` the way it fills the other two; it must stay empty
in the library (`E0961`).

A declaration is named by numbers, never by its name, so an obfuscated build behaves the same:

| | kind | a | b |
|---|---|---|---|
| a class | 1 | the class's address | 0 |
| a field | 2 | the address of the class that declares it | its place in that class's field list: the instance fields (those of the classes above first), then the static ones |
| a function | 4 | the function's address | 0 |

The VM (`runtime/interrupts/annotations.cpp`) holds one reference for each: null, or an array of
annotation objects. The tables are allocated the first time something is put in one, and the
collector marks them as roots (`annotations_mark`, called from `mark_roots`). Two calls:

| call | interrupt | |
|---|---|---|
| `reflect_notes(kind, a, b)` | `0x78` | the array, or null |
| `reflect_note(kind, a, b, array)` | `0x79` | put it there (null takes it away) |

The library (`stdlib/std/reflect/annotation.sharp`, `annotation_lists`) does the rest on top of
those two: an array is never changed in place, a change makes a new one, so a reader needs no
lock; changes take one lock.

| on `class_info`, `field_info`, `function_info` | |
|---|---|
| `has<t>()` | is there one |
| `find<t>()` | that one, or null (`get` is a word of the language) |
| `annotations()` | all, in the order they were put on |
| `annotate(note)` | put one on. Refused with an `illegal_state_exception`: one of that annotation is there, the annotation's `on` does not list this kind, or this is part of an annotation |
| `remove<t>()` | take it off; `false` when there was none |

Reading and adding work on private members as on public ones. The values of an annotation are
`const`, which reflection does not write even after `open()`.

## 4. The annotations the compiler acts on

Declared in the standard library (module `std`) as ordinary annotations and known to the compiler
by module and name (`backend/annotations/library_annotations.sharp`). An annotation of the same
name in another module is only an annotation.

| | |
|---|---|
| `@deprecated("reason")` | every use is `W1050`, with the reason. Quiet inside what is deprecated itself and inside the class a deprecated member belongs to |
| `@suppress("W1036")` | that warning is not given from the `@` to the end of the class or function. Several codes go in the one text |
| `@keep` | the class (whole), field or function stays in the executable although nothing uses it |

Nothing here changes the code that is generated for the annotated declaration.

## 5. What is in the executable

An executable holds what the program uses, and an annotation is not a use.

- A field read through `reflects<t>()` (what `json.to<t>` says) is kept, with its annotations.
- A function nothing calls is dropped, and its annotation with it: `W1049`. `@keep`,
  `reflect.of<t>()` of its class, or `-eager` keep it.
- The class of an annotation is kept when any use of it was written, also when every such use
  was dropped.

## 6. Tests

| | |
|---|---|
| `compiler/tests/parse/pass/annotations.sharp`, `trees/annotations.*`, `fail/annotation_misplaced.sharp` | the parser |
| `compiler/tests/backend/pass/annotations.sharp`, `fail/annotations.sharp` | the checks, one line per code |
| `tests/suite/library/annotations.sharp` (group `suite.library.annotations`) | reading, generic classes, inherited fields, changing at run time |
| `tests/stress/annotations` | thousands of classes: compile time, start-up time, memory |

## 7. Not built

- Annotations on parameters, constructors, local variables and variables of a module.
- An annotation value that is an array or another annotation.
- The compiler generating code from annotations (a JSON reader without reflection).
- The start-up code is run for every annotation of the program; nothing is put off until a class
  is first asked.
