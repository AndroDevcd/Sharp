# Tests as declarations: `tests "group" { }` and `test "name" { }`

How a Sharp program declares its tests, which builds run them, and what the compiler makes of
them. The library side is `std.testing` (`stdlib/std/testing/testing.sharp`, class `test_run`);
the parser side `frontend/syntax/parser/parse_tests.sharp`; the backend side
`backend/compiler/testing/`.

## 1. The whole thing

```sharp
mod shop.basket_tests;                         // any file; tests/ is the standard place

import (std.testing, shop)

tests "basket" {                               // a group: no parentheses, no `;`
    b : basket;                                // a group's own variable, shared with its tests

    before_each { b = new basket(); }          // set-up: a declaration word inside a group only

    test "a new basket is empty" {             // a test: a sentence
        expect(b.count() == 0);
    }

    tests "three_things" {                     // a nested group: one word, full name basket.three_things
        before_each { b.add(1); b.add(2); b.add(3); }
        test "the total is their sum" { expect(b.total() == 6); }
    }
}

test "prices are never negative" { ... }       // a loose test: the group "basket_tests" (the file's name)
```

```
sharpc -P shop -tests -run                     the project's tests (src/ and tests/ together)
sharpc -tests a.sharp b.sharp -o t             the tests declared in the files named
sharpc -P shop                                 the PROGRAM: every declaration is left out
```

There is no `main`: a tests build starts at an entry point the compiler
writes, runs every group and test of the build in a fixed order (section 5), prints the summary
and the line `RESULT PASS <name> (<n> tests)` (or `RESULT FAIL ...`), and ends with 0 when every
test passed, 1 otherwise. `<name>` is the output's name without `.exe` and without `_tests`.
`RESULT FAIL <name> (<k> of <n> tests failed)` counts tests only: a `-test-only` name that fits no
group or test (or several) also fails the run, and is said after the count -
`RESULT FAIL shop (0 tests run, none failed: a -test-only name fit no group or test, or several)`.

A test's body is ordinary code: `expect`, `mock<T>()`, `given`, `verify`, `subject<T>()`,
`test_files()`, `note`, `skip_test`, `fail_test` work in it as they always did.

## 2. The words

`test`, `tests`, `before_all`, `before_each`, `after_each` and `after_all` are NOT keywords:

* `test` / `tests` start a declaration only directly in front of a string (`tests "x"`). No other
  Sharp puts a name in front of a string, so `def test(i: int)`, `tests := ...`, `options.tests`
  keep their meaning.
* the four set-up words are declarations only in front of a `{` inside test code. Outside it,
  `before_each { }` is a call of a function of one's own of that name.

A declaration ends with its `}`, like a class: a `;` after it is E0119.

A `test` and a group may have annotations in front of them (`@flaky test "x" { }`, `@slow tests
"import" { }`): those declared `on test`, or with no `on`. The set-up blocks take none (E0123).

## 3. Names

* **A group's name** is one word of letters, digits and `_` (digits may come first). Inside a
  group it is exactly one word; its full name is the parent's, a dot, and the word.
  At the top of a file it may be dotted: `tests "ui.login"` is the group `login` inside the group
  `ui`, which must be declared somewhere in the build (E0942), at the top of a file (E0944), and
  never be a file's group of loose tests (E0943). A group's name is written out: no `$`.
* **A test's name** is a sentence: not empty, no line break or tab, no space at its ends (E0109).
  Dots and ` > ` are fine; `-test-only` splits an address at its FIRST ` > `.
* **A name made while the program runs** (`test "adds $n"`) only for a test in a loop directly in
  a group (table-driven tests), and every test in such a loop needs one (E0117). A computed name
  repeated at run time fails the second test.
* **Nothing is merged**: a full name is declared once in the whole build (E0941 across files,
  E0118 in one block). `basket.prices` and `till.prices` do not clash.
* **The loose tests of a file** (outside every group) make a group named after the file:
  `basket_tests.sharp` gives `basket_tests`; a sign that cannot be in a name becomes `_`. It holds
  only those tests, has no set-up, and stands where the file's first loose test stands.

## 4. Where a declaration may stand

| what | where | otherwise |
|---|---|---|
| `tests "x" { }` | the top of a file; directly in a group | E0104 |
| `test "x" { }` | the top of a file; directly in a group; in a loop (or loops) directly in a group | E0105 |
| `before_all` & co | directly in a group, at most one of each kind per group | E0106, E0118 |
| a dotted group name | the top of a file only | E0108 |
| modifiers in front | never | E0122 |

Not in a class, a function, a lambda, an `if` / `when` / `try`: a test is chosen with
`skip_test("why")` at its start, never with `if`. These are the parser's checks, made in every
build. Inside a group, ordinary statements are allowed - variables, calls, loops: they are the
group's own lines.

## 5. The order, and set-up

1. Files by their paths (`\` read as `/`, compared byte by byte: the same on every system).
2. Within a file, declarations in the order they are written.
3. The roots are the top-level groups with an undotted name and every file's group of loose tests.
4. A group runs its own block (its lines, nested groups and tests where they are written), then the
   top-level groups of other files that name it as their parent, in the same order - all inside
   it, so its `before_each` and `after_all` wrap them all.

`before_all` runs once, late: before the first test under its group that runs, or before the
lines of the first group under it that runs - so a child group's lines see what it set up. It
does not wrap the rest of its own block. `after_all` runs when the group closes, if its
`before_all` ran (or, without one, if any test under it ran). A `before_all` that throws is one
failure; the tests under it are skipped. If a group's own lines throw, the groups of other
files that name it as their parent do not run.

A parent's variables are not visible in another file's `tests "ui.login"`: shared state lives in
a global or a class.

`-test-only` is unchanged: `-test-only ui.login` runs that group and the groups in it, with ui's
set-up around it; `-test-only "basket > a new basket is empty"` one test.

The other groups are only looked into: their lines still run (which groups they hold is only known
by running them, and a name may be the end of a group's, `login`), their tests do not. A group of
another file that names a parent (`tests "ui.login"`) runs its lines after the parent's
`before_all` in such a run too, as in a full one - else `-test-only ui.signup` would run login's
lines against set-up that was never done. So a parent's `before_all` may run in a run that names
none of its tests. A group written inside its parent's block is part of the parent's lines and
does not set the parent's `before_all` off.

## 6. Which builds collect them

| build | the declarations |
|---|---|
| `-tests` (project, or files named) | collected and run; the compiler writes the entry point |
| `-ide` (the editor's check) | collected and analysed - mistakes in test bodies show as you type, and the cross-file checks run - but no entry point; the tests folder is kept; every group and test is listed by its full name in the editor's files (declarations.json `tests`, compiler/doc/ide.md 4.6) |
| any other (`-c` too) | left out as if they were not written: nothing in them is declared, analysed, or kept |

A library's declarations (`-L`, `"extern_lib"`, the standard library) are never collected.

In a tests build **no `main` is called**. The program's own `main` is an ordinary function there
(a test may call it), and nothing is said about it. A `main` in the project's tests folder is never
an entry point, in any build that keeps the folder (`-tests`, `-ide`): it gets W1046, and two of
them are no E0930. Tests may stand in any file that compiles; in a project, a file outside the tests folder
with declarations gets W1047 (once per file) - they run, but belong in `tests/`. Files named on
the command line have no tests folder, and no W1047.

A tests build with no declaration at all is E0933, whatever `main`s it has. A build that is not
a tests build and has no `main` gets E0975 with a note saying how many declarations it left out -
or, in a project whose tests folder holds `.sharp` files (left out before anything is parsed, so
nothing in it is counted), that the tests folder was left out - and the help `build them with -tests`.

A group or test that a library's word makes while a group's lines run - `test_run.group(name,
body)` / `test_run.one(name, body)` - runs inside that group; its place is found from a stack trace.

A library's word that sets something up inside a test and must take it down when the test ends
gives the test a step for its end: `test_run.at_end_of_test { ... }` runs after the test's
`after_each`, passed, failed or skipped, the last one given first (std.testing). That is how the
screen `set_content` puts up (std.guikit.testing) ends with its test - a UI test is an ordinary
`test "..." { }` that calls `set_content`.

## 7. What a declaration becomes

The compiler turns each declaration into calls of `std.testing#test_run`, which runs it straight
away. The targets are looked up in std.testing directly, never through the file's imports.

| written | becomes |
|---|---|
| `tests "g" { B }` in a group | `test_run.group("g", "<file>", <line>, { B })` |
| `test "t" { B }` in a group or loop | `test_run.one("t", "<file>", <line>, { B })` |
| `@flaky(3) test "t" { B }` | `test_run.annotated(new flaky(3)); test_run.one("t", "<file>", <line>, { B })`, in one block: an annotation in front of a test (doc/annotations.md) is handed to the library just before the test, which reads it back with `current_test()`. A group's the same way, before its `group` / `open`: `current_group()` |
| `before_each { B }` | `test_run.add_before({ B })` (`add_after`, `add_before_all`, `add_after_all`) |
| `tests "ui" { B }` at the top | the function `tests@ui`: `test_run.open("ui", f, l); test_run.lines({ B });` |
| `tests "ui.login" { B }` at the top | the function `tests@ui.login`: `test_run.open("login", f, l); test_run.lines({ B });` |
| `test "t" { B }` at the top | the function `test@<file's group>@<line>`: `test_run.one("t", f, l, { B })` |

`<file>` is the path the executable's meta section records - the one a stack trace prints - so the
place an editor is told (`-ide-tests`) opens the file a failure's trace names; `<line>` is the
line of the name. The functions of the top-level declarations cannot be named in Sharp, are in no
module's scope, read well in a stack trace, sdb and a profile, and hold no space, quote or `:`.
Each name is one function's: two loose tests that start on one line are `test@basket@3` and
`test@basket@3.2` (a third `.3`), so `break test@basket@3.2` in sdb finds the second.

The entry, `test_run@entry` (written into std.testing's file), is a straight list of calls. No
declaration can have its name (a group's function is `tests@<name>`, and a group may be called
`entry`). sdb's first stop in a tests build is there, not at a `main` that is in the build:

```
test_run.start();
tests@basket();  test_run.close();
test_run.open("basket_tests", "<file>", 30);  test@basket_tests@30();  test_run.close();
tests@ui();  tests@ui.login();  test_run.close();  test_run.close();
test_run.finish("shop");
```

It is built from the sorted list alone, so two builds give the same bytes. Neither the entry nor
the functions of the declarations are inlined or split by `-O`: their frames are where a
failure's place is found.

If std.testing is missing, or its `test_run` lacks any of `start`, `open`, `lines`, `close`,
`group` and `one` with a file and a line, the four `add_...`, `finish`, that is E0934, once, and
nothing is lowered.

## 8. Coverage

Lines of test code are never program lines. Each function record of the executable says whether
it is test code (compiler/doc/codegen.md 3.7): a test written as a declaration, a
lambda in one, the entry, and every function of a TEST FILE - one in the tests folder, or one that
imports std.testing and is not "really mixed" (it holds the program's `main` - with declarations
beside it or not - or a file of the program that is no test file sees its module). `sdb -coverage` skips test code
and `-coverage-build` does not force it in. A file keeps one record: a file that holds a program
and its tests is the program's, and only its tests are left out.

Which files are test files is settled for all files together (finalizer/layout/kept.sharp,
settle_test_files): every file that imports the testing library starts as one, and becomes the
program's when a file of the program that is not a test file sees its module - repeated until
nothing changes. So `calc.sharp` with `tests "calc"` is the program's when `app.sharp`, which holds
`main` and loose tests, imports it; two files of tests that import each other stay test files.

A library's declarations are never collected, and neither are the `mock<T>()` / `subject<T>()` in
them: no class is written for them in any build.

## 9. The messages

| code | what |
|---|---|
| E0104 - E0109, E0117 - E0119, E0122 | the parser's: placement, names, `;`, modifiers (section 4, `parse_tests.sharp`) |
| E0933 | a tests build with nothing to run |
| E0934 | std.testing missing, or without what the declarations become |
| E0941 | two groups with one full name (the note and help say whether a file's group of loose tests is one of them: that group cannot be a parent) |
| E0942 | a dotted name's parent is declared nowhere |
| E0943 | a dotted name's parent is a file's group of loose tests |
| E0944 | a dotted name's parent is declared only inside another group |
| E0975 | (code generation) no `main` - with a note when a normal build left declarations, or a project's tests folder, out |
| W1046 | a `main` in the tests folder is not called (in any build that keeps the folder) |
| W1047 | tests in the program's sources, outside the tests folder |
