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
    Since 0.5.14. In the sources: compiler 0.5.15, runtime 4.0.15r19.

    # The compiler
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

    # Standard library and testing (after the lines above)
        * ONE word for a definition a test can replace: `replaceable<t>() { ... }`, in a `single`
          and in a `factory` alike
        * `expect(condition)` checks a yes / no at once: `expect(a == b);`. With words of your
          own: `expect(a == b, "the same object");`, `expect_false(a == b, "...")`
        * `expect_true` and `expect_false` take a `bool` (a number still works: not 0 / 0)

    # NOT compatible (after the lines above)
        * `replaceable_single` is gone: write `single { replaceable<t>() { ... } }`
        * `expect(a == b).should_be(1)` no longer compiles (`expect` of a yes / no gives nothing
          back): write `expect(a == b);`, and `expect_false(a == b);` for `.should_be(0)`
        * `expect(a == b);` by itself used to check NOTHING; it is a check now, and fails when
          the condition does not hold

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