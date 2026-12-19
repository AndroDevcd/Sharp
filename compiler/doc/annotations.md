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
| an annotation is | a name with constant values - and functions, which whoever reads it can call. It does nothing by itself: a program reads it back |
| declared | at the top of a file only (`E0124` inside a class or a function), without modifiers (`E0125`) |
| values | `name: type [= default]`. The type is text (`string`), a plain number, `bool`, an enum, a FUNCTION (`check: (request)(bool)`) or a CLASS (`std.reflect#class_info`), or an array of one of those (`string[]`, `(request)(bool)[]`, `class_info[]`; `E0988` for anything else, and for an array that may be null or hold nulls); a default is a constant (`E0987`) |
| a value that is a class | `@database(entities: { user, post })`, `@links_to(shop#user)`: the plain NAME of a class, an interface or an enum - `name`, `module#name`, `outer.inner` - checked where it is written (`E0400` no such name, `E0987` not a class, `E0354` a generic class without its type arguments). At run time the value is the `class_info` of that class (`std.reflect#reflect.of<T>()` is what the compiler makes of it: `class_for`). A generator is handed the class itself, described like any class it writes for (`declared.class_of<x>("value")`, `classes_of<x>`, 6b) |
| a value that is a function | `@guard(signed_in)`: the name of a function that needs no object - one of a module, or a `static` one of a class (an instance function: `E0804`) - of exactly the type declared (`E0410`, saying which parameter or the result differs). Or a lambda written there, `@guard({ r -> r.is_local() })`, which can use only its own parameters (an annotation stands in no function that runs). Anything else is `E0987`. In front of a class or of a member of one, a name is looked up as code inside that class finds it, so a `static` function of the class goes by its plain name (`class_around`). Two names of ONE function are the same value (a use written twice is one annotation); a lambda is the same as nothing but itself |
| a value that is an array | written as any array, in braces: `@tags({ "slow", "net" })`. Its items take the type the DECLARATION names - unlike `{ a, b }` anywhere else, which is an array of whatever its first item is - so `{ 1, 2 }` fits an `long[]` and `{ }` is an array with no items. Each item is a constant (`E0987`) of that type (`E0410`). `new t[] { ... }` is not a constant here. The annotation's field is the array itself: the field is `const`, the items of an array never are |
| `on` | `class`, `interface`, `enum`, `field`, `function`, `param`, `test`, any of them. `class` is classes alone: an interface and an enum are places of their own (`@api ... on interface`). No `on` means everywhere. All seven is `W1048` |
| used | in front of a class, an interface, an enum, a field of a class, a function, a parameter, an `annotation` declaration (what it carries, below), a `test "..." { }` or a group `tests "..." { }`. Anything else is `E0123` (the parser: a local variable, a `before_each` block, the `...` of a C function ...) or `E0989` (a variable of a module). A place the `on` refuses is `E0981` - and is no place to a generator either (`backend/written/annotated/annotated_places.sharp` leaves it out, reading the `on` off the tree), so a generator never has to ask what kind of declaration it was handed |
| on a parameter | `def user(@path("id") id: long)`: of any function with a parameter list that is declared - a function of a class or of a module, a static one, one without a body (an interface's), a constructor. Not of a lambda and not inside a function type. Read by the parameter's PLACE, from 0: `function.parameter(0)!!.find<path>()` (`std.reflect#parameter_info`); the names of parameters are not kept in a program |
| one name, twice | an annotation of one imported module and something else of another may have the same name (`std.json#json`, `std.data#json`): after `@` the annotation is meant (`annotation_of_that_name`), anywhere else the other (`find_in_modules`, `find_in_visible_modules`). What the file's own module declares is found first as ever |
| through an alias | `alias path as part;` makes `@part("id")` the annotation `path`: one annotation under a second name, nothing more (`has<path>()` and `has<part>()` ask the same thing). An alias of anything else after `@` is `E0980` |
| on a test or a group | the place word is `test` for both. Checked like any other use, but not kept for `std.reflect`: the call the test or the group becomes is preceded by `test_run.annotated(new name(...))` for each one, and they are read with `current_test()` / `current_group()` and `has<t>()` / `find<t>()` / `annotations()` (std.testing). A group's annotations are the group's alone: its tests do not have them. `@flaky` is such an annotation, read by std.testing itself (on a group: every test in it is flaky). Only in a build that collects tests; the set-up blocks take none |
| values at a use | all by position or all by name, never mixed (`E0983`). By name is how one with a default is skipped |
| the same name in two modules | `@module#name`, as for a class |
| twice on one declaration | ONE annotation when both say the same thing (the same values, an array item by item) - written twice, carried by two others, or carried and written. With other values: `E0982` at compile time, an `illegal_state_exception` at run time |
| what an annotation carries | `@slow @flaky(2) annotation slow_network on test`: wherever `@slow_network` is, `slow` and `flaky(2)` are too, and what those carry in turn - `has<slow>()` is true as if it were written there. No place word of its own: a carried one must go EVERYWHERE its carrier goes (`E0981`, at the declaration; a carrier without `on` carries only ones without `on`). A circle is `E0990`. Section 5 says how it holds while the program runs |
| under the hood | a class that extends `std.reflect#annotation`, with `const` fields and one constructor |
| nothing else | extends `std.reflect#annotation` or an annotation (`E0989`); what an annotation carries is its declaration's, and is not changed while the program runs |

The defaults and names of an annotation are the annotation's own, resolved where `@name(...)` is
written: a use becomes a `new name(...)` with every value in its place. The class behind it has a
constructor without defaults, so `new json("n", true)` written by hand takes every value.
(Functions have defaults and named arguments of their own: backend.md 7.7.6. A default there is any
expression, worked out when the call runs; an annotation's is a constant.)

## 2. Through the compiler

| stage | file | what it does |
|---|---|---|
| parser | `frontend/syntax/parser/parse_annotations.sharp` | `annotation` and `on` are words only in their place. Nodes: `N_ANNOTATION_DECL`, `N_ANNOTATION_PLACES`, `N_ANNOTATIONS` (the first child of the declaration it stands in front of; the LAST child of a test, a group and an `N_PARAMETER`, whose first children keep their places), `N_ANNOTATION`, `N_ANNOTATION_VALUE`. A parameter's are read in `parse_parameter` (`parse_types.sharp`). E0123 - E0125 |
| after parsing | `backend/annotations/annotation_classes.sharp` | writes the class of every declaration as Sharp text (with `override def same_as(other)`: the same annotation with the same values), one unit per file that declares any (`source_unit.annotations_of`), with the file's module and imports. Needs the syntax tree only |
| type names | (unchanged) | the name after `@` is an `N_TYPE_NAME`: it is looked up, and reported when unknown or ambiguous, like every type name |
| after the bodies | `backend/compiler/annotations/annotation_uses.sharp` | reads each declaration (places, values, defaults) and each use: the annotation named, the place, the values in order with the defaults filled in, each a constant. Makes the typed `new` of every use. Reads what each declaration carries (`read_carried`, `annotation_declaration.carried`), finds circles (`check_circles`), and for every declaration follows what its annotations bring to find one reached twice with other values (`check_brought`, `same_object`). E0980 - E0990, W1048 |
| usage | `backend/compiler/program/usage/usage.sharp` | what those objects use (the classes, their constructors, enum values, `annotation_lists.put`) is kept with `platform.annotation_init` |
| layout | `backend/finalizer/layout/kept.sharp` | `platform.annotation_init` is a root. `@keep` makes a class, a field or a function a root |
| after layout | `backend/finalizer/annotations_left_out.sharp` | W1049: a function with an annotation that was not kept |
| generation | `backend/finalizer/generation/setup/annotation_parts.sharp` | the body of `platform.annotation_init`: for every kept class, field and function, and every parameter of a kept function or constructor, one call of `annotation_lists.put` per annotation (a parameter: kind 16, the function's number, its place; a class, an interface and an enum: the one list of kind 1 - the place is the compiler's and std.reflect's distinction, `place_of_class_kind`, the list the VM's). What an annotation carries is put on the annotation's OWN class (kind 1) |

What is found where: `sharp_file.annotations[node]` holds the uses in front of the declaration at
that tree node (`annotations_of` in `backend/types/program/annotation_use.sharp`; a parameter's
by the parameter's own node, `annotations_of_parameter`). A class of a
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

## 5a. Carried annotations while the program runs

A list in the VM holds what was PUT ON a declaration - written in the source, or handed to
`annotate` - and nothing else. What those carry is never copied in: every read follows it
(`annotation_lists.spread`), from the list of the carrier's own class, where the start-up code put
it. That one decision gives the rest:

| | |
|---|---|
| `has<t>()`, `find<t>()`, `annotations()` | the ones put on, then what they carry, then what those carry; each annotation once |
| `remove<carrier>()` | takes what it carried with it - unless another one still there carries it too, or it was also put on by itself. Nothing is counted: what is left is followed again |
| `remove<carried>()` | when it is there only through a carrier: an `illegal_state_exception` naming the carrier. It goes with its carrier, not alone |
| `annotate(new carrier())` | brings what it carries, as `@carrier` does |
| `annotate(note)`, the annotation already there | with the same values (`same_as`): nothing changes when it was put on, and it is put on beside its carrier when it was only carried (so it stays when the carrier goes). With other values - its own, or of one it carries: an `illegal_state_exception` |
| a circle | cannot be made: it does not compile (`E0990`), and `annotate` on an annotation's class is refused. `spread` ends where it meets an annotation a second time all the same |
| `note.carries()` | what one annotation carries, as written |
| std.testing | a test's and a group's annotations are such a list of their own, read with the same functions (`find_among`, `fits`, `take_from`): `@slow_network` on a test makes it flaky through the `flaky(2)` it carries |

## 6. Tests

| | |
|---|---|
| `compiler/tests/parse/pass/annotations.sharp`, `trees/annotations.*`, `fail/annotation_misplaced.sharp` | the parser |
| `compiler/tests/backend/pass/annotations.sharp`, `fail/annotations.sharp` | the checks, one line per code |
| `compiler/tests/backend/fail/annotations_params.sharp` | parameters, array values and aliases: what is refused |
| `compiler/tests/backend/fail/annotations_carried.sharp` | what an annotation carries, circles, twice with other values |
| `compiler/tests/backend/fail/annotations_functions.sharp`, `tests/suite/library/annotation_functions.sharp` | a value that is a function: what is refused; read back and called |
| `compiler/tests/backend/fail/annotations_classes.sharp`, `tests/suite/library/generate/classes.sharp`, `classes_kit.sharp` | a value that is a class: what is refused; read back; a generator handed the classes (also two that name each other) |
| `tests/suite/library/generate/checked.sharp`, `checked_kit.sharp` | a generator reads every detail of the functions written, and the code it writes calls them |
| `tests/suite/library/annotations.sharp` (group `suite.library.annotations`) | reading, generic classes, inherited fields, changing at run time |
| `tests/stress/annotations` | thousands of classes: compile time, start-up time, memory |

## 6a. Functions and generators

A generator (std.generate) runs while the program is being compiled, in a program of its own that
does not have the program's functions - and could not call them if it had. So in the MIRROR a
generator reads annotations from (`backend/written/generators/library_generators.sharp`), a value
that is a function is replaced by a stand-in: a lambda of as many parameters that throws, and an
empty array for an array of functions (`values_without_functions`). Beside it the compiler hands
over a DESCRIPTION of each function written (`function_described`, one `.wrote(...)` each): the
name is looked up as the compiler looks it up there (`function_named_by`: the annotated class,
then what the file sees; `module#name`, `class.name`).

| on `declared`, `declared_field`, `declared_function`, `declared_parameter` | |
|---|---|
| `function_of<x>("value")` | the `written_function` of that value of the annotation `x`; null when none |
| `functions_of<x>("value")` | for an array of functions: every item, in order |
| `written<x>("value")`, `written_all<x>("value")` | the same, as source that names it (`reference()`) |

| `written_function` | |
|---|---|
| `text` | the value as written: `signed_in`, `rules.even`, or the whole lambda |
| `full_name` | `shop#shop_server.signed_in`; `""` for a lambda (and for a name that does not exist: the compile reports it) |
| `is_lambda` | |
| `parameters` | each with `name` and `type` (`declared_type`): a named function's as it declares them, a lambda's names as written with the types the annotation declares |
| `result` | a `declared_type`; null for a function that gives nothing |
| `file`, `line` | the function's declaration; for a lambda, where it is written |
| `reference()` | the full name, or the lambda's text: source that names the function from ANY place |

A generator puts `reference()` into the code it writes, where a value of the function's type is
expected - there it is the function again (`std.net.api`'s `@guard`: `server_generator.sharp`).

## 6b. Classes and generators

A class written as a value (`@database(entities: { user, post })`) is handed to a generator as the
whole class, DESCRIBED as the classes it writes for are: `declared` with its fields (types,
annotations), functions, base class, where it is written (`library_generators.sharp`, `class_book`).
In the mirror the value is a stand-in (`std#string`, an empty array) and the compiler hands over the
class's place in the book beside it, `.wrote_class(...)`; the classes they name are described in
turn, until no new one is named - two classes may name each other.

| on `declared`, `declared_field`, `declared_function`, `declared_parameter` | |
|---|---|
| `class_of<x>("value")` | the `declared` of the class written for that value of the annotation `x`; null when none |
| `classes_of<x>("value")` | for an array of classes: every one, in order |

## 7. Not built

- Annotations on constructors themselves (their parameters take them), local variables and
  variables of a module.
- The NAME of a parameter at run time: `parameter_info` has the place and the type.
- An annotation value that is another annotation, or an array of arrays.
- Changing what an annotation carries while the program runs.
- A carrier that hands its own values on to what it carries (`annotation retried(n) = @flaky(n)`).
- The compiler generating code from annotations (a JSON reader without reflection).
- The start-up code is run for every annotation of the program; nothing is put off until a class
  is first asked.
