# Change List
This file contains all the various changes made to sharp. 
For each stable build of sharp pushed to master there will be a corresponding version.

Backwards Compatibility:
For backwards compatibility support only the version posted below each release is the guaranteed supported version and above,
any other versions below that is considered deprecated and no longer supported. Backwards compatibility is only in reference
to the ability to run older code that has been compiled by the older framework and can be successfully ran on the new system
Any other compatibility issues/changes will be otherwise noted in the release notes specifically.

A RUNNING LIST. The first section below, "Current development", is written as the work goes: every
change to the language, the compiler, the virtual machine, the standard library or the tools gets
its line there on the day it is made. On release day that section is renamed to the version being
released (`##### Version 0.5.15 (<date>)`, with the version lines at its end) and a new, empty
"Current development" is put above it. `build-scripts/release.sh` refuses to build a release whose
version has no section here, or while "Current development" still holds lines.

##### Current development (not released)
    Since 0.5.14. In the sources: compiler 0.5.44, runtime 4.0.19r19.

    # Code coverage (0.5.42, VM 4.0.19, sdb 0.2.0, CLion plugin 0.5.11)
        * `sharpc -P shop -tests -coverage` builds the tests, runs them, and says which lines of
          the program's OWN files ran:
              coverage: 56.2% of lines (9 of 16) in 1 file
                  src/till.sharp   56.2%   9 of 16    not run: 19, 27, 30, 36-43
          The standard library, tests and the classes written for mock<t>() / subject<t>()
          are not counted. Works for a build of single files too
        * 0.5.43 (sdb 0.2.1, plugin 0.5.12): a folder the project adds with "extern_lib" or -L
          COUNTS. It is the programmer's own code kept beside the project (a `common` folder
          two programs share) and often most of what the tests test; in 0.5.42 it was taken
          for a library and left out, so such a project's report showed its `main` alone. The
          report names those files from the project's folder: `../common/util/logger.sharp`
        * `-coverage-min 80%` (or `80`): the run ends with exit code 1 under that percentage
        * The report folder (`coverage`; a project: `build/coverage`; `-coverage-out <folder>`):
          `lcov.info` (Codecov, Coveralls, genhtml, editors), `cobertura.xml` (GitLab, Jenkins,
          Azure DevOps, Codecov, Coveralls), and pages - `index.html`, with every file's source
          in green and red
        * The run is sdb's: `sdb -coverage <program>` runs a program without a prompt and counts
          the instructions it already sees. The plain `sharp` holds none of it and is no slower.
          Coverage runs on the interpreter, so it is slower than an ordinary run
        * 0.5.44: the line `class logger {` no longer shows as "not run" in a class that is only
          ever made with a constructor it writes. That line stood for the constructor without
          parameters the compiler adds, which a coverage build kept although nothing used it;
          it is nobody's code and is kept only when something makes an object with it
        * A coverage build keeps EVERY function of the program's own files (`-coverage`, or
          `-coverage-build` for the build alone): code no test reaches is in the program and
          counts as not run. A coverage run of an ordinary build says its number may be too high
        * The executable says whose each source file is (the program's, a test's, a library's,
          the compiler's): program file version 6. The VM reads 5 and 6; a program built by
          this compiler does not run on an older VM
        * CLion plugin 0.5.11: "Run with Sharp Coverage" in the menu of the green arrows of a
          test file, and "Measure coverage" in a Sharp run configuration. The "SHARP COVERAGE"
          panel lists the files with their percentages and the lines not run, the least
          covered first; a double click opens the file at its first line that did not run. In
          the editor a green or a red bar stands beside every line with code. Buttons: run
          again, the report's pages in the browser, hide the bars
        * Not there yet: branches, which test ran a line

    # The compiler
        * E0715, A NEW RULE THAT CAN REFUSE CODE THAT COMPILED: an injected field or variable
          (`inject pay : gateway;`) is never assigned - not in a constructor of its class,
          not in another function, not from outside; a field, a static field, a global or a
          local alike. Its value is the component's. (The assignment used to compile and
          win: the definition's object was made for nothing, and a test's
          `subject<...>()` had its mock overwritten by the constructor.) Changing the object
          the field holds (`pay.limit = 5`) is as fine as ever
        * The standard library to build with is named outright: `-stdlib <folder>` on the command
          line, `"standard_library"` in settings.json. Without either, the installed one is used
        * `-L` and `"extern_lib"` only ADD libraries. Two standard libraries is one clear error
        * E0962 (no standard library in the compile) says how to name it: `-stdlib`
        * A program starts at the `main` in its OWN files. The `main` of a library it is built
          with (`-L`, `"extern_lib"`) is an ordinary function - so a project can pull another
          program in to test it, even when both are `mod main; def main(args: string[])`: both
          stay in the program, the library's code still calls the library's `main`
        * E0931: the program has no `main` of its own and a library has one (it used to start
          at the library's)

    # The virtual machine
        * Fixed: a fiber that was continued once went on for a few instructions after it asked to
          switch out again (a delay, a lock), so a value read right after a delay could be read
          too early. Only with the JIT and compiled callers on the stack (4.0.15)
        * A new call for the library: does the program's output go to a console that shows colours
          (not a file or a pipe; not with NO_COLOR set; turns the codes on in a Windows console)

    # The standard library
        * std.system: `subprocess.run(program, arguments, vm_options)` - options for the `sharp`
          that runs the program (`{ "-mem", "64mb" }`, `{ "-nojit" }`)

    # GUI (std.guikit)
        * `lazy_row { }`: the lazy list sideways, with the same `item { }` and `items(n) { }`
        * `scroll_state()`: a handle on a lazy list's position - `lazy_column(where) { }`, then
          `where.scroll_to(n)` or `where.animate_scroll_to(n)`

    # Testing
        * A group's name is one word (letters, digits, _); a group inside a group is named with
          dots: `-test-only shop.basket` runs that group and every group inside it
        * A `-test-only` name that fits nothing is a failure, and the summary says when only a
          part of the tests was run
        * `expect_throws` no longer passes on the wrong kind of exception that says nothing
        * In a console, `ok` is green, `FAIL` red and `skip` yellow; plain in a file, a pipe, with
          NO_COLOR and in the IDE's test view

    # Compiler (fixes found after the lines above)
        * A mistake in a component definition of another file no longer makes a `get<t>()` of
          what it provides an internal error (E0991, "no type, and no message says why")
        * E0903 tells two types of the same name apart: a definition that provides another
          module's `clock` is shown with both modules (`std.time#clock`, `common#clock`)
        * `single { replaceable<t>() { ... } }` works: the compiler has the library keep the one
          object, so a test's stand-in takes its place for that test and the real one is back
          after it (a plain `single` kept whatever it made first, for good)
        * `provide<clock> { ... }` written without its `()` is one clear error (E0101, "expected
          `()` after `provide<clock>`") instead of "expected a value, found `return`" and the
          errors that followed it
        * For an editor (`-ide`; the console prints none of it): a diagnostic carries the repair
          the compiler is certain of (`fixes`: a misspelt name with a suggestion, a missing `;`,
          a missing `()`); declarations.json lists the components' `definitions` and marks a
          function without a body `abstract`; a bodies file lists the component `requests`
          (which definition each `get` / `inject` / `provide` means) and the names used inside
          `single { }` / `factory { }`
        * `unsaved.txt` in the `-ide` folder: the editor's text of a file is checked in place of
          the file on disk, before it is saved
        * W1001 is no longer given for a member of an OBJECT that has the name of a class of
          its module (`a_file.path`, `today.day_of_week()`, `names.iterator()`): it is reached
          through the object, where no class can be meant. A STATIC member with such a name
          still gets it. Where the plain name inside the class is the field and the class was
          meant, the error (E0402) now says so and how to name the class
        * the bodies of the standard library are analysed only when the program needs them, in
          place of all of them in every build (when the library's folder is given with `-stdlib`
          or in a project). The executable is the same bytes; a small program builds in about a
          third of the time. What the program writes is checked in full as before; a mistake
          inside the library shows only in code the program uses. `-nolazylib` (short: `-nlzb`)
          checks all of the library as before; so do `-wlib`, `-eager` and `-analysis-stats`

    # Standard library and testing (after the lines above)
        * ONE word for a definition a test can replace: `replaceable<t>() { ... }`, in a `single`
          and in a `factory` alike
        * `expect(condition)` checks a yes / no at once: `expect(a == b);`. With words of your
          own: `expect(a == b, "the same object");`, `expect_false(a == b, "...")`
        * `expect_true` and `expect_false` take a `bool` (a number still works: not 0 / 0)
        * 21 of the library's 100 hidden warnings are gone (`-wlib` shows them): statements that
          were never reached, casts that did nothing, `?.` on a value that is never null. Nothing
          behaves differently

    # NOT compatible (after the lines above)
        * `replaceable_single` is gone: write `single { replaceable<t>() { ... } }`
        * `expect(a == b).should_be(1)` no longer compiles (`expect` of a yes / no gives nothing
          back): write `expect(a == b);`, and `expect_false(a == b);` for `.should_be(0)`
        * `expect(a == b);` by itself used to check NOTHING; it is a check now, and fails when
          the condition does not hold
        * A program that calls a `private` or `protected` function, constructor or setter
          from where a field declared that way could not be used no longer compiles (it got
          the warning W1022): make the member `public`, or call a public one
        * A program that assigns a `const` (W1021 before), or builds an array of non-null
          items with an item that may be null (W1026 before), no longer compiles
        * Neither does one that passes a function with an unsafe result (W1029 before) or
          makes an object of a class with a body-less function (W1033 before)

    # The language (after the lines above)
        * `: self` as the result of a function: it returns the object it was called on, and a
          call has the type of that object. Settings then chain in any order through a class
          and the classes below it, written once:
              class thing { def at(x: decimal) : self { ...; return self; } }
              class flock base thing { def spread(by: decimal) : self { ...; return self; } }
              new flock().at(3).spread(9);
          For a function of a class or an interface that is called on an object (E0347
          otherwise); it may return only `self`, or what another `: self` function gives on
          the same object (E0428). An override of a `: self` function says `: self` too
        * `private` and `protected` mean what they say on a FUNCTION, a CONSTRUCTOR and a
          SETTER, as they always did on a field: using one from outside is an error (E0700,
          E0701; `local` on a function of a module: E0702). It was only a warning (W1022),
          because the first compiler made every function public. `public` is what a
          declaration is when it says nothing - no more
        * A private setter is checked for `+=`, `-=` ... and `++` / `--` too (only `=` was)
        * `const` means it: giving a `const` variable, field or global a new value is an error
          (E0714; it was the warning W1021, and for a field or global with a value the
          assignment was quietly lost). The variable is const, not the object it holds:
          `const p : point = ...; p.x = 4;` is fine, `p = other;` is not. A `const` field
          declared without a value is still given one in a constructor or `init`
        * An item that may be null cannot go into a new array whose items cannot be null:
          `{ sure, maybe }` and `new node[] { sure, maybe }` are an error (E0721, as
          `nodes[1] = maybe;` always was; it was the warning W1026). Write `maybe!!` when it
          is certainly there
        * A function passed as an argument must return what the parameter's function type
          gives back, or something safe to read as that: the same class, a class below it,
          a class that has the interface, `t` where `t?` is wanted - or anything at all when
          nothing is wanted. Otherwise it is an error (E0810). Only the parameters were
          compared before (warning W1029), and a function returning a number where a string
          was wanted crashed the program
        * An object of a class that still has a function without a body cannot be made
          (E0519; it was the warning W1033, and the program stopped when the function was
          called). No word marks such a class: make an object of a class below it that
          writes the function, or take the function out

    # Standard library (after the lines above)
        * `subject<t>(...)` (std.testing): the class under test, made by its own constructor - the
          arguments are the constructor's - with EVERY FIELD IT INJECTS A MOCK of its own.
          `desk := subject<checkout>("EUR");  given { desk.gateway.charge(30); }.returns(true);`
          Nothing else is written: no interface for each class, no `mock<...>()` for each
          field, no `provide`, no `replaceable` in the component. Each subject and each field
          has its own mock (the field is the handle); `mocked<t>(subject)` reaches a field
          the test cannot name. A class made the ordinary way is filled from the component
          as ever. `examples/testing/subject`
        * A `private inject` field of a subject is mocked like any other. The test cannot name
          it, so it asks the subject: `mocked<t>(subject)` by the type, and - when the subject
          has two fields of that type - `mocked<t>(subject, "field")` by the field's name (a
          name it has no mocked field of is refused, with the names it has)
        * CLion plugin 0.5.3: `subject<t>(...)` is coloured as the built-in it is and `mocked`,
          `verify_order` as testing words - only where the compiler reads them so: a class
          of the program named `subject` or `mock` (`new subject<int>()`) stays a plain name
        * `mock<t>()` OF A CLASS. t may be an ordinary class now, not only an interface: the
          compiler writes a class below it that stands in for every function code outside
          can call (those of the classes above it too). The object is made WITHOUT the
          class's constructor - fields hold 0 and null, nothing it injects is asked for - and
          none of its bodies run. Not stood in for: `static` functions, operators, the get /
          set of a property. Refused, with the name of what is in the way: a function with
          type parameters of its own
        * `mock<t>()` OF A CLASS OR INTERFACE WITH TYPE PARAMETERS: `mock<store<order>>()`. The
          class written has the same type parameters (`mock_of_store<t> base store<t>`). (An
          interface that EXTENDS one written with type arguments is not followed yet, and says so)
        * `mock<t>()` of a class with A FUNCTION WITHOUT A WRITTEN RESULT TYPE
          (`def total() := count * 2;`): it was refused. The stand-in now takes the result type
          the compiler works out, and answers by its kind: 0, false, "", a number object that
          holds 0, null for a type that may be null; any other object needs a given { }.
          E0716 when the type is one no mock can answer with (a number that may be null, a
          function value)
        * WHICH CLASS A NAME MEANS, for `mock<t>()`, `subject<t>()` and the type of an injected
          field: two modules may each have a `gateway`. It was the first one found anywhere in
          the program. Now it is the one the place that wrote the name means - its own
          module's, else an imported module's - and `mock<shop#gateway>()` names the module
        * `subject<t>()` MOCKS MORE KINDS OF INJECTED FIELD: one that may be null (`gateway?`),
          one written with its module (`shop#gateway`), one with type arguments
          (`store<order>`). They kept their definition before, silently. What still does, by
          rule: a VALUE - a type of the module `std` itself (text, the number classes, `list`,
          `hash_map`), an enum, an array, a function value
        * FIXED, `subject<t>()`: another object of the subject's class made WHILE the subject is
          made (by its constructor, by a field value between its injected fields) could take
          the subject's mocks. A field now says which object asks, and the mocks go to the
          subject alone. The one case that cannot be told apart - such an object made BEFORE
          the subject's first injected field is filled - throws and says what to change
        * THREADS, std.testing: a mock may be called from any thread (every call is written down
          whole, `verify` counts them all); a given { } / verify { } block notes only the calls
          of the thread that runs it, so a call the program makes in the background meanwhile
          is an ordinary call; subjects may be made on several threads at once, each with its
          own mocks; `note(...)` and the stand-ins of `provide<t>()` are safe from any thread
        * CLion plugin 0.5.4: `mock<store<order>>()` and `mock<shop#gateway>()` are coloured as
          the built-in
        * THE CLASSES FOR `mock<t>()` AND `subject<t>()` ARE WRITTEN FROM THE COMPILER'S
          DECLARATIONS, no longer from the text of the source files (compiler
          backend/stand_ins; it was frontend/syntax/tree/mocks.sharp and two more). A file's
          text is not changed any more: `mock<t>()` is a built-in call the analysis answers,
          as `get<t>()` is. What that brings:
            - t is what the name means where it is written, by the compiler's own lookup: an
              alias (`mock<tag>()`), a class inside a class (`mock<outer.inner>()`), modules
            - what is above t is followed with its type arguments: `class label base
              holder<string>`, `interface texts : source<string>` (both were refused or left
              as written)
            - `subject<t>()` of a class with type parameters: `subject<crate<order>>()`
            - a function of a class above, declared in another module, is stood in for with
              the types that module's file means
            - a parameter named like a local of the written class no longer breaks it; a
              `bool` argument is noted as true / false; a result written `_int64?` or
              `bool?` answers null, or the number a given { } says
            - what cannot be written is an ordinary error at the `mock<...>` that asks
              (E0717), with the place of the function in the way; a t that does not exist is
              the one E0301 every unknown type gets
            - the columns of messages on a line with `mock<...>` are the file's own again
          The cost: a program that asks for a mock or a subject has its DECLARATIONS worked
          out twice (the bodies once, as ever). A program that asks for neither is untouched
        * std.testing: AN EXCEPTION A TEST DID NOT EXPECT IS SHOWN, written the way the runtime
          writes an exception nobody caught: "Unhandled exception in this test (most recent
          call last):", the calls, then `its_class: what it said`. It used to be the
          message alone - an empty line for the many exceptions that say nothing themselves
          (an object that was null, a cast that failed). The calls start at the test's own
          lines: what ran the test is left off. The tests after it run as before
        * VM 4.0.18, A CLEAN LIST OF CALLS for an exception (`stack_trace`, and what the runtime
          prints for one nobody caught):
            - a call is `Source "<file>", line <n>, in <function>()` and nothing more. The
              function's address and instruction (`[294] $17`) are gone - sdb and the
              editor's debugger show those
            - the list ENDS AT THE LINE THAT THREW: the calls in which the exception made
              itself (its constructors, `throwable.init`, `vm.get_frame_info`) are left off
            - a function written outside a class is `main#sell()`, not
              `main#__srt_global.sell()`
            - the last line is `illegal_state_exception: the till is closed` - the class
              alone when the exception says nothing (it was `class (message)`, with empty
              brackets). Python and Java end theirs the same way
        * CLion plugin 0.5.5: each call an exception lists in the run console is a link to its line
        * CLion plugin 0.5.13: FROM AN INTERFACE DOWN TO WHAT IMPLEMENTS IT. Arrows in the gutter:
          on an interface, to every class that implements it; on a function of it, to the
          functions that write it; on such a function, back up to the one it implements. The
          same for a class with classes based on it ("overridden in", "overrides"). A click
          goes there; several places open as a list. From the compiler's index, so it reaches
          classes in files that are not open
        * CLion plugin 0.5.10: a check that reported its end twice could end the check after it
          early (since 0.5.7), so two checks could run side by side and the older answer could
          be the one shown. Each check's end now counts for that check only
        * CLion plugin 0.5.9: after "Recompile Sharp Program" the marks in the editor are the new
          run's or none. When that run gave no answer (the compiler did not start, ran out of
          time, wrote nothing) the marks of the run before used to stay, looking like errors
          of the code as it is now; they are taken away, and the panel says why there is no
          answer. A run that started by itself still keeps them, so a hiccup does not make
          every mark blink
        * CLion plugin 0.5.8: "SHARP PROBLEMS", a panel at the bottom that lists every error and
          warning of the last compiler run - of the whole program, not only of the files that
          are open - errors first, each with its file and line. A double click opens the
          place; the side shows the notes and what to do. It follows every run, and comes up
          by itself after "Recompile Sharp Program" found errors or the run failed
        * CLion plugin 0.5.7: "RECOMPILE SHARP PROGRAM", a button in the main toolbar (and the
          Tools menu, where it was "Run Sharp Check Now"): it starts the compiler over on the
          program - a run that is going is ended and forgotten - for when the errors in the
          editor no longer follow the code. Fixed with it: a check that was cancelled before
          it started left the plugin waiting for it for ever, so no check ran again until the
          project was reopened
        * CLion plugin 0.5.6: A GREEN ARROW BESIDE A PROGRAM'S `def main`, as beside a test: Run
          or Debug builds the program the file belongs to and runs it. A project (a folder
          with a settings.json) is built as one; a file in no project is built with its folder
        * std.testing, CAN REFUSE CODE THAT COMPILED: `expect_true` and `expect_false` take a
          `bool` and nothing else. The forms that took a number ("anything but 0", "it must
          be 0") are gone - they were from before the language had `bool`. Write the
          question: `expect_true(count != 0)`
        * `f == g` and `f != g` between two function values are a `bool` (they were an `_int8`,
          which only the number forms of `expect_true` / `expect_false` took)
        * test_files(): `work_again()` is now `stop_failing()` - it turns `fail_writes()` and
          `fail_reads()` off again
        * `mock<t>()` of a number, an enum, an array or a function type: E0717 (it was "no
          class or interface named ...", or an error inside a written file)
        * WHAT DOES NOT CHANGE when a class is mocked: every real object. A class below the
          mocked one that has a function of the same name (without `override`) still only
          stands beside it: called through the upper class it runs the upper body, exactly
          as in a program without the mock. Only the class the compiler wrote is linked as
          an override (compiler backend/postprocessor/inheritance/class_stand_ins.sharp);
          a program with no mock of a class compiles as before, call for call
        * `mock<t>()` becomes `mock_of_t.mock_made()` (it was `new mock_of_t()`), for both kinds;
          a class of the program named `mock` or `subject` is still made with `new`
        * FIXED, VM: "out of memory" with next to nothing alive. Every time an array of objects
          grew (a `list` of strings, of any class), 7/8 of its old bytes stayed counted as in
          use for good; a program that grew lists long enough - reading a file's lines a few
          hundred times - ended in `out_of_memory_exception`. The count is right now
        * `list` doubles its storage when it is full (it grew by a sixteenth: 100,000 elements
          were moved some 150 times over)
        * FASTER, VM: `file.write_text` and `file.read_text` hand the bytes over in one block.
          Writing went through two copies and then to the file a byte at a time: 2 MB took
          27 ms and take 0.4; reading them took 2 ms and takes 0.6
        * `file.append_text` / `append_line` write at the end of the file and no longer read and
          write back all of it: a line added to a 12 KB file took 123 us and takes 7, and the
          cost no longer grows with the file
        * FASTER: `file_stream.read_line` reads the file in blocks of 64 KB and cuts the lines
          out of the block (it asked the C library twice for every line): 245 ns a line to 47.
          A line with a 0 byte in it is no longer cut short there. `position`, `seek`, `skip`,
          `read` and writes after a `read_line` are where the program has read up to
        * FASTER, VM: a call of a C function (`extern "c"`) that hands over no text and no
          struct allocates nothing (every call made two deques: four allocations)
        * FASTER: the VM compares, searches, hashes and changes the case of a text's bytes
          (interrupts 0x70 to 0x74; runtime interrupts/text_bytes.cpp): string `==`,
          `io_strings.equals`, `index_of`, `index_of_text`, `contains`, `string.find`,
          `string.hash` (the same numbers as before), `to_upper`, `to_lower`. Looking for a
          word in 1,000 characters took 1,700 ns and takes 50
        * FASTER: the loops of `io_strings` and `string` count in whole numbers, not decimals
          (`slice`, `trim`, `split`, `split_lines`, `starts_with`, `ends_with`, `compare`,
          `replace_char`, `is_int`, `is_number` ...), and `slice` makes no `int` objects for
          its two positions
        * FASTER, VM: a lock (`lock(x) { }`) finds its object in a hash table. It walked a list
          of every object that had ever been locked: 45 ns for the only one, 38,000 ns with
          20,000 others alive, 174,000 ns when each lock was of a new object - now 45 to 140 ns
          whatever else is locked. Coroutines lock their job: 20,000 `launch` went from 75 ms
          to 32, 20,000 `async` + `await` from 79 ms to 48
        * FASTER, VM: after a full collection the free memory is handed out chunk by chunk, the
          emptiest chunks first and in the order of the addresses. A program that had freed
          many old objects ran up to 4.6 times slower for the rest of its run (new objects
          landed all over the heap); it runs as before the collection now, and the pause of
          the collection is no longer
        * FASTER: a number put behind a text (`"key" + i`, `"" + 2.5`) and `io_strings.parse_int`
          are one call of the VM each (interrupts 0x6d, 0x6e, 0x6f; runtime
          interrupts/text_numbers.cpp): about twice as fast, and `parse_int` is exact up to
          18 digits (it counted in decimals)
        * `benchmark/sweep`: twenty small benchmarks and eleven math functions against
          JavaScript, each run for at least five seconds (`bash benchmark/sweep/run.sh`)
        * FIXED: `x as shape?` threw when `x` was null. A cast to a type that may be null now
          gives null for null (an object is still tested); `x as shape` still throws for null
        * NUMBERS THAT MAY BE NULL: `_int64?`, `decimal?`, `bool?` (and the other number types
          with `?`) are types - `count : _int64? = null;`, `found ?: 0`, `found!!`,
          `found == null`, `found == 3` (by value). E0355 is gone. A plain number stays a plain
          number; one that may be null is carried in an object of the library that no program
          can name or reach (std nullable_whole / nullable_decimal, `local` to their file): it
          has no members, is not an `object`, is not cast or tested with `is` (E0726), and
          reflection hands out the number. Not there: arrays of them (`list<_int64?>`)
        * so generic code written with `T?` takes plain numbers: `list<_int64>`, `list<decimal>`,
          `list<bool>` work, with `first_or_null()`, `find { }`, `at_or_null(i)` and the rest
          giving `_int64?`
        * ATOMICS REWRITTEN, WITHOUT LOCKS: `atomic_int`, `atomic_decimal`, `atomic_bool`,
          `atomic_ref<t>` (std.io). `read`, `write`, `exchange` (gives the value from before),
          `compare_and_set`, `update { }`, and for numbers `add`, `subtract`, `increment`,
          `decrement`, `raise_to`, `lower_to` (each gives the NEW value); `toggle` for the bool;
          the operators `++ -- += -= == != < <= > >= = !`. Each is one step of the processor
          through two new VM calls (interrupts 0x6b, 0x6c; runtime interrupts/atomics.cpp), on
          x64 and ARM - no lock is taken
        * REMOVED: `atomic<t>` (it held a number object and was not atomic across `a = a + 1`),
          `atomic_counter` (`atomic_int` takes its place; `fetch_add` is `add(n) - n`), and
          `atomic_ref.value` / `write(block)` (`read`, `write`, `update { }`)
        * `realloc` and `copy` take a `bool[]`
        * `expect(a == b)` shows both sides when it fails (also != < <= > >=, for two numbers,
          two bools or two texts): "expected left == right / left: 2 / right: 3" where it said
          "expected true, but was false". The compiler binds such a call as the library's
          `expect_compared(left, right, operation)`; each side is still worked out once, and
          any other condition is the call it was (compiler: calls/expect_sides.sharp)
        * std.testing `test_network()` covers sockets too, each with a pretend server of its own
          and the same two sides in every block (`it.request`: what the program sent,
          `it.respond`: what it gets back, or `.close()` / `.drop()`):
          `radio := net.tcp("192.168.4.1", 9000); radio.on_connect { ... }; radio.on_line { ... };`
          (`on_data`, `radio.respond.text(...)` unasked, `received_text()`, `received_lines()`,
          `refuse()`) for `tcp_socket` and `tls_socket`;
          `beacon := net.udp(host, port); beacon.on_datagram { ... }; beacon.to(9001).text(...)`
          for `udp_socket`; `live := hub.socket("/room/{id}"); live.on_connect { ... };
          live.on_message { ... };` for `web_socket` (the real protocol, in memory). A connection
          or datagram the test said nothing about fails the test; this machine's own address
          still connects for real (`mock_sockets.sharp`)
        * `tcp_socket` and `udp_socket` ask the network for their socket (`network_system`:
          `open_socket` / `socket_hal`, `open_datagrams` / `datagram_hal`), as `file_stream` asks
          the file system. Nothing changes for a program
        * examples: `examples/http_github.sharp` (requests to the real GitHub, one-line and as
          an `http_service`) and `examples/testing/network` (HTTP, a connection, datagrams and
          a web socket tested without the network)
        * std.testing `test_network()`: no HTTP request leaves the program in a test. The test
          plays the server: `hub := net.server("https://api.github.com");` is a `mock_http_server`,
          and in `hub.GET("/users/{name}") { ... }` `it.request` is what the program sent
          (`path("name")`, `query`, `header`, `body<t>()`) and `it.respond` what it gets back
          (`status`, `text`, `json`, `bytes`, `redirect`, or `timeout()` / `drop()`). `http.GET(...)`
          and every `http_service` are answered by it, here and now. `net.requests()`,
          `net.requests("POST /session")`, `net.last()` say what was asked; `net.offline()` /
          `online()`. A request the test said nothing about fails the test; this machine's own
          address still goes out for real. These classes are for tests only: the real
          `http_server` and `http_exchange` have none of their words (`network_hal` /
          `mock_network_hal`; HTTP only so far, sockets still reach the network)
        * REMOVED: `fake_http` - `test_network()` takes its place. `http.use(...)` and a
          service's `use(...)` are for a client with other settings only; a test's network
          always wins over them
        * std.testing `test_signals()`: the test presses the key - `keys.interrupt()` runs
          the hooks the program put on Ctrl+C here and now (`terminate()`, `hangup()` too);
          the real signals are not touched (`signal_hal` / `mock_signal_hal`)
        * `test_files()` covers `file_stream` as well: a stream is asked of the file system
          (`open_file`: `disk_stream_hal`, the C library's stream, or a stream of a file in
          memory). It went straight to the disk in a test before
        * `test_time()` is followed by `system_clock.micros()` and `nanos()` too
        * A command run for real (`process.run`) works in a test that has `test_files()`:
          its temporary files stay on the real disk
        * std.testing `note("...")`: a test says what it is doing, and shows a value
          (`note("the total", total)`). The notes stand under the test's line in the order
          written - for a failed test above what went wrong - and in an editor's test view
          they are that test's output
        * std.testing: the system for one test, with no change to the program's code -
          `test_time()` (the time stands still until the test moves it: `set_millis`,
          `advance_seconds` ...; `utc_mills()`, `nano_time()` and every `now()` of std.time
          follow; a sleep still waits in real time), `test_random()` (a fixed sequence, or
          `test_random(4)` - always that number - or `test_random({ 2, 3, 4, 5 })` - round and
          round), `test_environment()` (no variable is set until the test sets one;
          `.inherit()` starts from the real ones), `test_programs()`
          (`programs.command("git status").prints("...").exits(0)`: process.run answers
          without starting anything; a command the test did not name fails the test)
        * The real ones and the stand-ins, each chosen by a component of the library:
          `time_hal` / `mock_time_hal`, `random_hal` / `mock_random_hal`, `environment_hal` /
          `mock_environment_hal`, `process_hal` / `mock_process_hal`; for files `disk_hal` /
          `mock_disk_hal` (they were `disk_files` / `memory_files` for a day)
        * std.testing `test_files()`: for one test, every `file` the program makes lives in
          memory - nothing is read from or written to the disk, nothing is left behind, and
          the program's code does not change for it. What comes back can be looked at
          (`files.text(path)`, `has`, `paths()`), filled (`put`) and broken (`fail_writes()`,
          `fail_reads()`): a full disk on demand. It behaves like the disk - writing into a
          folder that does not exist fails
        * std.io: the file functions ask a `file_system` (`disk_hal`, the real disk, or
          `mock_disk_hal`), which the library's component `storage` decides; a test's
          `provide<file_system>()` takes its place for that test
        * std.time: `date_time.of_epoch_milli(n)` - a date and time straight from a number of
          milliseconds since 1970 (UTC, like `now()`); `of_epoch_milli(n, offset)` for another
          offset, such as `zone_offset.system_default()`
        * std.util `data_size`: an amount of data, every unit 1024 of the one below it, from
          bytes to yottabytes. Made in a unit (`data_size.of_gigabytes(2)`), read in any
          (`.megabytes()` is 2048, `.bytes()`), set and changed in place (`set_megabytes(512)`,
          `add`, `subtract`, `multiply` - they chain), compared (`<`, `==`, `holds`), added
          with `+`, shown (`to_string()` is "1.5 GB") and read from text
          (`data_size.parse("512 MB")`)
        * std.testing: `-test-only` takes the END of a group's name as well as all of it -
          the group `unit.common.system_clock` answers to `system_clock` and to
          `common.system_clock`. A group can so be run from the file it is written in (the
          CLion plugin's green arrow), whatever groups it is called inside; it said "no such
          group" before. When several groups answer to one name the run fails, and the
          summary lists them by their full names to choose from (the first was run). With
          `-test-only`, a group that holds nothing that was asked for is looked into (its own
          lines run) and nothing is said about it
        * std.guikit.three: every setting of a `thing` (`at`, `turn`, `color`, `glow` ...) is
          `: self`, so it chains in any order on every kind of thing - `terrain`, `plant` and
          `endless` too, which lost their own words after one before. The copies of those
          settings in `flock`, `motes` and `scattering` are gone (21 more hidden warnings gone)
        * std.guikit.three: the settings of the other kinds say `: self` as well (`camera`, `sun`,
          `lamp`, `mesh`, `scene`, `water`, and the own words of `flock`, `motes`, `scattering`,
          `terrain`, `plant`, `endless`): one way of writing a chained setting in the 3D library
        * `atomic<t>` no longer changes the number object it holds: every write stores a new
          one. Before, `five : int = 5; a := new atomic<int>(five); a = 9;` made `five` 9 as
          well, and a number handed out by `read()` changed with the next write
        * `thread.interrupt()` marks the thread finished itself (the VM class reached into a
          protected function of `thread` for it)

    # Tools
        * CLion plugin 0.4.3: New > Sharp File on a folder - a file with its module line (from the
          folders below `src`), an empty class with an empty constructor, or a first unit
          test (std.testing) or UI test (std.guikit.testing) in a function named after the file
        * CLion plugin 0.4.4: Alt+Enter on a name the file cannot see offers "Import module ..."
          when a module it does not import declares the name (a class, function, alias or
          variable); a list asks which module when several do
        * CLion plugin 0.5.0: errors AS YOU TYPE - the text of the editor is checked 0.4 seconds
          after the last key press without saving it (it was: saved after 3 seconds, then checked
          1.5 seconds later); a check for older text is ended when you type on. Needs this Sharp;
          with an older one the file is saved first, as before
        * CLion plugin: Find Usages (Alt+F7) and the marks on every use of the name under the
          caret, from what the compiler resolved - a class with its constructors, a function
          with the ones it overrides and that override it, fields, variables, parameters
        * CLion plugin: Rename (Shift+F6) changes a name in every file it is used in, in one
          step that Ctrl+Z takes back; texts and comments with the same letters are left alone.
          It refuses, in words, for a library name and while the program is not checked
        * CLion plugin: Alt+Enter on an error offers the compiler's repair ("Change to
          `length`", "Add `()`", "Add `;`")
        * CLion plugin: "Implement members" (Alt+Enter on a class's first line, or on the error
          "does not define ...") writes the functions the class owes its interfaces and its
          base class, each throwing `not_implemented_error` until it is written
        * CLion plugin: inlay hints - the type of a `:=` variable (`time: clock := get<clock>()`)
          and the parameter name in front of a bare value (`draw_line(x1: 0, y1: 0, ...)`);
          each has its switch under Settings > Editor > Inlay Hints
        * CLion plugin: components - a gutter arrow from `get<t>()` / `inject` to the `single` /
          `factory` that answers it, from a test's `provide<t>()` to the definition it replaces,
          and from a definition to every place that asks for it; Ctrl+click on `get` / `inject`
          / `provide` goes to the definition
        * CLion plugin: Reformat Code (Ctrl+Alt+L) formats a Sharp file - 4 spaces a level, import
          lists one module on a line, a `modifier()` chain of two or more calls and the calls
          hanging on a broken call one on a line, a call's arguments one on a line when one of
          them runs over lines, a one-line block of several statements opened up, lines over 110
          characters broken where they can be. Only white space changes; the spaces inside a
          line stay as written
        * CLion plugin: Enter starts the new line where the formatter would put it (one level in
          after `{ ( [`, with the chain under a `.call()` line)
        * CLion plugin: an import list the plugin writes or adds to has one module on a line;
          `--new-project` writes the first test's imports the same way
        * CLion plugin: `"standard_library"` is offered and checked in settings.json
        * CLion plugin: a project that names libraries of its own (`"extern_lib"`) is built with
          the standard library again (the build said E0962, "the standard library is not part
          of the compile")
        * CLion plugin: the check after a save tells the compiler which folders are a project's
          libraries, so a library's `main` is not "a second main" in the editor either
        * `build.sh install`: the branch on this machine as `<version>-dev`, for development;
          `build.sh install library`: only the standard library, in seconds
        * `build.sh` gives the compiler enough memory to compile itself on a machine with 1 GB
        * The test suite is one program of groups: `bash test.sh suite [group]`
        * CLion plugin 0.5.2: the hint with a call's parameters (names and types, the one being
          typed in bold, every overload) opens by itself - when `(` or `,` is typed, when
          completion puts a function in, and when the caret comes BACK to a call that is not
          finished (no `)` yet, or not as many arguments as any overload takes). It only opened
          on Ctrl+P after a completion before
        * CLion plugin 0.5.1: completion after a call of a `: self` function offers the members
          of what it was called on (`a_flock.at(1, 2, 3).` lists `spread`); the editor's
          declarations file marks such a function (`"self": true`) and its signature ends `: self`

    # Not compatible with earlier versions
        * `scroll { }` and `scroll_row { }` are gone: write `lazy_column { }` and `lazy_row { }`
        * A test group named with spaces or other signs is refused: `tests("shopping_basket")`
        * A standard library is no longer taken from `-L` / `"extern_lib"`: name it with
          `-stdlib` / `"standard_library"`

##### Version 0.5.14 (November 25, 2026)
    # The language
        * A whole number above 2^53 becomes text digit for digit: `"" + n`, `"$n"` and
          `to_string()` no longer go through a decimal

    # The compiler
        * An unknown name is also looked for, by similarity, in modules the file does not import:
          up to three matches, each with the import it needs
        * The "in in" slip in the text of error E0400 is gone

    # The virtual machine
        * A new call, `whole_text`, behind the whole-number text above

    runtime version: 4.0.14r19
    compiler version: 0.5.14

    Backwards compatibility support tested Version: (n/a)

##### Version 0.5.13 (November 25, 2026)
    The first release since 0.2.9.1. Between the two, almost everything was written again: the
    compiler, the virtual machine's memory and machine-code compiler, and the whole standard
    library. A program written for 0.2.x has to be changed and compiled again.

    # The language
        * `bool` is a type of its own; comparisons, `!`, `&&`, `||` and `is` give a bool
        * Types that may be null are written `type?`; `!!` says "this is not null here"
        * Blocks as values (lambdas) that keep what they use from around them (closures)
        * A block may follow a call: `launch { ... }`, `list.sort { a, b -> ... }`
        * Generic classes and functions, with a base the type must have: `class box<t base shape>`
        * Functions added to an existing class from outside: `def list<T>.first_or_null()`
        * `when`, `alias`, `is`, `foreach` over anything that is `loopable`
        * `with(value) as name { } else { }` and `apply(value) { } else { }`: a value and a block
          that works on it when it is not null; both are expressions that give the value back
        * Dictionary literals, `{ "ann" : 31, "bob" : 45 }`, read and written with `ages["ann"]`
        * Dependency injection in the language: `component`, `single`, `factory`, `inject`
        * Mocks in the language: `mock<store>()`, `given { }`, `verify { }`
        * Calls into C and C++: `native "name" { }` blocks (the Sharp Native Interface) and
          direct calls to a system's C functions (std.c)
        * Dividing two whole numbers gives a whole number (toward zero); by zero throws
        * `a = "two"` makes `a` point at a new string; it no longer writes into the old one

    # The compiler
        * Written in Sharp and compiled by itself (the C++ compiler is in legacy/)
        * An optimizer, asked for with `-O`
        * Projects: a folder with a settings.json is built with `sharpc -p`; a build cache
        * Errors have a number, show the line, and say what to do about it
        * Three compilers ship: the standard one, one built without the optimizer, a debug one
        * `-watch`: build again whenever a file of the program is saved

    # The virtual machine
        * A generational collector that does not move objects; `std.system` can steer it, and
          running out of memory is an exception a program can catch
        * A machine-code compiler (JIT) for 64-bit x86, 64-bit ARM and 32-bit ARM
        * Whole numbers are 64 bits on every machine
        * Fibers, and coroutines on top of them
        * The VM no longer reads compressed program files (the old compression code is gone)

    # The standard library
        * Coroutines: `launch`, `async`, jobs, scopes, dispatchers, channels
        * The network: TCP, UDP, TLS, an HTTP client and server, WebSockets
        * JSON, SQLite, compression, hashes and secure random numbers
        * Serialization (std.export) with a new, faster format
        * Reflection (std.reflect) and the list functions Kotlin has (`filter`, `map`, `sorted_by` ...)
        * Time, text, big numbers, files and paths
        * One name per thing: the library was gone through for doubles and leftovers

    # GUI (std.guikit)
        * Screens written as what they look like for the state they have; layout, a modifier for
          every box, widgets, dialogs, navigation between screens, view models
        * Charts, 3D scenes, sound, pictures from files and from links
        * Windows and Linux; nothing to install on Windows

    # Testing
        * std.testing: tests in groups, `expect(...)`, skipping, the order of calls on mocks
        * A test can replace what a program depends on: `provide<clock>() { ... }`
        * UI tests without a window (std.guikit.testing), or watched in a real one with `-watch`
        * A view model's background work run by the test: `test_dispatcher()`, `run_work()`

    # Tools
        * sdb, a debugger
        * A CLion plugin
        * Installers for Windows and Linux in one release zip
        * The website, generated from the library's own comments

    # Not compatible with earlier versions
        * Programs compiled by an earlier version must be compiled again
        * Data serialized by 0.5.11 or earlier is refused
        * The licence is now the Apache License 2.0 (LICENSE)

    # Known Issues
        * `list<decimal>` and other generics over plain numbers do not compile: use `list<int>`
        * macOS is not supported yet
        * ARM is tested under an emulator, not yet on a real Raspberry Pi

    runtime version: 4.0.13r19
    compiler version: 0.5.13

    Backwards compatibility support tested Version: (n/a)

##### Version 0.2.9.1 (September 1, 2020)
    # Bug Fixes
        * Several seg faults fixed

    # QoL Improvements
        * Further improved Garbage collector performance
        * With the new concurrency support the language is now highly efficent & applies less load on the processor
        
    # New Additions
        * Multiple concurrency support features added to the lang
           * Fibers
           * Channels
        * Added object serialization and de-serialization

    # Known Issues
        * JIT is not currently supported on any platform
        * The Profiler is not supported
        * Dictionaries are not fully supported by the lang

    runtime version: 2.6.0
    compiler version: 0.2.9

    Backwards compatibility support tested Version: (n/a)
    
##### Version 0.2.9 (September 1, 2020)
    # Bug Fixes
        * Several seg faults fixed
        * Function pointers are no longer compatible with object types
        * Huge ammount of compiler code generation bugs have been fixed 
        * Several code optimizer bugs have been fixed in regards to if statements
        * Fixed bug related to the `lock` statement not properly releasing control
        * Fixed massive bug with the code obfuscation system crashing the runtime system

    # QoL Improvements
        * Significantly improved Garbage collector ~2x gain in performance
        * Improved task scheduling api for faster and more efficent scheduling
        * Increased stability in the multithreadding system
        * Several internal memory leaks fixed
        * Maximum executable class size limit increased from 262k - 16.7m
        * Exe file updated to version 5 (because of instruction resizing)
        
    # New Additions
        * 32bit operating system support offically (for linux) added
        * 'is' keyword added for dynamic runtime type checking
        * wait & notify system added for inter-thread communication
        * New Sharp native bridge added to allow for interfacing with c++

    # Known Issues
        * JIT is not currently supported on any platform
        * The Profiler is not supported
        * Dictionaries are not fully supported by the lang

    runtime version: 2.6.0
    compiler version: 0.2.9

    Backwards compatibility support tested Version: (n/a)
    
##### Version 0.2.805 (June 19, 2020)
    # Bug Fixes
        * Major stability improvements
        * Fixed several null pointer exceptions with file sys stl
        * Fixed major bugs in the compiler

    # QoL Improvements
        * Compiler v2 development has begun. This compiler comes with several bug fixes as well as several other updates and improvementas listed below.
            * New compiler comes with:
                ** Vastly improved code optimization and generation system
                ** Foundation for 32 & 64 bit support added
                ** Significantly improved exception system
                ** Newly upgraded multithreadding system for better code sincronization
                ** Better compiler error messages
                ** Improved compiler and VM performance
                ** Cleaner design for less internal bugs
                ** All code generated is now properly execution safe and should not cause seg faults
                ** New language design for a better seamless experiance 

    # New Additions
        * Implemented 'local' keyword in the language
        * Made several changes to the syntax
        * Completly new standard library re-written from scratch (new multithreadding task system)

    # Known Issues
        * JIT is not currently supported on any platform

    Backwards compatibility support tested Version: (n/a)
    
##### Version 0.2.587 (September 30, 2019)
    # Bug Fixes
        * Fixed several null checks incorrectly being applied to objects and could have lead to a seg fault
        * Fixed major control flow statement bug when setting default values on class variables causing seg faults
        * Fixed seg fault on out of memory exception event
        * Fixed bug in JIT when creating an array of classes

    # QoL Improvements
        * Improved the speed and efficency of casting via class address lookups
        * Further improved memory footprint/allocation performance of objects in Sharp. Objecects are now fully optimized (48 bytes -> 40 bytes)
        * Updated stl file system with an easier to use interface and better performance

    # New Additions
        *

    # Known Issues
        *
        
    # Comments
        * This update serves as a hotfix/general update that fixes some crucial bugs in the language as well as some small improvments 
        * As a result of the current state of the language the speed profiler will not be added to this update as it is not supported by the JIT system as of now

    Backwards compatibility support tested Version: (0.2.422+)

##### Version 0.2.581 (September 25, 2019)
    # Bug Fixes
        * Fixed templates inside of classes compiler bug
        * Fixed new expression not catching edge case where there is no cunstructor provided i.e. House h = new House;
        * Function pointers were not allowed to be created at global scope or local scope
        * `thread_local` will now be allowed on function pointers
        * Function pointers should now properly work on generic classes
        * Fixed several errors in the Sharp compiler assembler for writing inline assembly
        * Fixed compiler bug preventing implementation of delegate function through multiple interfaces
        * Fixed bug in Sharp standard library file system that prevented creation of directory when the new dir was not already in-place

    # QoL Improvements
        * Updated the Assembler to allow for high level assembly programming with the newly added instructions
        * Added the JIT back to the language with significant performance boots (64bit windows is ony supported as of now)
        * Memory footprint/allocation performance of objects in Sharp were optimized (72 bytes -> 48 bytes)
        * Mutex locks are now released on objects when they are destroyed by the GC

    # New Additions
        * Multiple compiler options changes
            * Added compiler option to specifically disable certain warnings individually
            * Moved compiler warning options to a seperate function (you now have to use [--hw] to see all warning options)
        * Constructors are no longer needed as classes can now be initalized inline without the use of constructors using new initilization feature see (LanguageChanges.md) for more information 
        * New VM instructions
            * Added to x64 VM Instruction `dup` for stack duplication
            * Added to x64 VM Instruction `popobj_2` for direct stack object assignment
            * Added to x64 VM Instruction `swap` for stack swapping
        * Added anomyous functions to the language
        * Added new thread syncronization system to prevent threads from shutting down with active mutex locks causing deadlocks on threads

    # Known Issues
        * Returning/jumping out of scope of a lock(){} code section results in a deadlock on that object
        * The speed and memory profiler does not work with the JIT system as of now and will be added in a later update
        * Sub classes do not work in Generic classes
        * The new library class added to the standard library `HashMap` is extreemly slow and buggy 
        * Currently the Interpreter and JIT system dont like each other so all code on first boot of every program will be compiled down to machine code
            - As a result expect slightly longer program runtimes. However if you wish use `Time` class in `std.kernel` to test the time execution of your code if you desire
            - Linux is unaffected as the JIT currently only runs on windows
                
    # Comments
        * As a result of the current state of the language the speed profiler will not be added to this update as it is not supported by the JIT system as of now
                    

    Backwards compatibility support tested Version: (0.2.422+)

##### Version 0.2.422 (August 12, 2019)
    # Bug Fixes
        * Added a check to prevent native variables from being assigned objects values i.e { object o =  new Object(); var i = o; }
        * Fixed holes and edge cases in Template classes and sub template classes
        * Standard Library Thread file was incorrectly starting and creating threads
        * Various other small fixes

    # QoL Improvements
        * Changed publishing procedure to a more detailed breakdown of the changes made for better insights on the language's progress
          as well as backwards compatibility support will now be implemented

    # New Additions
        * "thread_local" & "local" attributes added to language
        * JIT Compiler first pass added to significantly increase performance
            - x86/64 & ARM will be only supported for a while
        * Internal stack size can now be set on the runtime engine to allow of bigger or smaller stack space in "interpreted" mode

    # Known Issues
        * JIT compiler is very buggy therefore it is disabled for now
        * Templates inside of classes currently do not work

    # Comments
        * I will now pick back up the project to continue development and make it better than the language has ever been

    Backwards compatibility support tested Version: (0.2.422+)

##### Version 0.2.372 (August 6, 2018)
* Added dynamic threshold updating in GC
* More bug fixes and improvements
* Added sharp speed profiler
* Began support for gui processing

##### Version 0.2.343 (July 13, 2018)

- All objects now inherit Std#Object class to allow for baseline support
for basic operators used in std#Dictionary<>
* Major performance improvements to overall language
    - Anti-lag system implemented to GC to minimize pausing of threads during allocation
    - Added various optimizations to the garbage collector that prevent the thread from slowing down your program by a factor of 10+ 
    - Calling function using preallocated list instead of calling malloc() and free()
* Major bug fixes to system causing silent (SEGV) Seg faults
* Compiler in Sharp began
* Global variables and methods added
* Threading support added