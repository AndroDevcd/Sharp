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
released (`##### Version 0.6.1 (<date>)`, with the version lines at its end) and a new, empty
"Current development" is put above it. `build-scripts/release.py` refuses to build a release whose
version has no section here, or while "Current development" still holds lines.

ONLY RELEASED VERSIONS are named here. A line under "Current development" carries no version
number, and a fix to something that was itself never released is not a line of its own: the line
of that feature is changed to say how it is now. Each line is plain English for a reader who does
not know the language: what can be done now, or what behaves differently.

##### Current development (not released)

##### Version 0.8.13 (January 2, 2027)
    # Virtual machine
        * A FUNCTION OPTIMIZED TOO EARLY GETS ANOTHER TRY. The optimizing compiler builds on what a function
          has seen while it ran - above all which classes came through each call of an overridden function -
          and on a slow machine (a Raspberry Pi) it took a function over before there was much to see. The
          optimized code then guessed wrong, was thrown away, and the function stayed in the slower code for
          the rest of the run. Now it is tried again, after twice the wait each time and three more times
          at most, and only when it has seen more than at the try before.
        * ON ARM, CALLS OF OVERRIDDEN FUNCTIONS ARE OPTIMIZED AT ALL. The optimizing compiler never found out
          which classes such a call had met there, so every function holding one fell out of its optimized
          code at that call. (ARM64 and ARM32.)
        * A LOOP OF PLAIN ARITHMETIC NO LONGER GETS SLOWER A FEW CALLS IN. Once a function had run for a
          while, the optimizing compiler replaced its code with code that could be slower than what it
          replaced - up to twice as slow and more in a loop that divides by a fixed number (`x / 2`,
          `i % 7`), turns whole numbers into decimals, or works with decimal constants. Its code for
          these is now as good as the first compiler's: no division for a divisor that is known, a
          conversion that does not wait for the pass before it, and decimals and decimal constants that
          stay in decimal registers. (x86-64; a decimal that stays a decimal, on every processor.)
        * A PROGRAM FILE THE VM CANNOT READ GETS ONE MESSAGE: it is corrupt or not a Sharp program, please
          consider recompiling it. Before, the message depended on where the reading stopped, and a byte no section
          knows gave none at all. The debug VM (`sharp --debug`) adds where the reading stopped. The check for
          a file compressed by the old C++ compiler is gone: such a file is a corrupt file like any other.
        * A PROGRAM FILE OF ANOTHER VERSION SAYS SO AGAIN. The message that tells which side is older, the
          program or the VM, and what to do about it was written but never shown: `unsupported` was printed
          in its place.

    runtime version: 4.1.19r21
    compiler version: 0.8.13
    debugger (sdb) version: 0.3.5

##### Version 0.8.12 (January 1, 2027)
    # Standard library
        * C'S MEMORY READ LIKE AN ARRAY (`std.c`). `c_memory.int32(address, count)` gives the items at an
          address C returned, read and written with `[ ]`: `numbers[2]`, `numbers[2] = 7`. One function per
          C type: `int8`, `uint8`, `int16`, `uint16`, `int32`, `uint32`, `int64`, `float32`, `float64` and
          `pointer`. The index counts items and is checked against the count; without a count,
          `c_memory.int32(address)`, it is a C pointer and only a negative index is refused.
        * A C STRUCT AT ANY ADDRESS (`std.c`). `c_memory.read<SDL_Rect>(address)` gives the struct C has at
          an address as a new object - a `void *` that points to one, the `next` of a node, one of an array
          of structs - and an object of a struct class has `write_to(address)`, `read_from(address)`,
          `c_size()`, and `to_bytes()` / `from_bytes(bytes)` for the struct as C's bytes. Before, a struct
          only came out of C's memory as the declared result of an extern function.
        * A `mutex` MANY COROUTINES WANT IS MANY TIMES FASTER (`std.io.coroutines.sync`). A mutex that is given
          back is free now: whoever asks first has it, and the coroutine that has waited longest is woken to ask
          again. Before, it was handed straight to that coroutine, so with many coroutines after one mutex every
          one of them slept at every take. Taking a mutex nobody else wants, and giving it back, is one atomic
          step each. WHAT IS DIFFERENT: the order in which coroutines get the mutex is no longer the order in
          which they asked - a coroutine that gives it back and takes it again at once can keep it from the
          others for as long as it goes on doing so.
        * BREAKING: `slice(...)` of `std.io.fiber` is gone, an early way to start a fiber that nothing used:
          the coroutine library (`launch`, `task.run`) starts background work. `fiber` has one constructor,
          which takes the thread (or null): `new fiber(name, thread, function)`.
    # Virtual machine
        * THE MEMORY LIMIT IS THE LIMIT. A program given `-mem 100mb` never holds more than 100 MB of objects.
          Before, it could pass its limit by up to a quarter while a collection was on its way, and the reserve
          an out of memory is handled in lay past the limit as well. The reserve is the end of the limit now (a
          32nd of it, 4 MB at most, 64 KB at least), so ordinary code has a little less than the limit says.
          WHAT IS DIFFERENT: a program that ran close to its limit can be out of memory where it was not
          before, and needs a larger `-mem`.
        * A LARGE ARRAY THAT DOES NOT FIT WAITS FOR A COLLECTION. `new long[n]`, `new thing[n]` and a list or
          text that grows (`resized`) run a full collection first when there is no room for the array, and
          are an `out_of_memory_exception` only when there is still none afterwards.
        * THE MEMORY REPORT AT AN OUT OF MEMORY IS IN THE DEBUG VM ONLY. A program that ends out of memory
          prints the exception and where it was thrown. The count of objects and of memory in use that came
          with it is printed by `sharp --debug` alone.
        * AN OBJECT IS OLD THE SECOND TIME IT SURVIVES A COLLECTION, NOT THE FIRST. An object that was alive at
          one collection and dropped soon after - a request being answered, an entry of a queue, a tree built
          and thrown away - counted as old at once and stayed in memory until a full collection. It is now
          freed by the next ordinary collection. Programs with many such objects run faster and hold a third
          to a half less memory; a program that keeps nearly everything it makes gains nothing from it, and
          the collector then goes back to "old the first time" for a while. No object changes its address.
        * C CAN HOLD 2048 SHARP FUNCTIONS OF ONE SHAPE AT THE SAME TIME (it was 64). A program that keeps many
          functions for C to call later (`c_keep`: event handlers, timers) reached the old limit quickly.
        * ONE STEP ON AN ATOMIC NUMBER IS ONE INSTRUCTION OF THE PROCESSOR. Reading, writing, exchanging,
          "compare and set" and adding on an `atomic_int` or an `atomic_bool` each left compiled code for the
          VM before. The VM has an instruction for them now (`atomic_s`), the compiler writes it in the place
          of the library's call, and the machine-code compilers on x86-64 make it the processor's own
          (`lock cmpxchg` and its relatives). On ARM the instruction asks the runtime directly, without the
          interrupt. A step on an atomic number takes about a third of the time it took.
        * THE INSTRUCTION `brh` IS GONE: its number is `atomic_s` now. It jumped to the instruction whose number
          was in a register; no compiler wrote it, and an `asm { }` block can no longer name it. The other
          instructions nothing writes any more, and what would have to change for each to go, are listed in
          `doc/ideas/legacy_instructions.md`.
        * PROGRAM FILES ARE VERSION 10. A VM from before refuses a program compiled now (it would run the new
          instruction as the old one); this VM still runs programs of version 9.
        * A DEBUG BUILD (`sharpc -dbg`) IS NOT GIVEN TO THE OPTIMIZING COMPILER. Its functions stay in the first
          machine-code compiler's code - the program's instructions one by one, in their order - so what runs is
          what the compiler wrote: nothing is built into its caller, removed or moved. It runs slower for it.
        * BREAKING: TWO OPTIONS OF `sharp` ARE GONE. `-maxlmt` was a second name for `-mem`, and `-debug` did
          nothing. Either one is now an invalid option. `sharp -h` lists `-h` as it is written (it said `--h`).

    runtime version: 4.1.18r21
    compiler version: 0.8.12
    debugger (sdb) version: 0.3.5

##### Version 0.8.11 (December 28, 2026)
    # Virtual machine: a second machine-code compiler
        * AN OPTIMIZING COMPILER ABOVE THE MACHINE-CODE COMPILER (x86-64, 64-bit ARM and 32-bit ARM;
          `runtime/jit/optimizing`, the design in `doc/ideas/optimizing_tier.md`). A function a program spends its
          time in is compiled a second time, seen whole, and every call of it goes to that code from then on.
          Nothing changes in what a program does.
            - THE VM NOTICES WHICH FUNCTIONS A PROGRAM SPENDS ITS TIME IN. Every millisecond each running thread is
              asked which function it is in, and answers at the next place it would let the collector run; a function
              named twice is handed to the optimizing compiler. Compiled code pays nothing for it.
            - A FUNCTION IS TURNED INTO A FORM OF VALUES AND THE OPERATIONS THAT MAKE THEM, where the bytecode says
              which slot and which register each number is put in. The debug VM prints it after every step
              (`SHARP_OPTIMIZE_FORM`) and checks it.
            - WHAT IS KNOWN IS NOT ASKED AGAIN: a value worked out twice is worked out once, a test that was passed
              (not null, inside the array) is not made a second time, what nothing uses is not worked out at all.
            - EVERY VALUE IS IN A PROCESSOR REGISTER FOR AS LONG AS IT IS NEEDED, as far as the registers go round -
              the busiest values first. On x86-64 eight registers for whole numbers and references and ten for
              decimals, where the first compiler has four to six; on 64-bit ARM sixteen and sixteen. `i = i + 1` is
              one instruction on one register.
            - A SMALL FUNCTION IS BUILT INTO ITS CALLER: no call is made, and the two are optimized as one. Also
              through a call of an overridden function, where that call has only ever met objects of one class - the
              class is tested, and another one is handed to the first compiler's code.
            - A DECIMAL THAT GOES ROUND A LOOP STAYS IN A DECIMAL REGISTER, and a value that is needed on both sides
              of a call stays in its register (it waits in the machine frame while the callee runs) - a call on a
              way a loop hardly ever takes no longer costs the loop its registers.
            - THE FUNCTIONS A HOT FUNCTION CALLS ARE OPTIMIZED WITH IT: a small function with no loop of its own is
              never named as the place a thread is in, only its caller is.
            - A cast to an array of numbers (`as double[]`) and `abs` are done in place.
            - A CALL OF AN OVERRIDDEN FUNCTION THAT HAS MET SEVERAL CLASSES is made too: the object's class is tested
              against each class the call has met (up to four) and that class's function is called directly; an
              object of another class is handed to the first compiler's code.
            - ARITHMETIC ON `int` AND `uint` IS DONE IN 32 BITS: the cut to 32 bits that followed every operation is
              part of the operation now, a cut of a number that fits already is left out, and a rotation written
              with two shifts is one instruction.
            - A SHORT ARRAY IS MADE WHERE THE CODE STANDS, like an instance of a small class: no call into the VM.
              An array of no elements - what every new list starts with - is null, answered on the spot.
            - `when` over whole numbers (one jump through a table), the comparison of two strings and a string's
              hash are part of the optimized code; a function that held one of them was handed back whole before.
            - A callee that holds an instruction the optimizing compiler does not know is called, not built into its
              caller: built in, it took the caller out of its optimized code.
            - Where two ways of an `if` meet with nothing to move, the jump goes straight there.
            - A VM REGISTER THE FUNCTION NEVER WRITES IS NOT FOLLOWED: it is right in the VM's register array all
              along. Following all twelve cost a copy of each wherever two ways of the code met.
            - THE RECORD OF A CALL IS WRITTEN WHEN SOMEONE ASKS FOR IT (a stack trace, an exception, the collector),
              as the first compiler's direct calls leave it - also for a call made from a function that was built
              into its caller. A stack trace reads as before.
            - WHERE THE OPTIMIZED CODE CANNOT GO ON - one of those tests fails, an instruction it does not know - the
              first compiler's code carries on at that very instruction. Optimized code that keeps doing so is given
              up.
            - DEEP IN A RECURSION A CALL STAYS IN THE FIRST COMPILER'S CODE. Optimized code keeps more on the
              thread's machine stack for every call, so only the first sixteenth of that stack is for it; further
              down a call runs the first compiler's code, as before. A function that calls itself gets about a
              twentieth less deep than it did once it is hot, and no slower down there.
            - ONE COMPILER, THREE PROCESSORS. Everything up to "which value is in which register" knows no
              processor; x86-64, 64-bit ARM and 32-bit ARM each add only the last step, the writer of their own
              instructions, and the three writers are the same files with the same functions. All of the above
              holds on each of them.
            - ON 32-BIT ARM WHOLE NUMBERS LIVE IN REGISTERS FOR THE FIRST TIME. A VM number is 64 bits and a
              register 32: the first compiler keeps every whole number in memory there. The optimized code keeps
              three whole numbers (a pair of registers each) and one more reference in registers, besides eight
              decimals. With so few registers they are handed out differently there: the values that live for
              an operation or two take turns in the first registers, and a value that goes round a loop keeps
              one place all the way round.
            - A `catch` OR `finally` FINDS EVERY LOCAL AS IT WAS. The optimized code writes a local to memory only
              where something still reads it, and it followed the jumps of the function to find that out - a
              handler is reached by none. In a function with handlers (and in one built into it) every local is
              now kept up to date wherever the first compiler's code can take over.
            - A TEST THAT PUTS EVERY FUNCTION INTO THE OPTIMIZED CODE (test 26, `test.py only 26`): the suite's -O
              program on the debug VM with `SHARP_OPTIMIZE=all`. A plain run optimizes the functions it happens
              to spend its time in, so a fault there shows in one run and not in the next; this one shows it
              every time. A release on GitHub runs it before anything is packed, and the jobs and steps of that
              workflow say what they do (Build Linux binaries, Build Windows binaries, Package release archives).
            - THE 32-BIT ARM INSTRUCTIONS HAVE NAMES. No library writes them (the one behind the other two
              processors does not know this one), so both compilers share one assembler, and in it every kind
              of instruction is a named pattern with a line saying what it is; nowhere else is an instruction
              written as a number.
            - A VALUE THAT GETS A REGISTER BRINGS THE VALUES IT FLOWS INTO ALONG, and two such values that both
              live in memory share one place there: the move between them disappears either way.
          Not built into it yet: interrupts, `throw`, calls of function values, locks; a loop that is already
          running does not move over to the optimized code before the function is called again. ARM has been run
          under an emulator only: that its optimized code is right is tested, how much faster a board runs it is
          not known. What was tried and taken out again, and why, is in `doc/ideas/optimizing_tier.md`.
    # Virtual machine: memory
        * MAKING OBJECTS NO LONGER WAITS FOR MEMORY THE PROCESSOR DOES NOT HAVE AT HAND. A thread is handed free blocks
          a few KB at a time; the memory of the next lot is asked for while this one is being used up, so it is in the
          processor's cache when its turn comes. Every program that makes many objects gains, compiled or not.

    runtime version: 4.1.17r21
    compiler version: 0.8.11
    debugger (sdb) version: 0.3.5

##### Version 0.8.10 (December 26, 2026)
    # Virtual machine: the machine-code compiler on ARM
        * THE ARM MACHINE-CODE COMPILER CATCHES UP WITH THE x86-64 ONE (a Raspberry Pi and every other ARM machine; 64-bit ARM gets
          all of it, 32-bit ARM the parts marked "both"). Nothing changes in what a program does.
            - both: A NEW OBJECT IS MADE BY THE COMPILED CODE ITSELF (`new` of a class of up to 32 words of fields): a block off
              the thread's free list, the header, the fields zeroed - the runtime is asked only when the list is empty.
            - both: A CAST THAT IS RIGHT AND `is` ARE ANSWERED WITHOUT A CALL, from the object's header and the table of class
              relations; so is the class of an object (`when` on a class).
            - both: THE HASH OF A STRING AND `==` OF TWO STRINGS WITHOUT A CALL in the usual cases: the hash a string keeps in
              its header, the same object, different lengths, texts of up to 8 characters, two different kept hashes.
            - both: AN ELEMENT THE COMPILER PROVED SAFE IS NOT TESTED AGAIN (no null test, no length test: the loops `-O` copies
              and guards once), and reading a field or an element no longer sets the object pointer up first.
            - both: A FUNCTION THAT CALLS ITSELF, AND A CALL OF A FUNCTION THAT IS COMPILED ALREADY, go straight to the code:
              nothing is asked or looked up as the call is made.
            - 64-bit: `/` AND `%` ON WHOLE NUMBERS ARE THE PROCESSOR'S OWN DIVISION, and a decimal becomes a whole number with
              the processor's own conversion (both gave the same answers through the runtime before).
            - both: A LOCAL NUMBER KEPT IN A REGISTER IS WRITTEN IN THE REGISTER ONLY (on 32-bit ARM those are the local
              decimals). Memory gets it when something else is about to read the frame (before the runtime is called, before
              a call, the result at a return), where it used to be written to memory with every change. On 64-bit ARM a
              local nothing writes is never written back.
            - both: A CALL NO LONGER TELLS THE FIBER WHAT RUNS, HOW DEEP IT IS OR WHO CALLED. A call from compiled code to
              compiled code wrote which function runs and where its frame is on the way in, counted the depth, wrote its
              caller down, and wrote the caller's own state again on the way back. Now that is written when something else
              can look: before the runtime is called. A call of a function whose own code calls the runtime still writes
              its caller down itself, since that is sure to be read.
            - both: A TEST IS NOT MADE TWICE. What an instruction found out (this object is not null, this is its class) is
              remembered for the instructions that follow, up to the next place another path joins.
            - 64-bit: THE OBJECT A LOCAL HOLDS STAYS IN A REGISTER in a function that calls nothing: the array a loop walks,
              the object whose fields it reads.
            - 64-bit: UP TO TWELVE LOCAL WHOLE NUMBERS AND EIGHT LOCAL DECIMALS LIVE IN REGISTERS (four and four before); a field
              or an array element is read straight into the register its local lives in, and written straight from it; at
              the start of a call only the parameters are read into their registers.
            - 64-bit: THE REGISTERS OF THE VM (ebx, adx ...) ARE ONLY READ BACK WHERE THE FUNCTION USES THEM. After every call
              all ten were read from memory again; a function is now written twice, and the second time it is known which
              of them it reads at all - mostly none. The processor registers that frees are the ones the extra local
              whole numbers live in.
          Not possible on 32-bit ARM: local whole numbers in registers (a whole number is two registers there, and there
          are too few) and the processor's own division of whole numbers. Tried and left out: `/` and `%` by a number written in the program without dividing
          (shifts, a multiplication) - what x86-64 does, where a division is slow; 64-bit ARM divides in a few cycles and
          the replacement ran more instructions for no time won.
          The ARM compiler is tested under an emulator only. There the twenty programs of benchmark/compute run 1.47 times as
          fast on 64-bit ARM (every one faster, 1.03 to 3.03) and 1.13 times as fast on 32-bit ARM (fifteen faster, five up
          to a tenth slower), which follows how many instructions run; what a Raspberry Pi gains has still to be measured
          on one.

    runtime version: 4.1.16r21
    compiler version: 0.8.10
    debugger (sdb) version: 0.3.5

##### Version 0.8.9 (December 26, 2026)
    # Installing and updating
        * FIXED: ON LINUX, 0.8.8 INSTALLED BY THE `hone` OF 0.8.5 OR OLDER DID NOT RUN (`hone sharp update`, `hone sharp install`):
          `sharpc` and `hone` said "version 0.8.8 is not installed" and `sharp` said "has no program of that name". 0.8.8 named the
          VM `sharp-vm`, and an older `hone` gives the execute permission only to `sharp` and `sdb`. The starters of a version
          (`sharp`, `sdb`, `sharpc`, `hone`) now give `sharp-vm` and `sharp-vm-debug` that permission when it is missing, so a version
          unpacked by any `hone` runs. "is not installed" is said only when the version's folder is not there; a version with no VM
          that can be run says that instead.
          A machine that already has such a 0.8.8 gets it running with
          `chmod +x ~/.sharp/versions/0.8.8/sharp-vm ~/.sharp/versions/0.8.8/sharp-vm-debug`, and can then `hone sharp update`.
        * FIXED: ON WINDOWS, `hone sharp update` ENDED WITH TWO ERROR LINES (`'"memory"' is not recognized ...`) after a good
          install. The update puts the new `hone.cmd` in place of the one that is running it, and Windows went on in the middle
          of a line of the new file. `hone.cmd` now runs hone and ends on one line, so nothing more is read from the file, and
          it has lines that do nothing at the places the `hone.cmd` of every earlier release comes back to.

    runtime version: 4.1.15r21
    compiler version: 0.8.9
    debugger (sdb) version: 0.3.5

##### Version 0.8.8 (December 25, 2026)
    # Language
        * THE NAME OF A `with` CANNOT BE GIVEN ANOTHER VALUE INSIDE ITS BLOCK (E0623). The value of `with(find_car()) as car { ... }`
          is always the value in its parentheses, so `car = new car();` in the block looked as if it chose what the `with` gives and
          chose nothing: the new car was lost when the block ended. It is an error now, and the message says what to write.
          Changing what is inside the value (`car.wheels = 8;`, a number put into a number box) is unchanged: that is how the value
          of a `with` is changed. A program that used the name as a variable of its own (`node = node.next;`) gives that work a
          variable of its own.
    # Tools
        * CLion plugin 0.5.25: A STATEMENT FROM ITS FIRST WORD. Typing `for` where a statement starts and choosing it from the list
          (Enter) writes the whole loop, `for(i : long = 0; i < count; i++) { }`, with `i` and `count` as places to type over one
          after the other (Tab or Enter for the next; the caret ends in the body). The same for `foreach`, `while`, `do`, `if`,
          `when`, `try`, `lock`, `with` and `apply`; the list shows beside each word what it will write. A word that does not start
          its line (`else if`, the `while` after a `do { }`) stays the plain word.
        * CLion plugin: `with` AND `apply` HAVE THE COLOUR OF A KEYWORD in `with(value) as name { }` and `apply(value) { }`. They
          are not reserved words, so anywhere else - `statement.with(7)`, a function of one's own named `apply` - they stay names.
    # Documentation
        * THE BENCHMARKS PAGE (doc/benchmarks.html) IS MEASURED WITH THIS VERSION: the six Benchmarks Game programs at the site's own
          sizes, with C in the same run. Against C it is 1.3 times on nbody (the version on the page before: 2.0), 0.7 on binarytrees
          (1.1) and 1.0 to 1.1 on the other four. The version it showed before stays on the page as a release of its own. One number
          of the earlier measurements was wrong and is put right: C's spectralnorm time had been read from a clock that stepped back
          (half its processor time), which made two versions of Sharp look twice as slow there as they were.
    # Compiler
        * A FUNCTION CALLED IN A LOOP IS COPIED INTO THE LOOP WHEN IT IS NOT LARGE (`-O`). Until now only very small functions were
          copied into their callers, and in a loop a somewhat larger one only when it did nothing but arithmetic. Now any function of
          moderate size called from inside a loop is copied in, also when it writes fields, calls others or makes objects (not one with a
          loop, a `throw`, a `try` or a `lock` of its own). A method called on every object of a list no longer pays for a call per
          object: programs that work on objects in loops ran 1.1 to 2.3 times faster. Programs built with `-O` are about a seventh larger.
        * ... ALSO A FUNCTION THAT BEGINS WITH A CHECK THAT THROWS, AND A FUNCTION THAT CALLS ITSELF COUNTS AS A LOOP (`-O`). A function
          such as `push(x)` - `if(full) { throw ... }`, then the work - was left a call in a loop because of its `throw`. Its common way
          is now copied into the loop and only the throwing way stays a call. And every call inside a function that calls itself is
          treated like a call in a loop, since its body runs again and again just the same. A recursive program that pushes and pops
          checked stacks ran twice as fast; programs are about 3 % larger.
        * THE CODE AFTER A CALL THAT CAN ONLY THROW KNOWS THE CHECK PASSED (`-O`). The library raises its errors through small helper
          functions (`if(i >= count) { out_of_range(i); }`). The optimizer took such a call for one that comes back, so the code after it
          could not rely on `i < count` and checked the range again. A function that has no `return` and ends in a `throw` is now known
          never to come back, and a call of it ends the path like a `throw` written there. Walking or indexing a `queue`, a `deque` or a
          `list` of objects ran 1.25 to 1.33 times faster.
        * `x != null` AS THE TEST OF A LOOP OR AN `if` IS ONE STEP LESS (`-O`): the answer was worked out, turned round, and then tested;
          the test itself is turned round now.
        * A TEXT LITERAL THAT IS ONLY COMPARED, SEARCHED FOR OR ADDED ON THE RIGHT IS NO LONGER MADE AGAIN EVERY TIME ITS LINE RUNS (`-O`).
          `name == "Ada"`, `name != "Ada"`, `name.find("da")`, `name + " tail"` and `"id=" + n + " ok"` made a new string for every
          literal each time they ran, because the optimizer could not see inside the library's `asm` functions and took the worst. They
          now share the one string of that text, as `"hello".size()` already did: `name == "Ada"` allocates nothing, `name + " tail"`
          only the result, and a four-part `+` chain went from 200 bytes to 128. The literal on the LEFT of a `+` stays new (`s + ""` is
          `s` itself, so that literal could be the result), and a literal that is also kept, returned or compared by identity stays new.
          The library says what the optimizer cannot read with a new annotation, `@reads_only` ("only reads what it is given"), on `string`'s
          `==`, `find`, `+`'s helper and the number-to-text helpers. Only the standard library may use it: on a function of a program it
          is ignored and W1058 says so.
        * AN ANNOTATION ON AN OPERATOR FUNCTION IS NOW FOUND. `@unoptimized`, `@deprecated`, `@keep`, `@profile` and `@suppress` in front of
          `def operator+(...)` and the like were never seen by the compiler (it matched the function to its place in the file by a name
          the operators do not have there).
        * A CALL THROUGH AN INTERFACE OR AN OVERRIDDEN FUNCTION GOES STRAIGHT TO ITS BODY WHEN ONLY A FEW CLASSES HAVE ONE (`-O`).
          Such a call was made direct only when the whole program had one body for it, or the object was made in the same function;
          with two bodies or more it stayed a call the virtual machine has to look up, and nothing behind it could be pasted in.
          Now, when at most four classes have a body, the object's class is read once and compared with each: the body that class
          runs is called directly, and pasted in when it is small. The looked-up call stays behind the tests for every other object
          and for null, so an object of a class made through reflection, a mock and a null receiver do what they always did. A loop
          that asks three kinds of shape for their area runs 4x faster.
        * AN OBJECT IS NO LONGER MADE LATER THAN WRITTEN WHEN THAT SPARES NOTHING (`-O`). The optimizer makes an object only where
          it is kept, when it is kept on some ways and not on others (`object-variables`). It also did so for an object that is
          kept on EVERY way - a function that makes a node, fills it and returns it - where no object is spared and the only
          effect is that the object is made after everything in between. Objects lie in memory in the order they are made, so a
          tree built by `make(depth) { node := new node(); node.left = make(depth - 1); ... return node; }` had every node behind
          its whole subtree, and walking it went backwards through memory at each step: 4.4 times slower than the same tree
          made in the order written. Such an object is made where it is written again.
        * THE GUARD IN FRONT OF A LOOP OVER ARRAYS ASKS MORE (`-O`, `array-guards`). The fast copy of a loop - the one whose
          elements need no test - is now also made when the arrays are read out of fields inside the loop (a function that
          loops over `self.x[j]` without having used `self` before got none), and it covers an element at a position the
          loop does not change (`x[i]` in the loop over `j`). The guard also asks whether the arrays the loop writes are
          different objects from the ones it reads: when they are, a write of one no longer ends what was read of another,
          so an element read twice is read once and one at a fixed position is read in front of the loop. Two names for one
          array - however that came about - take the loop as written. For a loop inside another, what the guard asks about
          the arrays themselves is asked once in front of the outer loop when nothing in it can change the answer. A loop
          that is given one array twice and reads an element of it twice across a write takes the loop as written, where
          it had the fast copy before.
        * A FIELD THAT WAS JUST WRITTEN IS NOT READ BACK FROM THE OBJECT (`-O`). `p.x = p.x + p.vx; if(p.x < 0) ...` wrote the field
          and read it again from memory for the test; the value written is kept and used. It holds for a field whose value is stored
          as it is (a 64-bit number, a decimal, a reference), until something writes that field in any object or the variable that
          holds the object changes.
    # Standard library
        * `foreach` OVER A `list`, AN `immutable_list`, A `deque` OR A `queue` WALKS THE COLLECTION ITSELF: NO COPY OF ITS ELEMENTS IS
          MADE FIRST. The four are `indexed` now, so the loop reads the elements by their position (`immutable_list`, `deque` and
          `queue` have `[i]` for it). A loop over a short collection was mostly the copy: walking lists of 4 elements is about 6 times
          faster and lists of 32 nearly twice; the other three are 2 to 9 times faster at every length. A long `list` of plain
          numbers is walked somewhat slower than its copy was. WHAT BEHAVES DIFFERENTLY: the loop used to walk a copy, so the
          collection could be changed inside it. Now the number of elements is read once when the loop starts: an element added in
          the loop is not visited, and after removing one the loop runs past the end and throws `out_of_bounds_exception`. A loop
          that changes its collection walks a copy: `foreach(x in items.to_array())`.
        * `http_server`: A SERVER SAYS HOW IT SHARES ITS WORK AMONG ITS THREADS, `web.threading(http_threading.event_loops)` or
          `http_threading.worker_pool` (the default, and what the server did until now). No way is the best for every
          server. With an event loop for each worker - for handlers that answer at once, from what the program holds in
          memory - each worker keeps connections of its own, takes every
          one that has spoken in one question, and goes on looking for the next request for a millisecond before it
          sleeps: such a server answers several times as many requests on Linux, because no thread is put to sleep and
          woken for every request any more. It costs processor time when little is asked, and a handler that does wait
          keeps its worker's other connections waiting for `slow_after` milliseconds until they are handed on - so a
          server whose handlers ask a database is slower this way, and leaves it as it is. Nothing changes on Windows.
          `socket_watch` has `keep`, `keep_shared`, `pause` and `resume` for a watch that one thread waits on.
        * `string.format` TAKES ITS ARGUMENTS ONE BY ONE. `"{} is {} years old".format("Ada", "36")` replaces
          `.format(new string[] { "Ada", "36" })`; an array of strings that is already there still works, and `{0}` / `{1}`
          still pick an argument by position. `format_one` is gone: one argument is just `"Hello {}!".format("Ada")`.
          A number is still not a string, so it is written `"" + n` (or `number_format`) where it goes in.
    # Virtual machine
        * A PROGRAM MAKES 32 MB OF NEW OBJECTS BETWEEN TWO GARBAGE COLLECTIONS, NOT 8. A program that builds one large structure - a
          big JSON document read into values, a large graph - did not fit in 8 MB: collections ran in the middle of the building, and
          memory went back to the system only to be asked for again. Reading a 1.5 MB JSON document is 1.5 times faster, a program
          that builds graphs 1.25 times. The price: a program that keeps making objects holds about 24 MB more memory than before (one
          that makes few holds what it did), and two allocation-heavy test programs ran 5 to 9 % slower. `sharp -youngmem 8M` gives
          the old behaviour; with `-mem` smaller than 40M and no `-youngmem`, the young memory is four fifths of the limit.
        * WITH MORE YOUNG MEMORY (`sharp -youngmem`) SMALL OBJECTS NO LONGER COST TWICE AS MUCH TO MAKE. After a collection the
          heap kept 16 MB of its empty pages ready and gave the rest back to the system, whatever the young memory was: with
          `-youngmem 128M` most of what a collection freed went back and was asked for again at once, every page of it filled in
          afresh by the system. The empty pages are now kept up to the young memory (16 MB at least, as before). Reading a small JSON
          text with `-youngmem 128M` took twice the time it takes with the default and now takes about the same; a 1.5 MB one went
          from 3.0 ms to 1.9 ms. A program that does not set `-youngmem` runs as before.
        * `json.parse` IS ABOUT A TENTH FASTER. The reader in the virtual machine went through a document twice (once to see that it
          is not nested too deep and names no member twice, once to make its values) and asked the system for memory for every
          text it read. It now goes through it once and reads into memory the thread keeps from one text to the next (a text of more
          than about 2.5 MB is read as before). What a program sees is the same, the errors too.
        * A CALL OF A FUNCTION THAT ONLY COMPUTES NO LONGER WRITES DOWN HOW TO GET BACK (x64). Every call from compiled code to
          compiled code wrote a record of its caller into the fiber's list of callers - about fifteen instructions - which is read
          only by a stack trace, an exception, a switch to another coroutine and the virtual machine's own code. A call of a
          function whose code never leaves the machine (it computes, and calls functions like itself) now writes nothing; the
          record is worked out from the machine's own stack the moment anything reads the list, so traces, exceptions, stack
          overflows and coroutines see what they always saw. A call of a function that enters the virtual machine's own code,
          and a call of a function found while the program runs (an overridden function, a function value), write the record
          as before. Recursion and calls of small functions gain (`fib` 1.17x, `tak` 1.16x with `-O`; 1.3x where nothing is
          pasted in). Programs whose calls mostly end in the library are unchanged.
        * THE VM IS TWO PROGRAMS, AND `sharp --debug` RUNS THE SECOND. An installed version holds `sharp-vm`, the VM, and
          `sharp-vm-debug`, the debug VM; the command `sharp` is the starter that picks one (`--debug` has to be its first
          word, and the VM does not get it). The debug VM is the same VM - the same compiled code - with everything that
          watches it at work compiled in, and the VM no longer carries any of that:
              - the collector's log and stress, `sharp --debug -gclog`, `-gcstress <n>` (and `SHARP_GC=log`, `stress`, `census`).
                The VM made every new object test whether stress was on; that test is gone from it;
              - the VM's own counters and timers (where a thread's time went, why a function was not compiled), written to the
                file `SHARP_TELEMETRY_FILE` names;
              - for measuring compiled code (x64): `SHARP_JIT_MAP=<file>` writes a map of all machine code - each function's
                address and name, and which machine code belongs to which bytecode instruction - and, on Linux, the file `perf`
                reads for the names; `SHARP_JIT_COUNT=<file>` makes every bytecode instruction count itself; `SHARP_JIT_DUMP`
                writes a function's machine code to files;
              - the settings that change how the JIT compiles (`SHARP_X64_SLOT_HOMES`, `SHARP_X64_UNCHECKED` and the others).
          An option or a setting of the debug VM given to the VM is said, with what to run instead - not passed over. Timing a
          program's own functions (`sharpc -profile`) is not part of this: it runs on the VM, as before. `sharpc`, `hone` and
          the CLion plugin run the VM as they did. A version installed before this has one program, `sharp`, which is run as
          before; `sharp --debug` says that such a version has no debug VM. On Windows the two programs say what they are
          where Windows shows a program's name: "Sharp Runtime" and "Sharp Runtime (debug)" (sdb: "Sharp Debugger").
    # Language and compiler: collections walked by position, recursion
        * A NEW COLLECTION KIND, `indexed<t>`, WALKED BY POSITION. A class that is `indexed<t>` has `size()` and `[i]`, and
          `foreach` over it reads the size once and then `[i]` for each position, instead of asking for an array of all
          the items first (that is what `loopable<t>` does). A class that is both is always walked by position; the new
          warning W1057 (off unless `-wextra`) says so at the loop.
        * A FUNCTION THAT CALLS ITSELF GETS ITS OWN BODY PASTED INTO THOSE CALLS (`-O`; `-nself-inlining` leaves it out). The calls of a
          small recursive function are most of its time, and the optimizer only copied a function into its callers, never into itself.
          Now its body is pasted into its own calls up to 4 levels deep, and up to 450 bytecode instructions are added to it; the
          calls left at the bottom are ordinary calls, so the function still works for any depth. It is for small bodies without a loop
          of their own (a loop that is the recursion - a last-act call made a loop, or a call inside a loop - does not count): a body that
          does real work gains nothing from losing a call and only grows (quicksort was 7% slower, so it is left alone). Measured: `fib`
          2.5x faster, Ackermann 2.1x, `tak` 1.6x, binary trees 1.2x, a function that makes the same call twice (Towers of Hanoi) 43x
          (the pasted copies make the two calls of a function that changes nothing visible to common-subexpressions: it is called once);
          the numeric Benchmarks Game programs, the compiler compiling itself (which writes the same program) and recursion with bigger
          bodies are unchanged. A deep recursion goes deeper before the stack runs out (four levels share one frame). As with every inlined
          function, the pasted levels have no frames of their own in a stack trace. `-Oreport` says, for every recursive function, what
          was done and why it stopped (the levels, the size, a loop of its own, a body that is large, a `try`). The pasting itself is
          `body_paster`, shared with the ordinary inliner.
    # Standard library: packs, pooled coroutines, threads
        * `@packed` IS BACK, AS A COLLECTION THAT READS LIKE A LIST. A pack is `indexed` and `loopable`: `foreach(v in verts)`
          walks it with no array of items built, and the functions every collection has (`filter`, `map`, `sorted_by` ...)
          work on it. It has `add_all`, `first`, `first_or_null`, and `filter` (a new pack of copies); `remove(i)` keeps the
          order and is done with one block move per array; `remove_unordered(i)` moves the last record into place instead.
          Its blocks (`each`, `sum_of`, `count`) give an item for each record, not one item that moves along.
        * COROUTINES RUN ON REUSED FIBERS, AND `task.run { }` IS THE FAST WAY TO FIRE AND FORGET. With no change to the code that
          uses them, `launch` and `deferred` on the default pool and on a thread's dispatcher now run on fibers that are kept and
          reused: bursts of coroutines run about 2x faster (a scope with 20 children each 4.5x) and take a third to a quarter of the
          memory; one-at-a-time work, waits, channels and CPU-bound work run as before. Every guarantee stays (handle, result, exceptions,
          cancellation, scopes). At most two coroutines per thread of a pool run at once; one that WAITS (delay, join, await, a channel,
          a mutex, a scope's end) does not count. A queue that stands still gets more workers, doubling each time: within 2 ms
          when the running coroutines are polling with `yield()` for ones still queued, after 50 ms when a thread is blocked
          (`thread.sleep`, a call into C). `pooling.off()` / `pooling.on()` turn it off and on,
          `dispatchers.shared_pool().set_pooled(false)` for one dispatcher, `pooling.configure(settings)` sets how many run at once
          (`running`) and the rest, `pooling.stats()` says what it did, `pooling.on_reuse({ -> ... })` clears a program's own
          `localized` variables between coroutines (those of std.log, std.trace and std.metrics are cleared by the library; a thread
          that a coroutine pinned or gave another priority is put back). `task.run({ -> ... })` runs a block on the default pool with no
          job: no handle, result, cancellation or scope, 2x to 7x faster than `launch` for small tasks and far less memory; `task.set_running(n)`
          fixes how many run at once (0: elastic, the default: 2 at once, one more for as long as the tasks run for about 125 microseconds
          or more - `pool_settings.elastic_jobs`, 16 jobs in 2 ms, says where small ends). In a test with `test_dispatchers()`, a task is held with the rest and run
          in order by `work.run()`. Coroutines that wait for each other by polling with `yield()` start a little slower than before (64 of
          them: about 17 ms where it took 2 ms): a channel, `join` or a mutex is the way to wait, and `pooling.off()` brings the old start back.
        * `cpus.allowed()` ON WINDOWS NOW SAYS WHAT THE CALLING THREAD MAY USE (it read the whole program's CPUs, so a thread narrowed with
          `cpus.pin_thread` did not show). `cpus.reset_thread()` puts the calling thread back. A THREAD STARTED BY A PINNED THREAD KEEPS ITS CPUS
          ON WINDOWS TOO, as on Linux: `thread.start` hands the starting thread's CPUs on (a thread not narrower than the program hands nothing).
        * `async_handler.flush()` NO LONGER RETURNS BEFORE THE NOTE "log records dropped" IS WRITTEN. When the queue was empty and only that
          note was owed, the worker counted nothing as in progress, so flush() saw an idle handler and returned early.
    # Virtual machine and standard library
        * A PROGRAM THAT ENDS WHILE A DAEMON THREAD IS BUSY NO LONGER CRASHES ON WINDOWS. At the end of a program the VM freed the
          memory of the compiled code (the JIT's) while a daemon thread - which the program does not wait for, and which is meant to
          die with the process - could still be running in it: an access violation (`0xC0000005`) as the program ended, in about half the
          runs of a program with a busy daemon thread (an async log handler that was never closed was enough). The compiled code is left
          for the system to take back when the process ends.
        * THE POOL OF FINISHED FIBERS CAN BE READ AND EMPTIED. `gc.fiber_pool_bytes()` is how much the pool holds (the fibers of
          ended coroutines that wait for the next; `gc.memory_in_use()` and the memory limit count them), and `gc.clear_fiber_pool()`
          gives them all back: a flag is set, and the pool is emptied the next time it is used (a coroutine ends or starts, or its size
          is asked). A new system interrupt, `fiber_pool` (0x83), does both.

    runtime version: 4.1.15r21
    compiler version: 0.8.8
    debugger (sdb) version: 0.3.5

##### Version 0.8.5 (December 23, 2026)
    # Compiler
        * THE EDITOR'S CHECK (`-ide`) NO LONGER STOPS AT SYNTAX ERRORS. A file being typed is wrong more often than right, and until
          now one syntax error left the editor with no index at all (no completion, no navigation) until it was mended. The parser
          already goes on after each mistake; the check now goes on with the tree it left, so the run is `full`: the syntax errors
          are among the diagnostics, and the classes, functions, locals and names around the mistake are in the index. A build
          still stops at the first syntax error; the terminal says what it said. (`level: syntax-errors` is left for a run where
          no file could be read, or a stage failed on a broken tree.)
        * NON-NULL IS ENFORCED WHERE IT WAS NOT. Six holes that let a null into something that says it cannot hold one:
          - A local of a type that cannot be null (a class, an interface, an enum, a function, an array) written without a
            value must have one on every path before anything reads it, or the compiler stops (`E0729`): `n : node; if(c) { n = new node(); } use(n);`
            is refused. `excuse n : node;` says "trust me" as it does for a field, `node?` may be null; a variable written
            straight inside a `tests` group is a fixture that `before_each` fills and is left alone. An `asm` block that names a local counts as giving it its value.
          - `new node[5]` (items of a type that cannot be null, with nothing to put in them) is refused (`E0731`). Say that the items
            may be null with the new spelling `new node?[5]` (the type `node?[]`: an array whose items may be null; the array itself may not),
            or make every item at once: `array_of(5, { i -> new node() })`, `new node[] { a, b }`; `require_no_nulls(items)` turns a filled `node?[]` into a `node[]`.
            `node?[]` and `node[]` are different types: neither goes where the other is wanted. Numbers, `string`, `object` and generic `new t[n]` are as before.
          - `maybe as person` tests for null where the cast is (`nullptr_exception`, as `!!` does): the result is a `person` for certain.
          - `x := null;` is refused (`E0618`): `null` is no type.
          - A field read before it has a value is now also found through a call: a constructor or a field's value that calls a function of the class
            which reads a field not yet given a value (`E0727`), and a field written with a value that reads a field written after it. Handing the
            object out (`self` as an argument) while a field has no value is the warning `W1056`.
          - `excuse` is refused where it excuses nothing (`E0733`): on a number or `bool`, `string` or a number class, `object`, a type with a `?`,
            a variable written with a value, and a `const`. It stays for a class, interface, enum, function or array that cannot be null and is written without a value.
          - A static field or a global that starts from one written after it, or from itself through others, is refused (`E0732`).
        * The literal `""` used as a `string` is the ONE shared empty string, as an unset string field already was: `names[i] = ""`,
          an empty default (`label: string = ""`) and `return ""` no longer make a new 16-byte string each time the line
          runs. Nothing can be written into a string with no bytes, also not as a `char[]`, and the program never changes
          a string; a program that locks on or compares by identity two `""` should give them a string of their own.
          A longer literal is still a new string each time (it can be taken as a `char[]` and written into).
        * A constructor whose parameters ALL have defaults (`counter(start: long = 10)`) now counts as the constructor
          without parameters, so `new counter()` runs it with `start = 10`. Before, the compiler added an empty
          `counter()` next to it and `new counter()` called that one: the constructor's code never ran and its defaults
          were never applied. A class that leaves out `-> base(...)` gets the same: the default constructor of the class
          above runs, with its defaults. Two such constructors (`a(s: string = "hi")` and `a(n: int = 10)`) are ambiguous
          for `new a()` and for the implied base call: error E0503, where before the first one written was silently called.
          The same holds for any function called with no arguments that has two overloads with only defaults.
        * `list[i].x` and the like (a function that returns a small object read only at once) no longer make an object
          for every read: inlined bodies no longer share one slot for different values, so the object is removed. A view
          over an array of a million records reads as fast as the array itself.

    # Standard library
        * The one-call helpers that read a pattern from text keep the patterns they read, so calling one in a loop no longer reads
          the pattern again each time: `regex.is_match` and `regex.matches` (about 8 times faster for a short text), `glob.matches`,
          `glob.matches_ignore_case` and `glob.filter`, `text_pattern.matches`, and every date and time format or parse that takes
          a pattern (`date_time.format("d MMM yyyy")`, `date.format`, `time_of_day.format` ...; `date_time_formatter.of_pattern`
          gives the same formatter for the same pattern). The last 64 patterns are kept; a bad pattern still throws every time. A
          regex is used by one thread at a time, as before.
        * Coroutines take fewer locks. `dispatchers.shared_pool()` and `global_scope.root()` (both called by every top level `launch`)
          no longer take the global lock once they exist. A top level coroutine is counted (`global_scope.active_count()`) and no
          longer linked into the root job's list of children, so threads no longer queue on the root's lock twice for every
          coroutine. `job.join()` returns at once for a job that has finished. A coroutine that goes to wait (channel, delay, join)
          no longer locks its job twice: a cancel and the start of a wait find each other with a memory fence instead, and exactly
          one of them wakes the waiter. Ping-pong over two channels is about 19% faster, many sleeping coroutines about 11%.

        * `std.system#cpus`: which CPUs the program runs on. `cpus.count()` and `cpus.allowed()` say which it may use,
          `cpus.pin({ 0, 1, 2, 3 })` keeps the whole program to those CPUs (`cpus.pinned()` says what was set, `cpus.unpin()`
          puts the program back as it was), `cpus.pin_thread(...)` and `thread.current().pin(...)` pin the one thread, and
          `dispatchers.set_cpus(...)` keeps the default pool's workers on them. The numbers are written as arguments, a braced
          list or a `list<long>`. While the whole program is pinned, pinning a thread or the pool to a CPU outside that pin
          throws `illegal_state_exception` (the system would not run it there) instead of doing nothing. Linux and Windows;
          on macOS (no pinning) `pin` answers false.

        * A HANG IN COROUTINES THAT RUN ON ONE THREAD IS FIXED. Starting 100,000 unconfined coroutines that sleep and joining them hung
          about once in three runs: the waiter handshake (`std.io.fiber#waiter`) waited for the fiber that wakes it by giving the
          CPU to other threads, but that fiber was another fiber of the same thread (unconfined coroutines all run on the thread that
          waits for them), so it never got its turn. Both waiting loops now let the other fibers of the thread run as well.

    # Virtual machine
        * FINISHED FIBERS ARE REUSED. A fiber that has ended keeps its struct, stack, frames and registers in a pool, and the next
          fiber that is started takes one instead of allocating and clearing four blocks. A stack or list of frames that grew to
          more than twice the size a new fiber starts with is not kept (a new one of the starting size takes its place), so one
          deep recursion does not leave a big stack behind. The pool is limited by BYTES (16 MB), not by a number; a fiber that does
          not fit is freed as before, and pooled fibers are not counted against the memory limit. A fiber
          has a debugging flag `isReused`, false when it was made new and true from the first time it was taken from the pool, for
          the rest of the life of that memory. Starting 200,000 coroutines in waves of 500 is about 16% faster.
        * A NEW FIBER IS ABOUT 2.8 KB, DOWN FROM ABOUT 4.8 KB. A fiber started with room for 200 stack slots and 24 calls; a survey of
          390,000 coroutines found that they touch 41 to 80 slots and are 9 to 12 calls deep, and 99.9% of them fit in 100 slots and
          12 calls, which is what a fiber now starts with (a fiber that needs more grows, as before, by at least doubling). Starting
          100,000 fibers at once is about a third faster and takes 40% less memory. The ceiling of a fiber's stack is unchanged
          (16 MB, `-istack`).
        * A PROGRAM THAT USED COROUTINES ENDS ABOUT 200 MILLISECONDS SOONER. At the end the virtual machine waits for its other threads
          to finish (the collector's, and the pool's idle workers). That wait spun a whole core for tens of milliseconds before it
          ever slept, and the first stop signal it sent does not wake a thread parked in the scheduler, so each worker cost a full
          round of waiting. It now reads the thread's end with an atomic load, sleeps a moment between reads and sends the wake-up at
          once.
        * `lock(x) { }` IS CHEAPER: an uncontended lock takes about 16 nanoseconds, down from 43. Three things went. Taking a free
          lock is one compare-and-swap of its owner instead of a pass through one global mutex. The end of the block finds its lock in
          the fiber's own list of held locks (the innermost one) instead of looking it up. And each thread remembers the locks it
          found last, so a block no longer takes the table's mutex and does a hash lookup: a lock leaves the table only when its
          object died in a collection (every thread stopped), and the collector then makes every thread forget what it remembered.
          Four threads locking one object 4,000,000 times in all went from 492 to about 145 milliseconds.
        * THREADS NO LONGER SLEEP ON THE SCHEDULER'S LOCK AT ONCE. Every thread that runs coroutines takes the scheduler's lock for each
          coroutine it starts and ends, for a few hundred nanoseconds; a thread that found it taken went to sleep on it (a system call
          to sleep and another to be woken) and the cost was many times what it waited for. It now looks for up to 20 microseconds,
          with a pause between attempts, before it sleeps (it does not look when the program may run on one processor only: a
          machine with one, or a program pinned to one). On four threads, starting 100,000 coroutines went from about 380 to about 130 milliseconds (on one thread it takes about 200), a pool of
          waves of 200,000 coroutines from about 840 to about 270, and 1,000,000 items through a channel from about 365 to about
          235. Four threads used to be slower than one for all three.
        * STARTING A THREAD takes about 70 microseconds, down from about 1.2 milliseconds (measured on Linux). The
          starter waits until the new thread has left the "started" state, and it read that state with a plain read that could be
          kept in a register, so it only noticed the change after its one millisecond sleep. It now reads it with an atomic load
          and gives the CPU away between reads. Starting 500 threads went from 586 to 41 milliseconds.
    # Documentation
        * `AI.md` (repository root): ONE file to hand to any AI model so it can write Sharp: how to find out whether Sharp is installed
          and how to install and update it, the language, classes, the core library, dependency injection and tests, concurrency, web
          and data programs, and a list of the mistakes a newcomer makes. Every example in it was compiled with the compiler.
        * Stale text corrected where it said the opposite of what the compiler does: the legacy grammar notes (varargs, `\u`, injection
          in the library), the lambda note in the sync manual, the channel examples, the old `decimal` number type in library comments,
          which functions a list of numbers has, and which exception `/` by zero throws.

    runtime version: 4.1.13r21
    compiler version: 0.8.5
    debugger (sdb) version: 0.3.5

##### Version 0.8.3 (December 21, 2026)
    # Compiler
        * `name : string;` with no value starts as ONE shared empty string, not a new empty string for every object: an
          object with two unset string fields is 24 bytes, not 56. Nothing can be written into a string with no bytes, and
          the program never changes a string. (A program that locks on a string it never gave a value, or compares two of
          them by identity, should give it one: `new string()` is still a string of its own.)
        * A source file that does not exist no longer makes the compiler look hung: to suggest the nearest name
          (`did you mean main.sharp`) it read every file of the whole tree below the folder before looking at how many
          there were, so a mistyped path under `/mnt/c/Users` or `C:\` read a whole drive. It lists the one folder
          now, with no suggestion when it cannot.
        * `-O` four more optimizations:
            - **A static that nothing changes is a constant.** `static scale : long = 10` that is written once, by
              its class's static part with a known number, and by nothing else in the program, is read as `10`: no load, and
              the loop passes see a number (`for(i : long = 0; i < config.size; i++)`, `if(config.verbose)`). A static
              that is never written is 0. `@unoptimized` on the field (or on its class) keeps it a field - for a program
              that changes it in a way the code does not show (`std.reflect`, a native library). Module-level variables
              take no annotation, so they are always folded when nothing writes them. `-nconstant-statics` leaves it out.
            - **Tail recursion is a loop.** A function that returns the call of itself
              (`return factorial(n - 1, acc * n)`) reuses its frame: no stack to run out of (a million levels), no call
              and return in each round, and the loop passes see it. The stack trace of an exception no longer shows
              every level. A call that does something with the result (`1 + f(n - 1)`), and a function with a `try` or a
              `lock`, are left as they are. `-ntail-recursion` leaves it out.
            - **A test in a loop that cannot change is made once.** `for(...) { if(flag) { a } else { b } }` with a `flag`
              the loop never writes becomes `if(flag) { for(...) { a } } else { for(...) { b } }`: each copy has no test
              in it, and the checks of an array are taken out of each. For an innermost loop of at most 80
              instructions; at most three loops of a function. `-nloop-unswitching` leaves it out.
            - **Algebraic simplification.** `x - x`, `x ^ x` are 0, `x & x` and `x | x` are x, `x | 0`, `x ^ 0`,
              `x & -1`, `x << 0`, `x >> 0` are x, `x & 0` is 0, and a whole number compared with itself is known
              (`x == x` is 1, `x < x` is 0): what inlining and generic code leave behind. Decimals are left alone
              (NaN is not equal to itself).
            - **A position `base + j` in a loop steps along.** In `for(j : long = 0; j < n; j++) { h[hb + j] += x * w[row + j]; }`
              the two sums are no longer made again in every round: each is a counter of its own, set once in front of
              the loop, and `j` (read by nothing else) is not counted any more - the loop tests the first position
              against `hb + n`. Only for the fast loop of the array guards, whose checks say that no sum wraps round, and the
              loop is left before the sums are made when no round would run. `-nindex-strength` leaves it out.
        * `-O` and the `int` loop: a loop on a 32-bit `int` is now optimized like the same loop on a `long`. The
          step of an `int` counter and the sum of an `int` accumulator are cut to 32 bits, and every loop
          pass only knew the plain `long` step: `for(i : int = 0; i < 1000000000; i++) { }` was run to the end
          (570 ms, 4 ms now) and a function that adds up `int`s was a loop for a billion rounds (580 ms, 4 ms
          now, the same wrapped result). Three changes: a cut that repeats the one just made is dropped; a counter
          that cannot pass the end of an `int` (its bound is a constant that fits, or an `int` the test compares
          it with, for `<` and `>`) is stepped without a cut, which also lets the range checks of an array be
          taken out of such a loop; and the formula for a sum is made for an `int` accumulator and cut once.
          A loop bounded by `sizeof(array)` or `<=` with a variable keeps the cut (the length of an array can
          be more than an `int`, and the bound may be the largest one), and a sum of cut values added into a
          `long` stays a loop. `-nint-counters` and `-nrepeated-cuts` leave the two passes out.
    # Standard library
        * **Breaking:** a thread has one sleep: `thread.sleep(milliseconds)` or `thread.sleep(duration.of_seconds(2))`.
          `thread.sleep_real` and `thread.sleep_micros` are gone; for less than a millisecond write
          `thread.sleep(duration.of_micros(250))` or `thread.sleep(0.25)`.
        * `thread.sleep(duration)` sleeps the part below a millisecond too (it was dropped: a duration of 500
          microseconds did not sleep at all).
        * `http_server` on Linux: the system watches the open connections (epoll) and whichever worker is free answers
          the one that speaks. A connection that is silent costs nothing, and a handler that waits holds its own
          worker and nothing else. Before, each worker owned connections and asked about all of them at every turn,
          and under many connections coming and going some were not answered for seconds. Windows is as it was.
        * `socket_watch` (std.net): many sockets watched by the system for many threads - each told to it once, and it
          says which have spoken (Linux; `socket_watch.available()` says whether).
        * `db_pool`: a caller that has to wait for a connection sleeps, and is handed the connection that comes back -
          the one who has waited longest first. Before, the callers looked again every millisecond in the order of
          their tickets, and a pool with a queue gave out about one connection a millisecond whatever its size.
        * PostgreSQL: with no `sslmode` given (prefer), a server whose certificate is not accepted - any database on
          127.0.0.1 - is talked to without TLS, as one that offers none is. It failed to connect. `require` and
          `verify` fail as before.
        * PostgreSQL: a statement without values that reads or changes rows (select, with, insert, update, delete,
          values) is kept by the server like one with values, and is not read and planned again at every run. A text
          with a `;` in it (several statements) and the other kinds (begin, set, listen ...) go as before.
        * `http_server`: `it.answer_later()` - the handler returns without an answer, and whoever has the exchange
          gives it (`it.json(...)`, `it.status(...)`) and calls `it.send()`, from any thread. No worker is held while
          the request waits, so thousands can wait for one piece of work that answers them all. (On Windows the
          worker waits for `send()`: the same meaning, without the gain.)
        * `batcher<t>` (std.sync): many small pieces of work done together. `add(piece)` hands one in and returns;
          a few threads take what has gathered - after at most a window of milliseconds, at most so many - and do
          all of it in one go: one statement to a database for a hundred requests, not a hundred.
        * `pool.batch()` (and the `batch()` of a connection held with `with_connection`): several statements in one
          round trip. `batch.sql(...)` adds one, with its values as always; `batch.run()` sends them all and gives a
          result for each. PostgreSQL gets them as one pipeline; they are one transaction, so a statement that fails
          ends the batch and nothing of it stays. SQLite and MySQL run them one after the other, in a transaction.
        * SQLite: a statement that changes rows and is run for its rows says how many it changed (it said 0).
        * A socket has a time for its reads and one for its writes (`tcp_socket.set_read_timeout`,
          `set_write_timeout`; `set_timeout` sets both). `http_server` tells the system each once for a connection,
          not twice around every answer.
    # Virtual machine
        * **A class instance has an 8-byte header, not 16.** An instance (and the statics of a class) no longer carries a
          count and a hash word: its length is its class's, and its identity hash is kept in the spare bits of the header
          word (27 bits). Arrays and strings keep their 16 bytes - they have a count of their own. Every instance with 16 bytes
          of fields or more is 8 bytes smaller: a class with one `long` or a boxed number 16 bytes (was 24), `point` of two
          `int`s 16 (24), a record of a few references and numbers 8 less. MEMORY, measured on one whole customer order (the
          customer with an address, four line items and five strings): 584 -> 528 bytes of live heap, **10% less**; a
          million of them take 582 -> 533 MB of the whole process, **8% less**. The same program in Java 21: 608 bytes
          of live heap (Sharp: **13% less**), and 636 MB of process memory at the smallest heap Java will run it in or 843 MB
          with its defaults (Sharp: **16% and 37% less**).
          Nothing in a program changes; the free-block mark of the heap moved into the header word (an instance's second
          word is now a field), the class's word count is a table by class id, and compiled code reaches fields at +8 and
          elements at +16 (`OBJECT_FIELDS_OFFSET`, `OBJECT_ELEMENTS_OFFSET`; `OBJECT_DATA_OFFSET` is gone). The native
          interface does not show the layout and is not changed.
        * Machine code (x64): FASTER LOOPS OVER ARRAYS - a small neural network trained in a plain loop took 39% less time
          (4.1 s -> 2.5 s), a copy or a multiply-add over an array about 30 - 50% less. Fewer instructions for a loop over arrays - the loop of `y[j] += k * x[j]` was 19 instructions
          for each element and is 11 (C++ one at a time: 7), the loop over a layer of a network 22 and now 13. An element is
          addressed as `[array + index * size + 16]`, with the array's address and the index taken from their registers (no
          `lea` first, no copy of the index); the address of an array that a loop reads or writes stays in a CPU register of
          its own for the whole function (it is a copy: the slot in memory is always right, and every store the code makes to
          a slot's object writes the copy too); a decimal add or multiply that has the answer as one of its operands is
          computed in that operand's register, and on a processor with AVX the three-register forms leave out the copy of
          the left side.
        * `sharp -youngmem <size>`: how much new memory the program makes between two garbage collections (8M unless
          said). More is fewer collections, each a little longer - for a program of many threads, a server above all.
          The memory limit is always the young memory and a quarter more at least: with no `-mem` it is raised to
          that, and a `-mem` that is smaller is an error that says what it has to be.
        * bcrypt, scrypt, Argon2 and PBKDF2 no longer hold up the garbage collector: a collection used to wait until
          the hash was done (tens of milliseconds), and with it every thread of the program.
        * A thread that had nothing to run for long the last time goes to sleep at once the next time, and does not
          look for work for a moment first. The look is for coroutines that hand work to each other; a thread that
          waits for a database connection only spent processor time on it.
        * `-gclog` says for every collection how long it took to bring the other threads to a stop.
    # Debugger (sdb)
        * The full-screen view (the boxes: output, sdb, source, locals, calls) is there on Windows too, in Windows
          Terminal and the console window. Until now sdb on Windows was always text that scrolls.
        * When sdb is at a terminal and uses the plain view without `-plain` having been given, its first line says
          why (the terminal is smaller than the boxes need, say).

    runtime version: 4.1.12r21
    compiler version: 0.8.3
    debugger (sdb) version: 0.3.5

##### Version 0.8.1 (December 19, 2026)
    # Standard library
        * **Breaking:** `millis` is spelled `mills` in every name, as `utc_mills()` already was: `to_mills()`,
          `of_mills(...)`, `plus_mills`, `minus_mills`, `clock.mills()`, `elapsed_mills()`, `remaining_mills()`,
          `measure_mills { }`, `advance_mills` / `set_mills` / `latest_mills` of the test time, `attr.mills(...)` and the
          rest, and a parameter called `millis` is `mills` (it matters when the argument is given by name). The old
          spelling is gone.
    # Tools
        * hone 0.2.4: `hone update all` updates every installed package (in a project: every package of it), which
          `hone update` with no name already did; the word says it out loud. Outside a project it now says how many
          packages it is checking, lists only the ones that will move with the version each moves to (the rest are
          counted: "11 packages are up to date"), asks once, prints a line for each as it is done (`[2/4] ... updated`)
          and ends with a report: `3 updated, 1 failed, 11 up to date`. An update that fails no longer stops the ones
          after it: it is in the report with its reason, and the command then ends as an error.
        * CLion plugin 0.5.24: the plugin finds a Sharp that hone installed (the versions side by side in
          `versions/<version>/`), and uses the version in use, as the command line does. Before, it looked only for
          the older layout, found nothing, and every check ended in "Sharp analysis failed".

    runtime version: 4.1.9r21
    compiler version: 0.8.1
    debugger (sdb) version: 0.3.4

##### Version 0.8.0 (December 18, 2026)
    # Language
        * A parameter can have a default value: `def pad(text: string, width: long = 8, with: char = ' ')`. A call
          may leave such a parameter out. The default is any expression, worked out when the call runs, each time
          the parameter is left out; it is written without `self` and without the other parameters. One function
          with defaults replaces a family of overloads; where both exist, the one that takes the call as it is
          written is chosen.
        * An argument can be given by the name of its parameter: `pad("a", with: '*')`. Values by position come
          first, named ones after them, in any order. The block behind a call is the value of the last parameter:
          `repeat(times: 3) { ... }`. Constructors and `-> base(...)` take them too. The values of a call are worked out
          in the order they are written, also when the names put them in another order than the parameters.
        * The last parameter of a function can take any number of values: `def total(values: long...)`, called as
          `total()`, `total(5)`, `total(1, 2, 3)`. Inside the function the values are one array (`long[]`). One array
          given there is handed over as it is. A generic function takes its type from the items: with
          `def gathered<T>(items: T...) : list<T>`, `gathered(1, 2, 3)` is a `list<int>` and `gathered("a", "b")` a
          `list<string>`.
        * The type a block gives back no longer has to be written for a function of a generic class:
          `people.map { it.name }` (it was `people.map<string>() { it.name }`), `people.group_by { it.city }`.
        * Functions of one name that differ only in what they want back from a block are told apart by the block:
          with `key_of(p, number: (person)(double))` and `key_of(p, text: (person)(string))`, `key_of(p) { it.age }`
          is the first and `key_of(p) { it.name }` the second. Before, the first was always taken and the second
          call was an error. A block of several statements, and functions of which one wants nothing back, still
          mean the first.
        * `in` is an operator: `if("ana" in names)`, `if("@" !in email)`. `item in holder` asks the holder's
          `contains(item)` - a list, a set, a string (a piece of its text), a range, a class of your own with a
          `contains` - and a map for its keys. `!in` is the opposite answer.
        * `counts[word] += 1` and `counts[word]++` work on an object: any class with an `operator[]` that gives a
          number and a `put(key, value)` for the same key takes `+=`, `-=`, `*=`, `/=`, `%=`, `++` and `--` on
          `object[key]`. The value is read with `operator[]` and stored with `put`; the object and the key are
          worked out once. (`object[key] = value` already called `put`.)
        * A function that implements another (an override, a function of an interface) has the defaults of the
          function it implements and writes none of its own (E0522).
        * `f(name = value)` is still an assignment and an error; its message now shows the call written with colons.
        * Text in quotes says a type parameter is a `string`, as it does for `x := "a"`: `pair("http", 80)` is a
          `pair<string, int>` (the text was taken as an array of characters).
    # Compiler
        * A new warning, W1055, for a number with a fraction given to a whole-number type without a cast:
          `n : long = 2.5;` or `day.plus_days(1.5)`. The fraction is dropped, as before; the warning says so and shows
          the number that is stored. `2.5 as long` says the cut is meant and stays quiet, and so does `2.0`. It is
          of the kind `cast` (`-wcast` turns it off) and is meant to become an error.
    # Standard library
        * Text answers in the type that fits. `length()`, `index_of(...)`, `last_index_of(...)`, `count(...)` and the other
          positions and counts of a string are a `long`; `char_at`, `first`, `last` (and their `_or` forms) a `char`;
          `to_int()` an `int`, `to_long()` a `long`, `to_bool_or(...)` a `bool`, and `string.of_bool` takes a `bool`. They were
          all a `double`. THIS CHANGES WHAT A PROGRAM COMPUTES: `text.length() / 2` now divides as whole numbers (5 / 2 is 2,
          it was 2.5). Write `text.length() / 2.0` for the fraction.
        * `to_long()`, `to_long_or(...)` and `number_parser.parse_long` read the whole range of a `long`
          (-9223372036854775808 .. 9223372036854775807); they stopped at 9007199254740991.
        * std.time counts in whole numbers. Every part of a date or time (`year()`, `day()`, `hour()`, `nano()` ...), every
          `to_...` and `..._part()` of a duration, `compare_to`, the epoch seconds and the amounts given to `of(...)`,
          `plus_days(...)`, `of_minutes(...)` and the rest are a `long` (they were a `double`). A fraction stays where one is
          meant: `duration.of_seconds(1.5)`, `to_fractional_seconds()`, and one duration divided by another. A fraction
          given to a whole amount (`plus_days(1.5)`) is no longer refused with an exception: it is cut like any number
          given to a `long`. `to_nanos()` and `to_micros()` refuse a duration too long for a `long` instead of rounding.
        * `range` counts in whole numbers: `foreach(i in range.until(0, n))` gives a `long` (it was a `double`). A range
          with a fraction in its bounds or step is the new `double_range`: `new double_range(0, 1, 0.25)`.
        * `process.exit_code()` is a `long` (it was a `double`).
        * JSON: `json_value.as_int()` is an `int` and refuses a number that does not fit one; `as_long()` and
          `long_or(name, fallback)` are new. `as_number()` and `number_or` stay a `double`.
        * The functions of a collection that only walk its elements - `filter`, `map`, `any`, `all`, `none`, `count`,
          `first`, `find`, `fold`, `reduce`, `group_by`, `partition`, `distinct`, `sorted_by`, `zip`, `for_each`,
          `to_list` and the rest - belong to every collection, not to a list alone: `tags.filter { it.starts_with("x")
          }` on a `hash_set` needs no list first. What they make is a list. The functions that need positions
          (`take_last`, `slice`, `binary_search`, `reversed` ...) stay a list's.
        * One name for joining: `parts.join(", ")` on a list, a set or any other collection; each element is turned to
          text as `"" + element` would, so it follows a filter or a map: `people.filter { it.active }.map { it.name
          }.join(", ")`. `parts.join(", ") { it.name }` joins what a block gives. `join_to_string` and
          `string.join_list` are gone; `string.join(separator, array)` stays for an array, which has no functions of its
          own.
        * `list_of(1, 2, 3)`, `set_of("a", "b")` and `map_of(pair("http", 80), pair("https", 443))` make a list, a set
          and a map from the values written; `pair(a, b)` makes a pair without `new`. An array given to `list_of` or
          `set_of` is taken as the values.
        * A map is read and written with brackets: `price := prices["apple"]`, `ages["ann"] = 31`, `counts[word] += 1`,
          on `hash_map`, `flat_hash_map`, `linked_hash_map`, `tree_map`, `hash_table` and `dictionary`. Reading a key
          that is not there stops with `no_such_element_exception` naming the key; `at(key)` still gives null. For a key
          that may be new: `counts[word] = counts.get_or(word, 0) + 1`.
        * `at_or_default(key, fallback)` on maps is called `get_or(key, fallback)`; the old name is gone.
        * A file is read or written in one call from its path: `file.read_text("a.txt")`, `file.read_lines("a.txt")`,
          `file.write_text("out.txt", text)`, `file.append_text("log.txt", line)`.
        * `/` joins paths on a `file`: `home / "logs" / "app.txt"`.
        * `f.lines()` gives a file's lines read as they are asked for: `f.lines().for_each { line -> ... }` and `next()`
          hold one line at a time. `foreach(line in f.lines())` works too, but takes all lines first.
        * Open, use and close in one block: `f.write { out -> out.write_line("a"); }` (`f.write(append: true) { ... }`
          adds to the file) and `f.read { reader -> ... }`. The file is closed when the block ends, also when it throws.
        * `dir.glob("**/*.sharp")` finds the files below a directory that match a pattern; `dir.walk(max_depth: 2,
          files_only: true)` takes its options by name.
        * Fixed: `print`, `println`, `eprint` and `eprintln` print a whole number with every digit.
          `println(9007199254740993)` printed `9007199254740992`.
        * JSON keeps a whole number whole. A number written without a fraction that fits a `long` is read, kept and
          written digit for digit: a field `id : long` of a class with `@json`, an item of a `list<long>`, a parsed
          `json_value` (`as_long()`, `is_whole_number()`), a value put in with `put_number` / `add_number`. Above 2^53
          they were all rounded to the nearest `double`: 9007199254740993 came back as 9007199254740992.
        * Parsed JSON is read with brackets and walked with a loop: `port := doc["server"]["ports"][1].as_long();`,
          `foreach(tag in doc["tags"]) { ... }`. A member or position that is not there is a `json_exception`; `find`
          and `at_path` stay for what may be missing.
        * A class with `@json` writes itself over several lines: `user.to_json(pretty: true)`.
        * A one-line request reads its answer into a class with `@json` and sends one: `u :=
          http.GET(url).json<user>();`, `http.POST(url) { it.json(wanted); }`; a JSON array is read with
          `json_list<user>()`.
        * Fixed: whole numbers above 2^53 were rounded in requests, so `.path("id", 9007199254740993)` asked for
          `/users/9007199254740992`. `path`, `query`, `form` and `json(name, value)` on `http_request` and
          `http_service` write a whole number digit for digit, and so do the functions of an `@api` interface with
          `long` parameters.
        * A length of time from named parts: `duration.of(hours: 1, minutes: 30)`. One time minus another is the time
          between them: `took := finished - started`. A date or time writes itself in a pattern and is read from one:
          `day.format("dd/MM/yyyy")`, `date.parse("07/12/2026", "dd/MM/yyyy")`.
        * What waits takes a `duration` as well as milliseconds: `thread.sleep(duration.of(seconds: 2))`,
          `silence_timeout(...)` on a request, an `http_service`, an `@api` client and an `http_client`, and the waits
          and limits of `retry`. The millisecond forms are unchanged.
        * A thread is started from a block: `t := thread.start { work(); };`, `thread.start(name: "indexer") { index();
          }`. A list is worked on in parallel: `scores := files.parallel_map { score(it) };` gives the results in the
          order of the items, and `parallel_for_each { }` does the same without results. `results := await_all({a, b});`
          waits for several background results.
        * A CSV file is read straight into objects and written from them: `people := csv.read<person>(new
          file("people.csv"));`, `csv.write(new file("adults.csv"), people.filter { it.age >= 18 });`. The header row
          names the fields. `csv.rows(f)` gives the rows for a loop, `row["name"]` the field under a header and `row[0]`
          the field at a position. The settings are given by name: `csv.rows(f, separator: ';', trim: true)`.
        * A database row is indexed the same way: `row["name"]`, `row[0]`. SQL values are read with `integer()` (a whole
          number, exact) and `float()` (a number with a fraction): `count := db.sql("select count(*) from
          users").integer();`, `price := row.float("price");`. `number()` and `whole()` are gone with their `_at`,
          `maybe_` and `_or` forms, which are now `integer_at`, `float_at`, `maybe_integer`, `maybe_float`,
          `integer_or`, `float_or`.
        * `statistics` takes a `list<long>` or `list<double>` as well as a `double[]`: `statistics.median(nums)`.
          `rand_pick` and `rand_shuffle` take any array or list and give back the item's own type: `c :=
          rand_pick(cards);` (`rand_pick_object` and `rand_shuffle_objects` are gone).
        * One companion for every annotation that wraps a call: `name_()`. `@cached`, `@retry` and `@async` no longer
          write a function each; a function with any of them gets `<name>_`, which does what all of them say, in the
          order they are written - the top one outermost: `@cached(timeout: 60000) @retry(times: 3) def find_user(name:
          string) : user`, then `store.find_user_("ann")` looks in the cache and on a miss tries up to three times.
          `find_user("ann")` stays the function as written. The comment on the companion lists the annotations in that
          order, for completion and hover. What does not fit is an error of the build at the function: an annotation
          that changes the result type (`@async`) anywhere but on top, a class with a `<name>_` of its own, an interface
          nothing implements.
        * `@wraps` in front of an annotation makes it one of them (`@wraps annotation timed on function`): its generator
          writes one layer with `function.layer<timed>(target)` of std.generate - the layer's head, its comment and the
          call of what comes next - and it works beside the library's wherever a program writes it. `@changes_result`
          beside it is for a layer that gives another result type. A generator can read a function's annotations as they
          are written, in order: `function.written_annotations`.
        * `@retry` in front of a function: its companion tries the call again when it throws: `@retry(times: 3, backoff:
          100) def fetch_report(day: date) : report`, then `source.fetch_report_(today)`. `on: { http_exception }` tries
          again for those exceptions only. Nothing is imported to write it.
        * `@cached` in front of a function: its companion keeps the result for the same arguments: `@cached(timeout:
          60000) def find_user(name: string) : user`. `timeout` is how long a cache is good for, in milliseconds: when
          it is over the cache is closed and an empty one takes its place; without it the cache lasts as long as the
          object. The results are kept by a `cache_store<t>` (`store`, `retrieve`, `close`): `default_cache_store` in
          memory unless `store:` names a class of the program's own. An argument is a number, a bool, a string or an
          object of a `@data` class. (`import (std.cache.cached)`.)
        * `@async` is an annotation of `std` itself and goes in front of any function: its companion runs the call on a
          coroutine and returns at once with a deferred (a job for a function that gives nothing): `@async def
          build(day: date) : report`, then `d := source.build_(today); ... d.await()`. It is written above `@cached` and
          `@retry`. Nothing is imported to write it. On a route of a `@server`, and in an interface without `@api`, it
          is still an error of the build.
        * std.net.api: the client's function without waiting is `<name>_` (it was `<name>_async`):
          `client.user_("octocat")` gives the deferred. `@cached` and `@retry` go below `@async` in an `@api` interface
          and the client's companion does all three.
        * std.ipc: what `start()` and `pool(n)` of a `@child_process` class give back no longer has an `_async` form of
          every function. A function with `@async` in front has its companion there - `worker.add_(4, 5)` gives the
          deferred - and `@async` in front of the class gives every public function one. `@cached` and `@retry` work on
          the calls to the child the same way.
        * `@jobs` in front of a class makes scheduled jobs of its functions: `@cron("0 0 3 * * *") def backup()`,
          `@every(60000) def heartbeat()`; the class gets `start()`, `stop()` and `schedule_on(scheduler)`. (`import
          (std.schedule.jobs)`.)
        * The two-number `retry(times, wait)` of `http_service` and of an `@api` client is gone:
          `retry(retry.times(n).exponential(wait, 2, 0))` is the one way.
    # Virtual machine
        * The VM's JSON reader and writer take a whole number as a 64-bit whole number, for a field, a list and a parsed
          value (the library entry above).
        * Faster: the length of an array is one load again in JIT code. Since 0.7.15 every `sizeof` first looked whether
          its value was an object with fields, which also cost the JIT what it knew about the array in a loop; loops
          over arrays were up to 75% slower (matmul 1.5 s, was 2.7 s; base64 decoding 1.9 s, was 2.3 s). The compiler
          now says when a value is an array by its type, and only a `sizeof` of something that may be an object takes
          the longer way.
    # Tools
        * The CLion plugin (0.5.23) understands default values, arguments given by name, `...` parameters and `in` /
          `!in`: parameter info shows defaults and follows the name being typed, `name:` is offered inside a call, hints
          skip named arguments, hover and the structure view show the declaration as written.

    runtime version: 4.1.9r21
    compiler version: 0.8.0
    debugger (sdb) version: 0.3.4

##### Version 0.7.16 (December 18, 2026)
    # Virtual machine
        * A long-running program takes far less memory from the system. The object heap used to hold on to pages that
          were mostly empty and ask the system for new ones instead; a thread now goes on in the page it was filling,
          and mostly empty pages are used again before new ones are taken. A web server under load that took 160 MB
          after two and a half minutes, and kept growing, takes 50 MB, with the same objects alive. Small objects are
          also made a little faster.
    # Tools
        * A release now stops before anything is built when the change list's section below it was never published (a
          build that failed, a version only tagged): the release page shows one section, so that section has to be
          merged into the new one first.

    runtime version: 4.1.8r21
    compiler version: 0.7.16
    debugger (sdb) version: 0.3.4

##### Version 0.7.15 (December 18, 2026)
    # Language
        * **Breaking:** `int`, `long`, `double`, `bool` and the other number names are now plain values (what `_int32`,
          `_int64`, `decimal` were; those names are gone, and `byte` is another name for `uchar`). The old classes are
          now `int_ref`, `long_ref`, `double_ref`, `bool_ref` and so on: use them only when a change must be seen
          through another reference. `i := 5` now makes a plain `int`, or a plain `long` when the number needs more than
          32 bits, and `1.5` a plain `double`. Rebuild every program.
        * A new warning says when a local `long_ref` (or another number object) is never shared, so a plain `long` would
          do the same; the IDE offers the change.
        * `def main() : int` and `def main(args: string[]) : int` return a plain `int`, and a thread's function returns
          a plain `int`.
        * Objects are smaller: a field takes only the bytes its type needs (a `bool` 1, an `int` 4, a `long`, a `double`
          or a reference 8), and the compiler packs each class's fields together, the biggest first, filling the gaps
          the classes above it left; static fields are packed the same way. An object of eight `int` fields went from 80
          to 48 bytes, one of eight `bool` fields from 80 to 24. Programs must be built again (the program file
          changed), and data saved with `std.export` before this change cannot be read back.
        * An `asm` block can write every instruction of the virtual machine: the fast slot forms (`add_s [total],
          [total], [step]`), the jumps on a slot or a small number (`jlt_k [i], 10, @again`), the field forms, the jump
          and value tables, `wdiv`, `dexp` and the rest. Fields are named, never written as numbers: `getf_s [x], [p],
          $point[x]` finds where the compiler packed `x` and how big it is. An operand that is not what the instruction
          takes (a field holding an object where a number field is needed, a number too big for the instruction) is
          reported where it is written.
        * A new warning, W1054, says when a whole number is given without a cast to a narrower type (a `long` into an
          `int`) and might not fit, since what does not fit is cut silently. Writing the cut as a cast (`total as
          int`) says it is meant; values that always fit (`x & 0xff`, `x % 100`) stay quiet. `-wcast` turns it off
          with the other cast warnings. A redundant cast inside a generic class is no longer a warning, as another
          instance of the class may need it.
    # Library
        * `flat_hash_map<k, v>` in std: a hash map kept in three plain arrays (open addressing), with the everyday API
          of `hash_map`; it makes no object per entry, so it takes about half the memory per entry and its puts and
          lookups are faster.
        * The standard library gives and takes plain numbers where nothing shared them: `utc_mills()`, `nano_time()`,
          `rand()`, `rand_int`, `rand_double`, `set_seed`, `string.at(i)`, `read_char()`, a thread's `get_id()` and
          `get_exit_code()`, `platform_info.bits()`; `to_int_or_null()` and the other `_or_null` parsers give `int?`,
          `long?`, `double?`, `bool?`; and every function that took a number object (`list.at(i)`, `exit(code)`, the
          positions of text functions) takes the plain number. With both std.io.fiber and std.io.coroutines imported,
          `delay(n)` must say which one it means.
        * `expect_null` and `expect_not_null` take a number that may be null.
        * An `@api` function with `@address` no longer needs a `base_url`: the request goes to the address exactly as
          given. A route function without a `base_url`, and an `@address` that is not a whole `http://` or `https://`
          address, now throw errors that name the function.
        * `retry(...).per_try(ms)` limits each try to that many milliseconds in all; on an `@api` client or
          `http_service`, a try that runs out is a timeout and is tried again like one. An `http_exception` (and so
          `http_timeout`) now says how many tries were made in `attempts`.
        * `retry(times, wait)` on `http_service` and `@api` clients is deprecated: `retry(policy)` is the one way to
          retry.
        * `timeout(ms)` on `http_request`, `http_service` and `@api` clients is now `silence_timeout(ms)`, which says
          what it limits: how long the server may be silent, not how long a request may take.
        * `test_dispatchers()` in std.testing holds the work of `dispatchers.io()`, `dispatchers.default_pool()` and a
          plain `launch { }` until the test runs it, or makes each of them a dispatcher the test chooses;
          `test_dispatcher()` moved from std.guikit.testing to std.testing, provides itself, and has `run_work()`.
        * **Breaking (small):** positions and counts take `long`, as `size()` gives one: `substring`, `at`, `put`,
          `insert`, `remove_at`, `sub_list` and `[]` of the lists, `memcopy` and `copy`. Code passing an `int` is
          unchanged.
        * A `list` takes less memory: a new one holds no room for elements until the first is added, then room for 4,
          and it doubles as it grows.
        * The standard library compiles with almost no warnings (`-wlib`): one, down from over a thousand.
    # Tools
        * The debugger (sdb) shows the number types by their new names.
        * The CLion plugin (0.5.22) knows the new number names, shows what `x := 5` makes, renames across files without
          counting the code the compiler writes for itself, completes an annotation's values when the library has one of
          the same name, and knows the package settings `description`, `tags` and `license`.
        * The compiler needs less memory: about a fifth less at its peak when it compiles itself.
        * `SHARP_GC=census` prints, after every full collection, which kinds of object hold the most memory (per
          class, and per kind of array): to find where a program's memory goes.

    runtime version: 4.1.7r21
    compiler version: 0.7.15
    debugger (sdb) version: 0.3.4

##### Version 0.7.9 (December 17, 2026)
    # Language
        * `\$` in a plain string literal is a dollar sign, as `$` already is in a backtick text block: `"cost: \$5"`.
        * A string literal handed to a function with both a `string` and another overload (a `_int8[]`, an `object`) calls the
          `string` one, as Java, C# and Kotlin do; before, the call was ambiguous.
        * A generic function's type can come from what a block passed to it returns: `deferred { return 6 * 7; }` is a
          `deferred<_int32>` without writing `<_int32>`. A block that returns nothing still needs the type written.
        * A lambda made in a loop keeps the variables of its own pass: a variable declared in the loop, the `foreach`
          variable and the counter of a `for` are a new variable every pass, as in Kotlin and JavaScript's `let`. Before,
          every pass shared one variable, so four lambdas made with `value := i * 10` all gave 40.
    # Compiler
        * `-coverage` (or `-coverage-build`) with `-O` warns: the optimizer removes, merges and inlines code, so lines that
          ran can count as not run and the coverage comes out lower - measure it without `-O`.
        * The build cache notices a changed `@embed` file: editing the embedded file rebuilds the program, where before the old
          contents stayed until something else changed. A generator can say which files it read (`depends_on`).
    # Library
        * `eprint` / `eprintln` write to the error output (stderr), taking everything `print` / `println` take; what was
          printed before them is let out first, so a terminal shows both in order.
        * `test_console()` (std.testing): for one test, what the program prints - `println` and `eprintln`, from any
          thread - is kept for the test to read (`out_text()`, `err_lines()` ...), and `read_line` reads what the test
          gave (`input("yes\n")`). The program's code does not change.
        * Under `test_time()` a thread's `sleep` - and so every wait `std.resilience` makes between tries - is over at once
          and moves the test's time by its length; every sleep and delay is written down: `time.sleeps()`.
        * `thread.sleep_real(ms)` waits in real time also under a test's time: for loops that look again and again (the
          library's own polls use it), where `thread.sleep` is a wait the program means.
        * `test_network()` does what the program's client would: an @api client or http_service with its own
          `http_client` gets as many redirects followed (`most_redirects`) and waits as long (`wait`) as that client.
          A route can answer late, `it.respond.after(15000).text("late")`: on the test's time, and an `http_timeout` for
          a request that waits less - nobody waits for real.
        * @api: `@address` in front of a parameter sends the request to that whole address as it is (no base_url in front,
          nothing encoded): `@GET def fetch(@address link: string) : http_response;`. `@GET` and the others may be
          written without a route.
        * An @api client or http_service can `retry(policy)` with a std.resilience policy (its tries, its waits - so a
          test's time makes them instant): it tries again on a timeout, a broken connection and the statuses of
          `retry_statuses(...)` (429, 500, 502, 503, 504 unless said). `answer.attempts` says how many tries it took.
        * `@child_process` (std.ipc) puts a class in a process of its own: `worker := adder.start()` (or `adder.pool(4)`)
          and `worker.add(2, 3)` sends the call to the child; every public function also has an `_async` form (a
          `deferred`), and `stop()`, `is_running()`, `process_ids()`. `@child_process(job: true)` with one `@entry`
          function is a job: `checker.launch("x.txt").await()` gives its exit code (what the entry returns; 1 and
          `error()` when it threw). `test_processes()` (std.testing) runs them in the test itself, their children
          numbered from 10000 (`started()`, `ids()`, `crash(id)`, `launched(name)`).
        * `test_ipc()` (std.testing): for one test the other programs are the test's, and no socket is opened. A pretend
          service answers an @ipc client (`ipc.service("adder_service").on("add") { it.respond(5); }`, also `it.emit`,
          `it.fail`, `it.time_out()`), every call is kept (`ipc.last().args()`, `arg<t>(n)`, `caller_id()`), and this
          program's own host answers inside the test once started (`serve()` then returns). `ipc.client(name)` is another
          program calling it, numbered from 10000 with `test_processes()`; a name nobody serves, a missing function and
          what a service throws give the same exceptions as real programs.
        * `next_id(n)` on `test_ipc()` and `test_processes()`: the next pretend process gets the id `n`, and the ones after
          count on from there, passing over every id the test already gave, so no two get the same one; an id already
          given is refused.
        * `std.generate.sendable`: one table of the types a generator may send to another program, and the code that
          writes and reads them. @ipc uses it, so an @ipc function now also takes and gives the number classes (`int`,
          `long`, `double` ...) and std.time's dates and times.
        * `test_time().per_thread()`: each thread's sleeps move that thread's time alone, so several threads that wait can
          each read exact times; `latest_millis()` is the furthest any of them got.
        * A worker of an @ipc pool in a program built without tests took up its service only by luck: what offered it was
          a static field no code named, which the build leaves out - the worker then ran `main`. It is offered from the
          class's static setup now.
        * `json.value_of` (and with it `expect(list).should_be(...)`) of a list of plain numbers - `list<_int64>`,
          `list<decimal>` - crashed the program; it gives the numbers.
        * `exit(code)` inside a test ends the test, not the whole run: it throws a `program_exit`, and
          `exit_code_of { main(args); }` gives the code, so a `main` that ends with `exit(run(args))` is tested as written.
        * `std.util.version_range`: Sharp's version ranges - `1.2.3` exactly, `1.2.x` any patch of 1.2, `1.x` anything in 1,
          `^1.2` npm's caret (1.2.0 up to, not including, 2.0.0), and `[1.0, 2.1]` a window with both ends included, missing
          numbers zero, an `x` opening the end it is on (`[1.0, 2.1.x]` takes every 2.1 patch). `matches(version)`,
          `newest(versions)`, `parse` / `parse_or_null` / `is_valid`; pre-releases only where the range names one.
        * `std.json`: `@pattern("regex")` on a string field refuses a value that does not match; every `@json` class has
          `json_schema()`, a JSON Schema (draft 2020-12) made from its fields and their rules; `@json(strict: true)` refuses
          keys the class does not have and `null` in a field that is not `?`. A value of the wrong type (`5.5` for a whole
          number, text for a number) is now an error for every class, where before it was quietly changed.
        * `std.math.big_decimal`: decimal numbers of any size and exact arithmetic (a port of decimal.js), next to
          `big_integer`; one precision and rounding mode for the program, `round_to_places(n)` and `round_to_digits(n)`.
        * Server-sent events: a `@server` route or an http_server handler answers with `it.events()`, an `event_stream`
          that sends events (`send`, `json`, `id`, `retry`, `comment`) until the client goes; the client side is
          `event_source.connect(address)` with `on(name, handler)` / `run()` or `next()`, reconnecting with the last event id.
          The first connection failing throws.
        * `rate_limiting.trust_proxy` takes version 6 proxies too (`fd00::/8`, `::1`, `[::1]`), and a version 4 range also holds
          its addresses written `::ffff:10.1.2.3`; a range that is not one is an error when it is said, where before it was
          silently never matched.
    # Not compatible with earlier versions
        * `memory_backend.cas()` is now `memory_backend.exact()`, the same name as `redis_backend.exact()`.
        * Lists, maps, sets and the other collections print their items (`[1, 2, 3]`, `{a: 1}`), and so do arrays, the same
          way.
        * The debug compiler's `-listing` / `-d` is now `--bytecode` (`sharpc --debug app.sharp --bytecode`), and the file it
          writes is `<output>.bytecode`: the bytecode of every function, as text.
        * A coroutine that gives a value back is started with `deferred { ... }` (and `deferred_on(dispatcher) { ... }`,
          `deferred_in(scope) { ... }`, each also with a state object), the way `launch` starts one that does not; the
          `async<t>` class and its `start`, `start_on` and `start_in` are gone. `price := async<int>.start({ -> (int) return
          fetch(); });` is now `price := deferred { return fetch(); };`. A `deferred` may now hold a plain number too.
        * The coroutine builders that hand a state object to their block (`launch`, `launch_on`, `deferred`, `deferred_on`,
          `deferred_in`, `with_context`, `scope.launch`, `global_scope.launch`) give the block that object with its own type:
          `launch(account) { a -> a.deposit(5); }` where `launch(account, { s: object -> a := s as bank_account; ... })` was
          written before. A block that still writes its parameter as `object` is refused.
    # Tools
        * hone: a package may ask for a version range (`1.2.x`, `1.x`, `^1.2`, `[1.0, 2.1]`); install and add take the newest
          version inside it and the lock records it; `hone update` moves each package to the newest inside its range, never
          outside. Two packages asking for different exact versions of one package in the same major get the higher one, with
          a warning; ranges that do not overlap, or different majors, are an error naming who asked for which. The project's
          own exact version is always exact.
        * Every example the documentation shows (the README, Getting Started, the site's pages) is a whole program in
          `examples/docs`, with what it prints beside it; the pages hold copies of those files. `python test.py examples`
          checks that every copy is the same as its file and runs each one as its page says (run, tests, compile only,
          or refused); `test.py examples sync` writes the copies again after a file changed. It is test 25, and
          `test.py check` runs it when a page or an example changes.
        * hone's help says `hone login` is for GitHub's rate limit only (public repositories only, for now), and that the
          options file is read by `sharpc`, `sdb` and `hone`, not by `sharp`.
        * `hone uninstall` of one version warns only about packages that would be left without a version they can use: one
          that asks for a version that stays installed (another exact version, or a range a kept version is inside) is no
          longer named as "still needed".

    runtime version: 4.1.5r20
    compiler version: 0.7.9
    debugger (sdb) version: 0.3.3

##### Version 0.7.8 (December 14, 2026)
    # Virtual machine
        * Threads that allocate a lot no longer slow each other down: allocation-heavy work on many threads is 2 to 3 times faster
          (new 4 KB arrays on 16 threads: 1,150 -> 430 ns a 4 KB on Linux, 830 -> 405 on Windows; small objects 1.2 to 1.5 times;
          one thread as before). Each thread takes back the pages it emptied in the last cycle without the heap's lock, that lock
          spins briefly instead of putting threads to sleep, a thread counts what it allocates in 16 KB steps instead of touching
          the counters every thread shares each 4 KB, and after a collection the other threads go back to work at once instead of
          one after another. `gc.allocated_since_collection()` and `gc.memory_in_use()` count what was made to the few KB, as
          before.
        * Full collections of a large heap are marked by several threads at once, so the program stops for less than half as long
          (290 MB alive: 33 -> 13 ms; 145 MB: 16 -> 8 ms; 72 MB: 7.5 -> 5 ms), automatic ones and `gc.collect()` alike. Only when 48 MB
          or more was alive after the last collection and the machine has 4 or more hardware threads (below that one thread is
          faster), with up to 16; minor collections and smaller heaps are collected as before. Every thread that runs Sharp code is
          still stopped for the whole collection. `SHARP_GC=parallel` marks every full collection with several threads, for testing.
    # Library
        * `gc.collect(false)` collects everything like `gc.collect()`, marked by the calling thread alone however large the heap;
          `gc.collect(true)` is `gc.collect()`.

    runtime version: 4.1.4r20
    compiler version: 0.7.8
    debugger (sdb) version: 0.3.3

##### Version 0.7.7 (December 14, 2026)
    # Tools
        * hone's help is in sections, as sdb's (hone 0.2.3): `hone help` names the sections (sharp, packages, project, index, config)
          and the facts every command needs; `hone help <section>` lists that section's commands with their options; `hone help <command>`
          (`hone help search`, `hone help index update`) says one command with examples; a word that is neither says so and lists the sections.
        * The site's Packages page is two screens: a front page that says what the index is, how many packages it holds and how to list
          one, with a single "Browse packages" button; and the browse screen (#browse) with the search box, the letters with an "All"
          button, and the list, where every row carries its `hone install` line with a copy button and a tag can be clicked to search for it.
    # Virtual machine
        * On Windows the VM, sdb and the GUI library are linked against UCRT, Windows' current C library, instead of the old msvcrt:
          math is 5 to 9 times faster (sin, cos, log, exp, pow, atan2; measured in C, sin 23 ns a call against 3.7). The build chooses
          UCRT whenever the MinGW can link it, and the release is built with MSYS2's UCRT64 MinGW. Windows 10 or later is needed
          (Windows 7 and 8.1 need Microsoft's UCRT update). VM 4.1.3r20.
    # Compiler
        * settings.json's `description`, `tags` and `license` (a package's line in the index) are known settings: sharpc no longer warns
          that each is unknown and ignored when it builds a package.
        * A package's C++ on Windows is built against UCRT whenever the MinGW can link it, the same C library as the VM (before, only
          when the MinGW could not link msvcrt).
    # Library
        * std.data has base32: `base32.encode` / `decode` write and read bytes as the 32 capital letters and digits of RFC 4648 (A-Z, 2-7)
          with `=` padding, `encode_unpadded` leaves the padding off, and `encode_hex` / `decode_hex` use the base32hex alphabet (0-9, A-V)
          whose texts sort like the bytes; reading accepts small letters and missing padding and refuses anything else (`is_valid`,
          `is_valid_hex` say beforehand); the `_bytes` variants take and give byte arrays, like base64.
        * std.util has ulid: `ulid.random()` makes a 26-character identifier that sorts in the order it was made (48 bits of the clock's
          millisecond, 80 random bits from the operating system's generator, written in Crockford's base32 without I, L, O or U); two made
          in the same millisecond stay in order because the second is the first with its randomness one higher (`next()`, which throws
          overflow_exception at the end); `parse`, `is_valid`, `time()`, `from_time(instant, randomness)`, `compare_to` and the comparison
          operators follow uuid's shape.
        * udp_socket can join a multicast group: `bind_shared(port)` binds a port other programs may bind too (SO_REUSEADDR before the
          bind, as mDNS's 5353 and SSDP's 1900 want), `join_multicast(group)` / `leave_multicast(group)` (IPv4, on every interface),
          `set_multicast_ttl(hops)`, `set_multicast_loop(on)`, `allow_reuse_address()`, and `udp_socket.is_multicast(host)`; in a test,
          `test_network()` carries a multicast group in memory: every socket of the program that joined it on the port hears the datagram
          (the sender too, unless its loop is off), a pretend server at the group's address sees it as well, and two sockets made with
          `bind_shared` share a port.

    runtime version: 4.1.3r20
    compiler version: 0.7.7
    debugger (sdb) version: 0.3.3

##### Version 0.7.6 (December 13, 2026)
    # Tools
        * hone has a package index (hone 0.2.2): `hone index update` fetches the list of the packages there are onto the machine (a manifest
          and shards by the package's first letter, only the shards whose SHA-256 changed), `hone search <word...> [--tag <tag>]` looks through
          the copy on the machine without the network, `hone info <package>` says what the list knows about one and which versions exist,
          `hone index reset` starts the copy over. The list is the repository AndroDevcd/sharp-packages, published by GitHub Pages; a package
          is listed by a pull request with one file written by its tools from the package's own settings.json. Being listed is optional:
          `hone install` works by the address alone. The site has a Packages page that reads the same list.
        * A package's settings.json may say `description`, `tags` and `license` (what the index shows); `hone check` tests their shape and
          notes a package without a description, which installs the same but is not listed.

    runtime version: 4.1.3r19
    compiler version: 0.7.6
    debugger (sdb) version: 0.3.3

    Backwards compatibility support tested Version: 0.6.23

##### Version 0.7.5 (December 12, 2026)
    # Language
        * An annotation's `on` has two new places, `interface` and `enum`, and `on class` now means classes alone (before, `class` covered
          classes, interfaces and enums together). `annotation api(...) on interface` goes in front of interfaces only; every place there is
          reads `on class, interface, enum, field, function, param, test`. The library's annotations say where they go: `@api` and `@ipc` on an
          interface; `@server`, `@rate_limit`, `@guard` and `@guards` on a class or an interface; `@headers` and `@async` on an interface or a
          function; `@suppress` on a class, an interface, an enum or a function; `@json`, `@data`, `@entity`, `@keystone`, `@ipc_service`,
          `@embed` and the rest on a class, as before; `@slow` and `@flaky` are `on test` (a test or a group of tests), where before they went
          anywhere and meant something on a test only. A generator no longer has to check the kind of what it was handed.
        * `@async` outside an `@api` interface is an error of the build that says what it is for (the client's `<name>_async`), with a
          word for a `@server`: a server answers every request on its own threads, there is nothing for @async to do there. Before, it
          was silently nothing.
        * Generators run in ROUNDS, and say their order. `@after({ other_generator })` in front of a generator class runs it in a round
          after `other_generator`, where it sees what that one wrote - new classes, members added with `mutate`, annotations on either;
          `@before({ x })` is the same edge from the other end. The compiler sorts the whole graph; a circle of any length (a after b
          after ... after a) is an error at the edge that closes it, naming the chain. `@repeat` makes a generator run again, over the new
          ones only, whenever a later round writes classes with its annotation - until a round writes nothing new (ten repeat rounds at
          most, then an error naming the generator and the last class it wrote). A class written with the annotation of a generator that
          already ran and does not repeat is an error at that class, saying who wrote it and the two ways to put it right. The three
          steps of a generator are `write(target, code)` for one class, `on_written(all, code)` once the classes of a run are all written
          (what was `finish`), and `on_finish(all, code)` once when the rounds are over, with every class it ever wrote for; what `on_finish` writes
          is after the rounds, so no generator runs over it (a class with an annotation written there is an error). Every run is a
          fresh object, handed the new classes only. A program whose generators declare nothing is built in one round, as before.
          `std.json`'s generator is `@repeat`.
          Long explanations with examples: `std/generate/ordering.sharp`, `std/generate/repeat.sharp`.
        * The short words of a generator (`std/generate/helpers.sharp`): `target.is_interface()`, `instance_fields()`, `fields_with<x>()`,
          `has_plain_constructor()`, `refuse_stable(...)`, `refuse_type_parameters(...)`, `refuse_names_taken(...)`, `describe(field)`;
          on a type `plain_source()`, `is_any_number()` (a plain number, one that may be null, or a number class), `is_list()`, `item()`,
          `is_map()`, `key()`, `value()`, `is_class_with<x>()`, `short_name()`, `shown()`; on a function `gives_nothing()`, `signature()`,
          `parameter_list()`, `argument_list()`; `code.error_at(target, member, "...")`, `code.add_to(target, written_by, body)` for a
          `mutate` with its header, `code.fresh(prefix)`, `join(parts, ", ")`, `or_default(value, fallback)`. Extension functions, so they
          read as members. The library's generators (json, api, server, ipc, data, proto, embed) are written through them. The names a
          generator writes and nobody calls - a field it keeps for itself, a local in a written body - now start with `__` and say what
          they are (`__request`, `__out`, `__json_plan`), where they used to start with `sharp_`; when the name is taken, one underscore
          more until it is free (`target.internal_name("json_plan")`, `function.internal_prefix()`): one underscore is the language's
          mark, two are a generator's. Fixed on the way:
          `generated_code.literal` wrote one `$` for a `$` in the text (now two, as the written source needs) and did not escape line ends.
    # The virtual machine
        * A class record of a program file now says what was declared (a class, an interface or an enum; `sharp_class.flags`), so std.reflect can
          tell them apart while the program runs. Program file version 8; the VM runs version 8 only.
        * A program file of another version is refused with a message that says what to do: built by an OLDER Sharp - "build the program
          again with the sharpc of this Sharp"; built by a NEWER one - "update Sharp (hone sharp update), or build it again with this
          Sharp's sharpc". Before, the message named the version numbers and asked whether the wrong virtual machine was meant.
        * A new system interrupt, `sched_time` (0x81), gives the scheduler's clock: steady, and standing still while a debugger holds
          the program - the clock a `delay` goes by. VM 4.1.3r19.
    # Standard library
        * A timed wait (`waiter.park_for`, and the timeouts of std.sync built on it) measures its deadline by the scheduler's clock,
          not the wall clock. Under sdb a wait with 400 ms to go still has 400 ms to go after the person at the prompt took a minute;
          before, the library saw that minute as elapsed and the wait timed out as soon as the program went on. A clock step on the
          machine (WSL steps back ~0.9 s every 35 s) no longer lengthens or shortens a wait either. `now()` and the dates are unchanged.
        * std.reflect: `class_info.is_interface` beside `is_enum`. `annotate(...)` on an interface or an enum checks the annotation's `on` for
          that place and says "does not go on an interface" / "an enum" when it refuses; the message names "the interface `...`" / "the enum `...`".
    # Tools
        * CLion plugin 0.5.21: `interface` and `enum` are offered after `on` (and after each `,`), and shown in what hover and completion say
          of an annotation's places.
        * The tests run on GitHub: every push and pull request to `develop` or `master` runs the short tests on a clean Ubuntu 24.04,
          one job for each numbered test (`.github/workflows/tests.yml`); a newer push to the same branch cancels the older run.
        * A release is made on GitHub's machines by pushing the tag `v<version>` after the merge into `master`
          (`.github/workflows/release.yml`): the Linux half, the Windows half and the archives of the four platforms; each archive is
          then unpacked on a machine of its platform and its installer run, which compiles and runs the hello example (linux-arm32
          under qemu-arm); only then a DRAFT release whose text is this change list's section (`release.py notes`). Publishing the draft rebuilds the website and
          `versions.json` (`.github/workflows/site.yml`), so `hone sharp` sees a version only once it is published.
          `release.py set-version` / `check` / `notes` are the pieces, each of which runs alone. doc/RELEASE_CHECKLIST.md has the steps.
        * `test.py suite language` builds the suite's program WITHOUT tests/suite/library (the language, classes, functions, jit ...
          groups alone, a fifth of the lines) and runs it: under a minute, for iterating on the language; the full suite is unchanged.
        * The tests of the standard library's tables (time, math, text, crypto, data, io, the language's operators) are one test per
          behaviour with a named row per input, not a test per input: 13,683 test declarations where there were 16,632, every input
          still checked and named in the report. doc/TESTING.md says how a test is written so that the suite does not grow back.

    runtime version: 4.1.3r19
    compiler version: 0.7.5
    debugger (sdb) version: 0.3.3

    Backwards compatibility support tested Version: 0.6.23

##### Version 0.7.2 (December 12, 2026)
    # Tools
        * hone 0.2.1: what is done on the machine and what is done in a project are two sets of commands, so a package can be installed from any folder.
          `hone install <package>[@version]` downloads it (and what it needs) onto the machine and changes no project, `hone uninstall <package>[@version]`
          takes that version off the machine (every version when none is named; it says what it removes, which installed packages still need it, and
          asks first), `hone update [package]` installs the NEWEST version of what is installed beside the old one (a new major version is shown with a
          warning and asked about; with no name it shows everything and asks once), `hone packages` lists what is installed. Old versions stay until
          they are uninstalled, so a project locked to one keeps building.
        * hone 0.2.1: `hone install --locked` (no name, in a project) installs exactly what `packages.lock` says and never writes it: when `settings.json`
          wants another version than the lock, the lock is missing a package (also one that came in through another) or lists one nothing needs, it stops
          with an error that says where. For a build server, or after pulling a teammate's change. Plain `hone install` still fixes the lock.
        * hone 0.2.1: a package can be written as `owner/repo` (`hone install androdevcd/yaml@1.2.0`): GitHub is the only host, so `github.com/` may be
          left out in the commands. It is written out in full in `settings.json` and `packages.lock`.
        * hone 0.2.1: when GitHub says it is asked too often hone says how long to wait, when GitHub tells (Retry-After).
        * hone 0.2.1: every line of `packages.lock` now has the `url` of the package's code at that version (`https://github.com/<owner>/<repo>/tree/v<version>`),
          the packages that came in through others too. A lock written before this is read as it is and gets the urls with its next write.
        * hone 0.2.1: in a project, `hone add <package>[@version]` puts an installed package into `settings.json` and `packages.lock` (the newest installed
          one when no version is named; moving to another major version is warned about and asked), `hone remove <package>` takes it out again, and
          `hone install` with no name restores everything the lock lists (a fresh checkout). `hone list` marks a package that is not installed and one that
          has a newer version installed. `hone add`, `hone list` and builds never download: a package that is not installed is an error that says
          which `hone install` to run. (`hone install <package>` used to add the package to the project, `hone uninstall` to take it out, and
          `hone update` to move the project: those are now `add`, `remove` and `update` then `add`.)

    # Compiler
        * With `-O`, a decimal number that a loop uses (`x = x + 0.5`) is made once in front of the loop, not in every round (before: a load of
          the number and a move into a decimal register, twice for every use, each time round, and a register held for it). The same numbers in
          one loop share a slot; a loop moves at most eight different ones. Pass `loop-constants` (`-nloop-constants` leaves it out).
        * With `-O`, a loop that reads and writes arrays at positions made from its counter (`a[i]`, `a[i + 1]`, `a[i - 1]`, `a[row + j]`,
          `a[j - shift]`, counting up or down, `i < n`, `i <= n`, `j >= 0`) looks at the arrays once, before the loop: if no array is null, none is
          too short, and the counter starts inside, the loop that runs has no null test and no length test in its elements; if not, the loop runs as
          it was, the exception comes in the same round as before, and everything the loop did before it is the same. The code grows by one copy
          of the loop (only loops of at most 120 instructions). Pass `array-guards` (`-narray-guards` leaves it out). The elements this proves are
          marked in the bytecode by a `nop` in front of them; the interpreter and the ARM machine code ignore it and check as ever.
          (The older proof for `i < sizeof(a)` marks its elements the same way, which it never did for the instructions the VM runs fastest.)

        * With `-O`, a function that only computes (whole numbers, decimals, comparisons, reads of fields and elements, jumps forward; no call,
          no `new`, no store, no loop, no `throw`) of up to 40 instructions is copied into a call that stands in a loop - and stays a call
          elsewhere. The usual limit of 14 is unchanged for calls out of loops. A 17-operation popcount called in a loop got 2.2 times faster.
    # The virtual machine
        * The x64 machine code leaves the null test and the length test out of an element the compiler marked as proved (a `nop` with the number
          0x7a5e1d in front of it). `SHARP_X64_UNCHECKED=0` makes it check every element as before; `SHARP_X64_UNCHECKED=check` keeps the checks and stops
          the program with a crash (SIGILL, with the stack) if a proof was ever wrong - the tests run that way too.
        * On Windows a function may keep ten decimals in registers (xmm2 to xmm11), as on Linux; before it was four. A loop with five to ten decimals alive
          (sums, a stencil, a dot product with several accumulators) no longer keeps all but four of them in memory: 2.9 times faster for four to eight sums.
          The door from C++ into compiled code saves xmm6 to xmm11 (they belong to the caller on Windows) and puts them back, once for each entry from C++.
        * Two switches for measuring, off by default: `SHARP_X64_LOOP_ALIGN=<bytes>` puts the head of every loop on that boundary, and `SHARP_X64_SHIFT=<n>`
          moves all the machine code of a function n bytes (where a loop lies in the fetch lines changes its speed by up to 20 %: compare averages of several shifts).

    runtime version: 4.1.1r19
    compiler version: 0.7.2
    debugger (sdb) version: 0.3.3

    Backwards compatibility support tested Version: 0.6.23

##### Version 0.7.1 (December 11, 2026)
    # Tools
        * The tools have a memory setting: `sharpc` and `hone` may use 512 MB, `sdb` 1 GB (before, the compiler got a quarter of the machine's
          memory, which was too little for it on a Raspberry Pi with 512 MB). The settings are in the file `options` in the install folder
          (`~/.sharp/options`, `%LOCALAPPDATA%\Sharp\options`), outside every version, and only removing Sharp completely removes it:
          `memory = 1gb` for every tool, `sharpc.memory`, `sdb.memory` and `hone.memory` for one, `#` for a comment.
        * `hone config` changes it, so nobody edits the file by hand: `hone config` lists every setting, its value and where the value comes
          from; `hone config set sharpc.memory 1gb`, `get`, `unset`. A key that does not exist is refused with the list of the ones that do;
          a new setting later is one more row, not a new command.
        * When the compiler or hone runs out of memory it says so in a few lines, with the command to give it more
          (`hone config set sharpc.memory 1gb`; for hone itself, which cannot be asked, the file to edit and the line to add) and ends,
          where it ended with a table of the VM's objects, or, when the parser was the one that ran out, with exit code 0 and no program.
        * Each version carries its own starters (`versions/<version>/starters`), and `hone sharp use` / `update` / `install --use` put the
          ones of the version in use into `bin`, so going back to an older version brings its starters back. (Settings an older version
          does not know are ignored by it.)
        * hone 0.2.0: `hone -V` prints the version (`--version`, `-v` and `version` still do).
        * hone: `hone packages` lists every package downloaded on this machine (PACKAGE, VERSION, SIZE, one line per version, with a total); no project needed.
        * hone: `hone list` is now a table of the project's packages in the same columns, with what each package needed under it, as deep as it goes (`├─ │ └─`); it works offline, so the `(newer: x)` marks are gone. More than 50 packages at a console: it asks `Show all? [y/N]` first; a pipe or a file gets everything. Outside a project it says so in one line.
        * hone: `hone sharp list` is a table (Installed / Available, the one in use marked `*` and `active`) without the VM version, the kernel line and the install folder; `-v` brings them back.

    # The standard library
        * `data_size.compact_text()` writes an amount the way a settings file or a command line wants it, in the largest unit that holds it exactly:
          `"512mb"`, `"1gb"`, `"1400mb"`; `data_size.parse()` reads it back (and every other unit from `b` to `yb`, in any case, with or without a space).

    # The virtual machine
        * Fixed: on the 32-bit platforms (ARM32, x86) a decompression with no limit (`gzip.decompress(data, -1)`, zstd the same) threw "more than -1 bytes": the native library read the limit as a 32-bit size and 4 GiB became 0.

    runtime version: 4.1.0r19
    compiler version: 0.7.1
    debugger (sdb) version: 0.3.3

    Backwards compatibility support tested Version: 0.6.23

##### Version 0.7.0 (December 10, 2026)
    # Language
        * `@unoptimized` (also `@unoptimized("why")`), in front of a function or a class, makes the compiler
          leave it exactly as written when it builds with `-O`: nothing in it is changed, nothing is copied
          into it, it is not copied into its callers, and a call of it is never worked out while compiling
          (a call of it is still a call). On a class it covers every function written in it, lambdas
          included. `-Oreport` counts what was left alone. Without `-O` it does nothing. Together with
          `inline def` the `inline` is ignored (W1052).
        * An annotation can hold a CLASS: `annotation database(version: _int64, entities: class_info[])`,
          written `@database(1, { user, post })` or `@links_to(shop#user)` - the plain name of a
          class, an interface or an enum, checked where it is written. At run time the value is the
          `class_info` of that class. A generator is handed the class itself - its fields with their
          types and annotations, its functions - with `declared.class_of<x>("entities")` /
          `classes_of<x>(...)`, also for classes that name each other. In the editor the name is a
          use of the class: hover and go-to-definition work on it.
        * An annotation can hold a FUNCTION: `annotation guard(check: (request)(bool))`, used as
          `@guard(signed_in)`. The value is the name of a function that needs no object (one of a
          module, or a `static` one - of the class the annotation stands in by its plain name), or
          a lambda written right there, `@guard({ r -> r.is_local() })`; an array of them is
          `@guards({ signed_in, is_admin })`. The compiler checks the name and the type where it
          is written, and whoever reads the annotation back can call the function. A generator
          is handed a description of it - `function_of<x>("check")`: what was written, its full
          name, whether it is a lambda, its parameters' names and types, its result, its file and
          line - and puts `reference()` into the code it writes, where it is the function again.
        * The two sides of an operator are worked out LEFT TO RIGHT, as written: in `first() - second()`
          `first` is called before `second`, and a chain `a() - b() - c()` calls a, b, c. It was right
          to left before. It shows only when the sides have effects (a call that prints, `i++`); code
          that leaned on the old order must be looked at. Every number operator and comparison.
          An assignment goes the same way: the parts of its target first (the object of a field;
          the array, then the index), the value last - `cells[i] = i = 2` stores at the old `i`,
          and `x += (x = 5)` adds 5 to the x of before. It was the value first.
          Programs written for 0.6.10 are no longer promised to print the same: the programs kept
          for that promise start again from this version (tests/compatibility/0.6.23).
        * `condition ? a : b` between a whole number and a decimal is a decimal: `flag ? 0 : 0.5`
          gives 0.5 (it gave 0: the first value decided the type, and the second was cut to fit).
          Between two whole numbers it is the wider one.
        * A call that fits a function of the same name in TWO imported modules is an error (E0520)
          naming both; write `module#name(...)` to say which. It used to call the one whose module
          was imported first, silently. A function of the file's own module still wins, and so does
          a function that fits the arguments better.
        * `inline def`: a function written with `inline` in front is copied into every place that
          calls it, instead of being called - `inline def twice(n: _int64) : _int64 { return n * 2; }`,
          a function of a class, a function of every list (`inline def list<T>.kept(...)`). It is
          the programmer telling the compiler to do so: any size, loops and throws included. A
          block handed to such a function is copied in with it, so `items.filter { it > limit }`
          becomes a plain loop in the caller with no call for each element and no function value
          made. What a program does is the same either way. It happens in a build with `-O`; a
          plain build keeps the call. A function that calls itself, or has a `try`, a `lock` or
          `asm` in it, stays a call. `inline` is a word of the language now (no longer a name).
        * Every enum has `values()` and `from_name(name)`: `car.values()` is an array of all its
          values in the order they are declared, `car.from_name("truck")` the value with that name
          or `null` when there is none. The compiler writes both for every enum - private and
          local ones and the ones declared inside a class too; an enum with a value called `values`
          or `from_name` has the value and the function (with `( )` behind the name the function is
          meant). An enum inside a class with type parameters has them for every `box<...>`. A
          function the program does not call is not in the executable.
        * Inside `mutate outer.inner { }` the types declared in the classes around the target are
          found by their own names, as in code written in the class itself - so a class or enum
          inside a generic class can be added to (`mutate box.kind { def next() : kind ... }`).
        * Generators: code that writes code while a program is compiled. A class that extends
          `generator<t>` (`std.generate`) is run BY THE COMPILER for every class that has the
          annotation `t` - written in front of it, under an alias, or carried by another annotation.
          Its `write(target, code)` is handed what the class declares (its fields, functions,
          constructors and parameters with their types, and the annotations in front of each, read
          with `has<x>()` / `find<x>()`), and whatever Sharp code it hands to `code.add(...)` - a
          `mutate` block that adds functions, whole new classes - is compiled with the program as if
          it stood in a file of it. `finish(all, code)` is called once at the end. A class is handed
          over when the annotation is on the class or on a field, a function or a parameter of it;
          a function that has it and stands outside every class brings its module, handed over the
          same way (`kind` is "module"). A generator never runs in the program and is not part of
          the executable - `new` of one in a program is an error; what it writes is checked by the
          rules typed code is checked by; `code.error(target, "...")` is an error at the class. A
          project build puts everything generators wrote in `build/generated/`, to be read. A
          generator must give `write` (leaving it out is the ordinary "does not define" error, with
          the line to add). A mistake inside a generator is reported at its own line, as found
          while the generators were built; a generator that throws is reported with what it threw.
          The generator, the classes it writes for and the code that calls what it writes may all
          be in one module. Generators also run in the editor's check, where the standard library
          is handed over as hundreds of plain files.
        * Text blocks: a string between backticks that runs over as many lines as it takes -
          text := `
              class ${name} {
                  label : string = "$name";
              }
          `;
          Quotes and backslashes in it are themselves (only `\$` and `` \` `` are escapes, and `$$` is
          one dollar sign as in every string), `$name` and `${ }` put values in, and the indentation
          the block has in the source is taken off without a call: the text above begins with
          `class` and its second line is indented four spaces. A value that stands alone on its
          line (`${fields}` between the braces of a class) is put in line by line, each line at the
          place the value stands, and an empty value leaves no line behind - so a block is a
          template for text that is itself code.
        * Annotations. `annotation json(name: string = "", optional: bool = false) on field` declares
          one: a name, a few values with optional defaults, and optionally where it may go (`class`,
          `field`, `function`, `param`, `test`; nothing after the values means everywhere). `@json("user_name")` in
          front of a class, a field of a class, a function, a parameter of a function or a constructor
          (`def user(@path("id") id: _int64)`), a test or a group of tests puts one there
          (`on test` covers a test and a group). Values are constants -
          text, numbers, `true` / `false`, a value of an enum, or an array of those written in
          braces (`annotation tags(names: string[])`, `@tags({ "slow", "net" })`) - written all by position or all by
          name (`@json(optional: true)`); `@module#name` picks between two annotations of the same
          name. An annotation does nothing by itself: the program reads it back through `std.reflect`.
          Declared at the top of a file only. The compiler checks every use: an unknown value, a
          missing one, one in a place its `on` does not list. The same annotation twice on one
          declaration is one annotation when both have the same values, and an error when they differ.
        * An annotation can carry others: what is written in front of its declaration goes wherever
          it goes. After `@slow @flaky(2) annotation slow_network on test`, a test marked
          `@slow_network` also has `slow` and `flaky(2)`, exactly as if they were written on it, and
          what those carry in turn. What is carried must be allowed everywhere its carrier is; an
          annotation that carries itself, directly or through others, does not compile; one
          annotation reached twice with different values - through two carriers, or carried and
          written - is an error.
        * Three annotations of the standard library that the compiler acts on. `@deprecated("use
          full_name()")` in front of a class, a field or a function: every use of it is a warning
          that gives the reason. `@suppress("W1036")` in front of a class or a function: that
          warning is not given inside it. `@keep`: the class, field or function stays in the
          program although nothing uses it.
    # Compiler
        * `-profile` now says what it measures. `-profile` and `-profile all` time every function and watch
          every lock; `-profile marked` times only what `@profile` marks; `-profile locks` watches only the
          locks; `-profile marked,locks` does both of those. The same words are the "profile" of
          settings.json (with "off").
        * `--clean` also removes what the generators of the project left: `build/generators` (the program built around them and what they saved,
          which a build does not check against the library's files - a changed generator, in the library or in a side copy of it, was
          not run again) and `build/generated`.
        * Generators: an enum value written in an annotation (`on_conflict: conflict.replace`) reaches the generators'
          program with its module (the mirror is a program of its own); an error or a warning a generator says about a
          class an annotation names (`@keystone(entities: { user })`) is reported at that class, not at the first
          class the generator was written for.
        * `-profile` together with `-c` (which writes no program) is refused, as `-run` with `-c` is.
        * `sharpc -profile` builds a program that times itself at full speed: every function of
          the program and the library (`-profile all` says the same), or with `-profile marked`
          only the functions marked `@profile` (a class or a field marks all of its functions).
          A project says it in settings.json - `"profile": "all"`, `"marked"` or `"off"` - and
          every build of it is then timed; the command line has the last word. The program prints the table when it ends, however it ends - own
          time, share, whole time, calls, time for each call, time spent waiting - on every run.
          `@profile("name")` gives the row a name, `@profile(skip: true)` takes a function and all
          it calls out of the table, so the shares of the rest grow. Calls of C functions are
          timed too. A build without `-profile` carries none of it. (`-profile` no longer runs the
          program on the debugger and writes no files for now; `-profile-out` is gone.)
        * A warning (W1051) for `@profile` on a field that has no getter or setter: there is
          nothing to time.
        * A warning when an annotated function is left out of the program because nothing calls it
          (its annotation is then not there to be found at run time), saying how to keep it.
        * A project build puts the code the compiler writes itself - the classes behind `mock<t>()`,
          `subject<t>()` and `annotation` declarations - in `build/generated/`, one file each, to be
          read. The folder is emptied by every build and is never compiled from.
        * An empty library path (`"extern_lib": [ "" ]` in settings.json, or `-L ""`) is a warning and
          adds nothing. It used to be read as the folder the compiler runs in, which made the whole
          project a library ("the program has no `main` of its own").
        * A warning when `on class, field, function, param, test` lists every place an annotation can go.
        * A program may name a class that one of its generators writes (`new github_api()` for an
          interface with `@api`): "there is no type named ..." no longer keeps the generators from
          running, and is reported only when nothing wrote the class.
        * An annotation of one imported module and a class of another may share a name: after `@`
          the annotation is meant, anywhere else the class - `@json class user` and
          `json.parse(text)` in one file, with `std.json` and `std.data` both imported.
        * An `alias` of an annotation is that annotation under a second name: after
          `alias path as part;`, `@part("id")` puts a `path` there.
        * Texts written side by side are joined when the program is compiled: `"a" + "b"` is the one
          text "ab" in the program, with no work left for when it runs, and in a chain the texts on
          either side of a value are joined first (`"a" + "b" + name + "c" + "d"` joins twice, not
          four times). Nothing a program prints changes.
        * A source file may begin with a byte order mark (the three bytes some editors, and
          PowerShell's `Set-Content -Encoding utf8`, put in front of UTF-8 text). It used to be
          `error[E0100] ... found '?'` at the first character.
        * A build that fails removes the executable an earlier build left (and says so). It used to
          stay in `build/outputs`, and `sharp` went on running a program that was no longer what
          the source said.
        * The build cache of a project is thrown away when another version of the compiler wrote it.
        * A choice between many ways is looked up instead of being tried way by way. It used to
          cost one comparison for every value in front of the one that fits; now it costs the same
          for the first value and the fiftieth. Nothing a program does changes, only how long it
          takes. What is looked up (from five values on):
            - `when(n)` over whole numbers. Values close together (`0, 1, 2, 5`) are one table and
              one jump; values far apart (`200, 404, 65535`) are a small table of a few bits of
              the number, then one comparison.
            - `when(c)` over the values of an enum: by the value's number.
            - `when(word)` over texts: by the hash of the text (a string keeps it once it has been
              asked for), then one comparison of the text - instead of one for every value.
            - a chain of `x is circle`, `x is square` ... - as `if` / `else if`, or as a `when`
              without a subject: by the class of the object. A class below `circle` and a class
              that has an interface count as they did, and the first test that fits still wins.
            - an `if` / `else if` ladder that compares ONE variable with constants rung after rung
              (`n == 1`, `n == 2 || n == 3`, ...; enum values and texts too) is the same choice
              written another way, and is looked up like the `when`. Where the ladder starts
              asking something else, the rest is tried as written.
            - a `when` whose clauses, the `else` too, only give one variable a whole number
              (`1 -> { days = 31; }`) is a table of those numbers: no jump at all.
          `benchmark/when` measures each against C (`switch`): 40 values in a row 3.3 -> 1.0 ns
          (C: 0.9), the values of an enum 4.5 -> 0.9 ns (0.9), 16 texts 132 -> 22 ns, twelve `is`
          489 -> 1.4 ns (0.8), a table of numbers 1.9 -> 0.6 ns (0.6) - with `-O`, on input where
          the processor can guess the way.
        * With `-O`, a division by a number written in the program costs no division: `x / 7`
          and `x % 7` are worked out by a multiplication, `x / 8` and `x % 8` by shifts (toward
          zero, as before, for negative numbers too). `x & 0xFFFFFFFF` - how 32-bit arithmetic
          is written with 64-bit numbers - is one instruction, and a number between 2^31 and
          2^32 is made in 3 instructions where it took 7. A hand-written SHA-256 runs twice as
          fast, a loop of `% 2` and `/ 2` 2.3 times.
        * With `-O`, a call whose arguments are all known numbers is run while compiling and
          becomes its result: `greatest(12, 18)` is `6` in the program, `factorial(10)` is
          `3628800`. Any function qualifies whose result depends on its arguments alone - with
          loops, calls of other functions and of itself, and objects and arrays it makes for
          itself on the way - and that gives a whole number or a decimal. A function that reads
          or changes anything else, raises, or takes more than 100,000 steps is simply called
          as before. `-Oreport` says how many calls were worked out; `-ncompile-time-calls`
          leaves it out.
        * ... and so is a call that is handed a TEXT written right there: `"id-" + 42` is the text
          "id-42" in the program, `"width".size()` the number 5, `initials("Ada King Lovelace")`
          the text "AKL", `key == "width"` on two written texts a plain yes or no. The function
          may read the text, compare, search, cut and join it, change its case, add whole
          numbers to it, take its hash, and give back a number, a new text, or an object holding
          texts. It is not done when the text was looked at by anything else first, when the
          function writes into it or hands that very text back, or puts a decimal into text.
        * ... and a call with only SOME arguments known - `scan(data, 2)` - goes to a copy of the
          function made for them: in the copy `mode` is 2, every test of it is decided and the
          branches never taken are gone, in every round of its loops. A copy is only kept when
          it came out clearly smaller than the function; at most 4 copies of one function. A
          stack trace through a copy names it `scan$$known_1_2`. (The same switch leaves it out.)
        * ... and a BLOCK OF CODE handed to a function is known the same way: `weighed(numbers,
          { n -> n * 5 + 2 })` goes to a copy of `weighed` with that block written into it - the
          copy calls the block by name, its code is copied into the copy's loop, and no function
          value is made for the call. For a function too large to be copied into its caller
          (a small one already was), a block that uses no variable of the function around it,
          and a parameter the function only calls. A loop calling its block for every element:
          4.3 times as fast. `-Oreport` counts these calls, and the math functions worked out.
        * With `-O`, an object that only ever lives in variables of one function is not made,
          also where it is handed from one variable to another: `p = p.plus(step).times(2)` in
          a loop makes no object at all, the fields of `p` are variables. (Before, a reference
          copied to a second variable kept the object.) It holds for objects that are filled
          when they are made and then only read - values, like a vector; one that is changed
          later through one of two names stays an object. A loop over three-number vectors:
          1.5 times as fast. `-nobject-variables` leaves it out.
        * ... and for an object that stays one, a field given its start value and set by the
          constructor a moment later is stored once.
        * ... and an object made only to be handed to a function that reads its fields is not made
          either: `draw(new point(x, y), red)` hands `draw` the two numbers - to a copy of the
          function that takes them where it read the fields. For a function too large to be
          copied into its caller; it must do nothing with the object but read it (a function
          that keeps, changes, passes on or tests it is handed the object as before). A stack
          trace through such a copy names it `draw$$fields_0`.
        * ... and an object that leaves the function only on some ways - kept in a list when a
          test holds, returned on one branch - is made only on those: until then its fields
          are variables, and where it leaves the object is made from them. A round that does
          not keep it makes no object. Only when the function never looks at the object again
          after it left.
        * ... and a call with every argument known that gives an OBJECT or an ARRAY becomes
          "make it": `corner(3, 4)` is a new point with its x and y stored, `squares(6)` a new
          array with its six numbers - a new one every time the call runs, as before, without
          the work that found the values. Objects that hold other objects and arrays too. A
          result of more than 16 objects or 64 values stays a call.
        * ... and a LOOP whose every input is known where it starts is run while compiling, inside
          a function that cannot be run as a whole (it prints, or takes something only known
          when the program runs): the loop becomes what it left in its variables. Any loop the
          evaluator can run within its limits - branches, calls, loops inside it.
        * ... and a function of `std.math` of known numbers is worked out while compiling:
          `sin(0.5)` is the number in the program, and a function that calls `sin`, `sqrt`,
          `pow` ... can be run while compiling like any other. The number is the one the
          compiling system's math library gives: `sqrt`, `floor`, `ceil` and `abs` are the same
          everywhere; the others can differ in the last digit of sixteen from what another
          system would work out when the program runs there.
        * The `native` setting of settings.json is one flat block, the same in a program and in a package, and it replaces `toolchain` and
          `c_libraries` (which are gone: they are the ordinary "unknown setting" warning now). `sources`: C++ files or folders, compiled and
          searched for headers; `flags`: as on the command line (`-O2`, `-Inative/include`: this replaces `include`; a relative `-I` / `-L`
          folder starts at the project, in a package at the package's folder); `libraries`: a bare name is a system library to link (`"pq"`
          is `-lpq`), a `.a` is linked as a file, and a path to a `.dll` / `.so` / `.dylib` is a ready-made library that `extern "vendor"`
          finds by its base name (`vendor.dll`, `libvendor.so`, `libvendor.dylib`) and that is copied beside the program. A listed file
          that is not there is an error at build time. The blocks `windows`, `linux`, `mac` and `x86`, `arm` (every Intel / AMD, every
          ARM) take the same keys, count only on that system or processor, and nest in either order (`"linux": { "arm": { } }`); every
          block that fits is added in the order top, system, processor, both, and the flags too
        * The C++ compiler is no longer part of `native`: `"cxx": "g++"` in settings.json (the same as `-cxx`), then `SHARP_CXX`, then
          the search, as before
        * A block of `native` may say `required: true`: the package works only on a machine that fits at least one required block, else
          the build stops with `github.com/x/y 1.2.0 needs an arm processor; this machine is x86-64.` (a system: `needs a windows
          system; this machine is linux.`, both: `needs an arm processor on linux; this machine is x86-64 on windows.`)
        * Packages (`hone`, doc/HONE.md): `sharpc -p` reads `packages.lock` (and `packages.local`, the links) beside settings.json and
          builds the project with every locked package, each from its folder in the packages cache (`HONE_CACHE`, else
          `%LOCALAPPDATA%\Sharp\packages` or `~/.sharp/packages`) or from the folder a link names. The compiler never uses the network;
          a package that is not there is `package <address> <version> is not installed (run: hone install)`. A package's Sharp files
          join the build as library source (a `main` in one is never the program's; its tests and build folders are left out), and its
          generators run for the project's classes
        * New settings of a package: `kind` (`"package"`: no `main`; a plain `sharpc -p` checks and compiles everything - generators run,
          native parts build - and writes no executable; its tests run with `-tests` as usual), `package` (its address), `sharp` (the
          lowest language version: a newer requirement than the compiler is an error, for the project and for every package it builds
          with), `packages` (`{ "<address>": "<version>" }`, what `hone` writes; the compiler builds from the lock)
        * The native build adds -mcrtdll=ucrt for MinGW compilers that accept it (and need it: a threaded probe is linked once per build, as build-scripts/steps/mingw.py does), before the project's flags
* Every build verifies the lock: each package that comes from the cache is hashed (hone's recipe: sha256 over the files sorted by path, each as path, a 0 byte, the file's sha256, a newline; dot files count) and compared with the sha256 in packages.lock. A difference stops the build before anything is compiled: `github.com/x/y 1.2.0 is not the code this project was locked to` with help lines `the files in <folder> differ from what hone locked: someone changed them, or the download was not complete` and `run: hone install`. A lock entry without a version or without a sha256 of 64 hex digits is `packages.lock is damaged`. A linked package (packages.local) is never hashed. Cost: about 0.03 s for 20 MB (native sha256), so there is no marker file
        * A package's C++ is built as a unit of its own, with the user's C++ compiler: its sources, the glue of the native groups its own
          files declare, the project's flags and then its own; the library is named from the repository name
          (the repository name only: `yaml.dll`; two packages with the same one are an error), built in `build/native/<name>/`, put beside the program, built again only when a source,
          a header, a flag or the compiler changed, and a C++ error is reported as `in <address> <version>, native part`
        * The editor check (`-ide`) knows packages: the files of a package count as library files (their warnings are left out of what
          the editor shows, their errors are not), `ide.json` lists the packages of the build (`address`, `version`, `folder`, `linked`)
          and every file entry says which package it is from (`package`, null for the project's own); `diagnostics.json` is unchanged
        * `-watch` rebuilds when a file of a LINKED package (a working copy) changes and when `packages.lock` or `packages.local` change,
          not for a cached package. It no longer watches the project's `build` folder, which every build rewrites (it used to rebuild
          for ever), and it starts its builds on Windows when the compiler's folder has a space in its name
    # Standard library
        * std.net.api: ONE RATE LIMIT FOR MANY SERVERS on any platform. Two small contracts - `rate_cas_backend` (change a value
          atomically: SQL, DynamoDB, etcd, memcached, Redis WATCH, HTTP If-Match ...) and `rate_counter_backend` (add to a number
          atomically: INCRBY, `ADD`, SQL upsert ...) - and a generic store on each: `cas_rate_store` (the exact limit, every rule) and
          `counter_rate_store` (sliding windows). A backend is three or four functions; `rate_backend_kit.check_cas(...)` /
          `check_counters(...)` say in words what a backend gets wrong (atomicity under threads included). `limits.use_cas(...)`,
          `use_counters(...)`, `use_redis("redis://...")`, `use_redis_counters(...)`; the algorithm is given the backend's clock.
          `memory_backend` is the reference, `redis_backend` a real one.
        * std.net.redis: a Redis client (RESP2): `redis_client.open("redis://[user:password@]host[:port][/db]")` (`rediss://` for TLS),
          `command(...)`, pipelined `exchange(...)`, `fetch` / `store` / `delete` / `time_ms`. Checked against a fake server and the
          protocol's own examples, not yet against a real Redis.
        * std.net.api: every store of the rate limit can be FILLED for tests (`rate_fillable`; `limits.fill("bucket", who, used)`): a
          caller is put at any count in one step, to see that nobody gets over the limit.
        * std.net.api: `@rate_limit(limit, per_ms, bucket, config)` on the routes of a `@server`: a long window (fixed and
          anchored, or `sliding()`) and a burst window (sliding-window counter; 40% a minute without saying for a window of
          two minutes or more), both asked in one atomic step and a refusal by either counts nowhere. A lambda sets the
          rest: burst, key by header or function, costs, limit per plan, exemptions, `also` a second limit, shadow / off,
          exposing `RateLimit-*` headers, fail open. 429 with `Retry-After` and a body that says which window refused and
          nothing of the limit. Counts in memory (per process, bounded), in a SQLite file (shared by the processes or one each)
          or in a Keystone connection; `served.rate_limits()` also has `trust_proxy` (the `X-Forwarded-For` header is read
          only from proxies named) and `on_event`. Where `@rate_limit` may stand is checked while the program is compiled.
          Modelled on Rolling Record's limiter; doc/RATE_LIMIT.md.
        * std.data: `xml_document.parse(text)` / `load(file)` read XML into a tree of `xml_element`s: attributes,
          text, CDATA, entities and character references, the declaration, children / `child` / `children_named`
          / `find("a/b")` / `find_all`, `parent`, `to_string()` / `to_xml(indent)` to write it again. Errors
          say the line and column. There are no entity definitions, so the "billion laughs" and external entity
          attacks have nothing to work with; nesting is limited to 1000 levels; 37 MB a second.
        * std.data: `csv_reader` keeps the text and the places in locals while it scans a row (6% faster).
        * std.time: `rate_limiter.try_acquire()` is 3 times faster (114 ns, nearly all of it the clock): it counts
          with plain numbers for windows and gaps below 46 days and keeps the exact way with durations for longer ones.
        * std.util: `uuid.random()` takes its bits from the operating system (std.crypto#secure_random), so the
          ids cannot be guessed; `uuid.random(generator)` stays reproducible and is not secure.
        * std.data: `env_file` reads `.env` files: `KEY=value`, `export`, comments, quotes (double with escapes,
          single and backtick as written), values over several lines, `$NAME` / `${NAME}` / `${NAME:-default}`
          from earlier entries and the environment, a line number in every parse error; `apply()` puts the
          entries into the environment without replacing what is set, `to_string()` / `save()` write it back.
        * std.net: `http_server.processes` serves one port from several processes (0: one per processor),
          `workers` is then per process; `@server(processes: 4, threads: 1)` (std.net.api).
        * std.net: http_server could stop answering for good under load.
        * `std.ipc`: programs on one machine call each other. `@ipc("name")` on an interface writes
          `<name>_service_client`, `<name>_service_host` and `<name>_service_pool` (worker processes);
          the class that serves it is marked `@ipc_service`. `@json` values, streams (`ipc_flow<t>`),
          `@oneway`, timeouts, on_connect / on_disconnect, the caller's process id. Only the same user
          can connect. Manual: doc/IPC.md.
        * `platform.add_pre_start_hook` / `add_post_hook` (and `remove_...`): code run just before
          `main`, and when the program ends (main returning, exit() or an uncaught exception). Meant for the library; programs use `program.on_exit`.
        * THE LIBRARY'S TALK WITH THE VM IS IN ONE PLACE, `stdlib/platform/kernel` (its README says what is where): every
          `asm` block and every `int 0x..` of the library, sorted into folders (memory, text, threads, console, files, math,
          time, system, reflect, native, c, start). The functions are the same ones with the same names, in the same
          modules and classes - only the file changed - so nothing that looks a function up by name had to change, and
          nothing got slower (measured at `-O` and without it: the same, within 1%). The VM's native library is
          called through one class, `native_door`, where the numbers that pick a function are written once. A test of the
          library (`test.py library`) fails when an `asm` block appears anywhere else.
        * New tests for the routines that talk to the VM: every kind of array through `memcopy`, `copy` and `resized`, the
          math functions, text, the collector, signals, the clocks, threads, and what the console prints for each kind of
          array.
        * `@json`: the plan the VM reads and writes a class by is handed to other threads only when it is whole. Before, a
          thread that came to `from_json` or `to_json` of a class for the first time while another was making the plan could be
          given one whose plans of the classes inside it were not yet there, and died with a nullptr_exception (found with 16 threads
          starting together). The plans are made under one lock for all classes.
        * THE WEB SERVER (`http_server`, `@server`) KEEPS ANSWERING WHILE HANDLERS WAIT. A handler that waits for
          a database, another server or a file, or computes for long, used to hold one of the server's workers
          (a thread) for all that time; with as many of them waiting as there are workers, no request was
          answered at all (16 waits of 50 ms next to ordinary requests: 459 answers a second). Now each worker
          owns its connections and a watch notices a worker whose request has lasted more than `slow_after`
          milliseconds (2): its other connections are handed to workers that are free, and when fewer than
          `workers` can answer, a worker is started (up to `most_workers`, 16 times `workers`). The same test:
          278,000 answers a second, as Node's 65,000 (which waits without a thread), and Node's single thread
          answers 774 a second while a handler computes, where this server does not notice.
        * The server's workers own their connections and ask the system about them themselves, instead of one
          worker watching for all of them and handing them on: about 10% more requests a second at the same
          processor time, the same on every system. A request that asks for a websocket is the only one that
          looks for a websocket's route.
        * `@server` gives back a `list<class with @json>` in one call of the VM, as it does a single object
          (a search answer of 20 entries: 5 Âµs to 1.5 Âµs).
        * `std.keystone` - **Keystone**, a Room-style database layer on SQLite (manual: doc/KEYSTONE.md; design and Room's
          source notes: doc/ideas/keystone.md, keystone_room_source_notes.md). Plain classes and annotations - `@entity`,
          `@primary_key`, `@column`, `@index` (composite by `group`), `@foreign_key`, `@embedded`, `@ignore`; `@dao` with
          `@insert` / `@update` / `@delete` / `@upsert` / `@query` / `@raw_query`; `@keystone(version, entities, daos, ...)`
          on the database class - and the compiler writes the SQL plumbing and **checks every query against the tables
          while the program is compiled** (an in-memory SQLite is made from the entities and each query prepared there:
          a missing column or table, parameters that do not meet the `:names`, a result that does not fit, a flow over
          no table ... are errors of the build, in SQLite's words). Results are values, entities, classes of some of the
          columns (`@dao(results: ...)`), lists, `?`; relations (`@relation`, `@relation_via`: one to many, one to one,
          many to many, loaded in one more query for all the parents); converters for types no column holds
          (`@converter`); dates and times of std.time; `flow<t>` observable queries (`watch { }` runs at once and after
          every committed write to a table the query reads - tables found from SQLite's plan, a transaction delivers
          once, a rollback not at all). Migrations: `@migrate(from, to)` steps by the shortest chain, `auto_migrate`
          for what loses nothing (new tables, nullable or defaulted columns, renames, relaxed columns, indices; removed
          columns are kept, `drop_removed` removes them; a risky change is an error that says what to write),
          `destructive` for a new start, the schema compared with the entities afterwards, an identity hash that does
          not depend on how the SQL is written, the schema exported as JSON per version, WAL for files.
        * `test_keystone()` (std.testing): the program's own `app_data.open("app.db")` gets a database in memory
          (`keystone_engine` is replaceable, like `http_engine`); `store.database<t>(path)`, `store.queries(path)` (every
          statement with its values), `fail_writes` / `busy` / `corrupt` / `heal`, `start_at(path, version)` for an older
          file for the program's own `open` to migrate.
        * `std.keystone`: `@raw_query` may give a `flow` (the tables come from SQLite's plan when it is called, or from
          `raw_sql.reading("table")`), and the database has async helpers - `background<t>` (a `deferred`),
          `background_job`, `background_transaction<t>`, `flow.background()`; a transaction now takes the database's lock.
        * `std.data` sqlite: whole numbers are exact to the last digit (`with(_int64)`, `row.whole(...)`; the
          decimal in between lost digits above 2^53), `columns()` and `parameter_names()` of a statement say what a
          text asks without running it.
        * `std.data` sqlite: an empty text was bound as NULL (a zero-length array reaches C as a null pointer): fixed;
          `row.bytes_at`, `with_value`, and for tests `record_queries` / `fail_with`.
        * `@data` (import std.data_class): a Kotlin-style data class. In front of a class it writes
          `==` / `!=` by the fields (not by the object), `to_string()` - `point(x=1, y=2)`, an
          object that is not `@data` shown as `point@1b6d3586` - a `hash_code()` that equal
          objects share (so they work as keys of a map), and `copy()`.
        * std.generate: `declared.has_function(name)` - is a FUNCTION of the class called this (its fields
          left out): what a generator asks before it writes a function of that name.
        * A server written with `@server` (std.net.api) can say more:
          `@server("/api/v1")` puts a prefix in front of every route;
          `@guard(signed_in)` in front of a route, or of the whole class, names a function
          `static def signed_in(asked: http_exchange) : bool` that is asked first - the route runs
          only when it says true (false: 403, or whatever the guard answered) -, or is a lambda
          written right there; `@guards({ ... })` names several; `@form` in front of a parameter reads a field of a web form, and a parameter
          of the new class `upload` is a file sent with the form. A client written with `@api`
          sends them the same way.
        * A request on a server reads forms: `it.form("name")`, `it.upload("photo")` - sent either
          way a browser sends them. `upload` has the file's name, what it is, its bytes, `save(to)`
          and `safe_name()` (the sender's name made fit for a file here). A client sends one with
          `request.part("photo", new upload(new file("me.png"), "image/png"))`.
        * Rules for a class with `@json`: `@required`, `@min(n)`, `@max(n)`, `@min_length(n)`,
          `@max_length(n)` in front of a field. Text that breaks one is refused when it is read
          (`from_json` throws, naming the field and the rule), a server answers such a body with
          400, and `validate()` checks an object made any other way.
        * `regex` reads all of Perl's patterns now: what a group took once more (`(\\w+) \\1`),
          looking ahead and behind (`(?=x)`, `(?!x)`, `(?<=x)`, `(?<!x)`), groups with names
          (`(?<year>\\d+)`), switches inside a pattern (`(?i)`, `(?m)`, `(?s)`), taking without
          giving back (`x++`, `(?>x)`), `[[:alpha:]]`. Everything that was a pattern before
          still is, with the same answers. (With `native_library.use = false` only the old
          patterns are.)
        * A coroutine costs less: two takings of a lock fewer for each one, an object fewer, and a
          `delay` reads the clock once before it sleeps. Nothing behaves differently.
        * `program.on_exit { exit -> ... }` (std.system): one block that runs when the program ends,
          whatever ends it - main returned, `exit()`, an exception nobody caught, Ctrl+C, a kill.
          It is handed the exit code, the reason (`exit_reason`) and the exception. It gets 20
          seconds at most (`program.on_exit(500) { ... }` for less, no less than 100 ms) and is
          then cut off.
        * `timed("name") { ... }` (std.time) times a block in a `-profile` build under that name,
          and `timings` reads the table (`text()`, `calls(name)`, `whole_nanos(name)`, `reset()`).
          In a build without `-profile` both cost nothing.
        * The http server answers about twice as many requests: as many workers as the machine has
          processors unless told otherwise, a worker takes several waiting connections at once,
          wakes another worker only when one is watching, and stays at its connection for the
          next request when there are few. A request that takes long gives the rest of its share
          to the other workers.
        * Reading a `replaceable` definition (every reading of the clock is one) no longer takes a
          lock that all threads shared.
        * A socket's timeout is handed to the system only when it changes.
        * What is written to a connection is sent at once (TCP_NODELAY on every socket): two small
          writes in a row no longer wait 40 thousandths of a second for the other side.
        * The http server answers requests that arrived together (pipelined) with one write: 16
          requests in one packet went from 23,000 to 950,000 answered a second.
        * `std.net.api`: a web API as an interface. `@api(base_url: "https://...")` in front of an
          interface writes the client class while the program is compiled (`github_api` for
          `interface github`, or `@api(name: "...")`). A function is a request: `@GET("/users/{name}")`,
          `@POST`, `@PUT`, `@PATCH`, `@DELETE`, `@HEAD`. A parameter is `@path`, `@query`, `@header`
          or `@body` - or, without an annotation, a part of the route by its name, the body when it
          is a class with `@json` on POST / PUT / PATCH, else a query value. What comes back is a
          class with `@json` (with `?`: null for 404), a list, `string`, `json_value`,
          `http_response` or nothing; any other status throws `http_status_exception`.
          `@headers({ "Accept: ..." })` for an interface or one function. On the client:
          `base_url(...)` (once), `header`, `bearer`, `basic`, `timeout`, `retry`, `log`, and
          `add_interceptor { call -> ... call.proceed() }`. A body or result that is a class
          without `@json` is an error at the interface that names the parameter.
          `http_service` - a service written by hand, function by function - stays as it is.
          `@async` in front of a function also writes `<function>_async`, which sends the request
          on a coroutine and returns at once with a `deferred` to `await()` later (a `job` for a
          function that gives nothing); in front of the interface, for every function. The
          function itself still waits.
        * `std.net.api`: a web server from a class. `@server` in front of a class makes its
          functions with `@GET`, `@POST` ... the routes of a server, with the client's annotations
          read the other way around: parameters come from the route, the query, a header or the
          body (a parameter that is an `http_exchange` gets the request itself), and what the
          function gives back goes out as JSON (`?` and null: 404; nothing: 204; `@status(201)`
          for another status). A value that is missing or does not fit answers 400 without calling
          the function. The class gets `serve(port)`, `start(port)`, `stop()`, `before { }`,
          `after { }`, `routes(into)` and `host()`. `@server` in front of an interface writes
          `<interface>_server`, a server that asks an object of the interface - with `@api` on the
          same interface the client and the server are written from one declaration.
        * A `deferred<thing?>` gives null from `await()` when that is the answer (it threw before).
        * Two HTTPS connections started at the same moment on two threads no longer fail with
          "the library is already open" (Linux).
        * `std.net#http_service`: `request(method, route)`, `send_request(request, strict)` and
          `has_base_url()`, for code that puts a request together itself.
        * `std.generate`: a type tells the annotations of its class (`type.has_annotation("std.json#json")`,
          for a class the generator is not writing for) and its type arguments (`type.arguments`:
          `order` of `list<order>`); `generated_code.literal(text)` is text as a string literal of
          Sharp source.
        * `std.data`: `json_output` writes JSON text piece by piece (`raw`, `text`, `number`, `flag`,
          `nothing`, `begin_array` / `next_item` / `end_array`) and `json_reader` reads it piece by
          piece (`begin_object`, `next_member`, `name_is`, `next_member_among`, `begin_array`,
          `next_item`, `text`, `number`, `flag`, `take_null`, `skip`, `finish`) - the fast way when
          the shape of the text is known where the code is written: no `json_value` is made. A
          value of the wrong kind is a `json_exception` with its line and column.
        * `std.json`: JSON for a class. `@json` in front of a class gives it `to_json()` and
          `from_json(text)` (and `write_json(out)` / `read_json(from)` for text that is being
          written or read, `to_json_value()` / `from_json(value)`), written while the program
          is compiled - no reflection, nothing done when the program starts, and the same names in
          an obfuscated build. The text is written and read in one pass with no values in between;
          `benchmark/json` measures it against JavaScript. `@key("user_id")` in front of a field is its name in the text. A
          field can be text, bool, a number (the number classes too), an enum (by the name of its
          value), a date or time of `std.time` (`date`, `date_time`, `instant`, `duration`,
          `time_of_day`, `offset_date_time`, `period`: as their text), another class with `@json`,
          a `list<...>`, a map (`hash_map<...>` or `dictionary<...>`, written as an object; the
          key is text, an enum or a number), and any of them with `?` (`null`). Lists and maps
          hold anything of that again: `list<list<_int64>>`, `hash_map<string, list<order>>`,
          `list<string?>`. Reading sets every field the text has and leaves the others as the
          constructor made them. `@json` also goes on a class with type parameters -
          `@json class page<t> { items : list<t>; }`, then `page<user>.from_json(text)` - where
          `t` is text, bool, a number, a date or a class with `@json` (`std.json#json_of<t>`). What
          cannot be written - a `stable` class, a field of another type, a class that cannot be
          made without parameters - is an error at the class that names the field.
          `@format("dd/MM/yyyy")` in front of a field is the pattern its date or time is written
          and read with (`date`, `time_of_day`, `date_time`, `offset_date_time`, `instant`, also
          inside a list or a map; the letters of `std.time#date_time_formatter`); without it the
          ISO text. The pattern is tried while the program is compiled: a mistake in it, a letter
          the type has nothing for (hours of a `date`), or a pattern that cannot be read back is
          an error at the class.
        * `std.crypto` and `std.compress` use the VM's native library: `sha256` of 256 MiB
          3.1 s -> 0.1 s; `gzip` / `zlib` / `deflate` build codes for the data, as zlib does - a
          log of 1.8 MB 440 KB -> 330 KB (zlib at its best: 313 KB) - and read a stream ten times as
          fast. `deflate.level` (1 quick .. 9 small, 6 as it is). Every fingerprint is the same as
          before, and every stream is read by everything that reads the format. All of it is still
          written in Sharp too, for a VM without the library: `native_library.use = false` does the
          work that way, `native_library.is_there()` asks.
        * `regex` searches through the VM's native library: on 50,000 log lines, a pattern with
          groups and `.*` 275 ms -> 10 ms, `find` 135 -> 12, `matches` 87 -> 14, `contains` of a
          word 170 -> 4; counting and replacing in a text of 1.8 MB 5 to 8 times as fast. The
          pattern is still made ready in Sharp and every answer is the same (the tests hold the two
          against each other, pattern by pattern); a pattern that could take forever still cannot.
        * `json_parser` reads through the VM's native library, and `json_writer` writes strings in
          pieces and whole numbers digit by digit: a document of 4.5 MB (20,000 records) is read
          in 30 ms where it took 50, and written in 24 where it took 41; a document of 700 bytes
          is read in 3.3 us where it took 5.9. The value, and what is said about a text that is
          not JSON, are the same. `json_value.of_elements` / `of_members` make an array or an
          object from what it holds, in one piece.
        * `char_buffer`: `append_char` is `inline`, and a short text is appended without a call
          into the VM.
        * The functions of a list that take a block - `filter`, `map`, `fold`, `for_each`, `any`,
          `count`, `sum_of`, `group_by` ... (65 of them) - are `inline`: with `-O` each is a loop in
          the caller. `list<_int64>` through `map`, `filter` and `fold`: 24 -> 9.5 ns an element
          (the three loops written by hand: 4.9).
        * `std.net`: the HTTP server no longer keeps a thread busy with a connection that says
          nothing. A worker was tied to one connection until it closed, so a server with 16
          workers answered 16 open connections and let the rest wait or fail (browsers and clients
          keep connections open). Now a worker is busy only while a request is being answered:
          the open connections wait in a list the system watches, and one look serves every one
          that spoke. With 16 workers and 1,024 open connections: 943 never answered -> none, at
          53,000 requests a second (`benchmark/http`). The system holds up to 4,096 connections
          nobody has accepted yet (64 before); more open connections than `most_connections`
          (10,000) are answered 503 and closed. Requests sent in one go on one connection are
          answered in order.
        * `std.net#socket_readiness`: which of many sockets has something to read (the system's
          `poll`); `tcp_server.system_handle()`.
        * `json.of(thing)` and reflection write every field of an object. A field that only had
          the value it is declared with (`id : _int64 = 42;`, and no code that names `id`) was
          missing - `json.of(new widget())` gave `{}` - because the compiler leaves a field nothing
          names out of the program. A program that lists the fields of objects (`json.of`,
          `class_info.fields()`) now keeps every field of every class; a program that never does
          stays as small as it was.
        * `std.data#json_output`: `begin_object()`, `next_name(name)` and `end_object()`, for an
          object whose member names are only known when the program runs.
        * `std.reflect`: `has<t>()`, `find<t>()`, `annotations()`, `annotate(note)` and `remove<t>()`
          on a class, a field and a function read the annotations and change them while the program
          runs (`field.has<ignore>()`, `field.find<json>()?.name`). Putting the same annotation on
          twice, or one where it does not go, throws an `illegal_state_exception`; removing one that
          is not there answers `false`. The values of an annotation cannot be changed. Putting on one
          that is there already with the same values changes nothing. Carried annotations are read
          like written ones; removing an annotation removes what it carried, except what another
          annotation still there carries too or what was also put on by itself; one that is carried
          cannot be removed alone (an `illegal_state_exception` names its carrier); `annotate(new
          slow_network())` brings what it carries. `note.same_as(other)` tells whether two say the
          same thing, `note.carries()` lists what one carries.
        * `std.reflect`: `function.parameter(0)` gives one parameter of a function or a constructor
          by its place - its type, and the same five functions for the annotations written in front
          of it (`user.parameter(0)!!.find<path>()!!.name`). `null` for a place the function has not got.
        * `reflect.of<t>()` works in an obfuscated build (`-obf`): it no longer reads the class out
          of a name.
        * `std.testing`: flaky tests. `@flaky` in front of a `test "..." { }` marks a test that fails now
          and then for reasons outside it: when it fails - a check that does not hold, or any
          exception - the failure is printed on a line of its own (`flaky ... (failed: not counted)`, in a colour of its own), listed and
          counted apart in the summary ("all 12 tests passed, 1 flaky failed"), and the run still
          passes with exit code 0.
          When it passes its line says `(flaky)`. `@flaky(3)` tries the test up to 3 more times while
          it fails, each try with the group's `before_each` and `after_each` around it; the first
          try that passes ends it. `@flaky` in front of a group (`@flaky tests "network" { }`) makes
          every test in it flaky, the groups inside it included; the nearest `@flaky` decides the
          tries. An editor's test view shows a flaky failure as ignored.
        * `std.testing`: `current_test()` gives the running test - its `name`, `group`, `file` and
          `line`, and the annotations written in front of it, read with the words `std.reflect` has:
          `has<t>()`, `find<t>()`, `annotations()`. It works in the test and in the `before_each` and
          `after_each` around it, so one block can act on every test's annotations
          (`if(current_test().has<slow>()) { skip_test("too slow here"); }`). `current_group()` gives
          the group that is open the same way - its `name`, `file`, `line`, `parent()` and its own
          annotations. An annotation goes on a test or a group when it is declared `on test` or with
          no `on`; a group's annotations are the group's alone, the tests in it do not have them.
          `annotate(note)` and `remove<t>()` put one on and take one off while the tests run, as on
          a class (`if(cores() < 4) { current_test().annotate(new flaky(2)); }` in a `before_each`).
        * `std.testing`: any group and any test of the program can be found by name, whether it ran
          yet or not: `find_group("shop.import")` takes a group's full name, and from there
          `find_test("a large file")`, `find_group("csv")`, `tests()`, `groups()` and `parent()` lead
          to the rest. What is found reads and takes annotations like the running test, so one can be
          put on a test before it starts. A test whose name is made in a loop is known once it is
          reached.
        * `std.testing`: a mock can run a block when a call is made. `given { pins.write(any_number(),
          any_number()); }.does { levels[it.integer_at(0)] = it.integer_at(1); };` does the work a real
          one would; `.returns_integer { return levels[it.integer_at(0)]; }` (and `returns_decimal`,
          `returns_text`, `returns_bool`, `returns_object`) works the answer out at the call. `it` is
          the call: `integer_at(n)`, `decimal_at(n)`, `text_at(n)`, `bool_at(n)`, `object_at(n)` read
          its arguments. A place the call does not have, or an argument read as what it is not,
          fails the test and says what the call was.
        * std.crypto grows what Go's crypto packages give a server (manual: doc/CRYPTO.md). More hashes in the style of `sha256`: `sha224 sha384
          sha512 sha512_224 sha512_256 sha3_224 sha3_256 sha3_384 sha3_512 shake128 shake256 blake2b blake2s`. `mac` (HMAC with any SHA-2), `hkdf`
          (RFC 5869) and `pbkdf2_hmac` (any SHA, in the VM). AUTHENTICATED ENCRYPTION: `aead.xchacha20_poly1305(key)` (the default),
          `aead.chacha20_poly1305(key)` and `aead.aes_gcm(key)`; `seal` / `open` choose and carry a random nonce, bind associated data, and give
          the plaintext only when the tag is right (`authentication_exception`; `try_open`, `is_authentic`); `seal_with` / `open_with` take a
          nonce you manage, with its size checked. `aes_ctr` and `aes_cbc` (PKCS#7) for formats that need them, documented as legacy.
          KEYS: `x25519_private_key`, `ed25519_private_key`, `ec_private_key` (P-256, P-384, P-521: ECDSA with RFC 6979 deterministic nonces, raw
          or DER signatures, ECDH), `rsa_private_key` (PKCS#1 v1.5, PSS, OAEP, key generation of 1024 to 8192 bits) and their public classes;
          the interfaces `public_key`, `private_key`, `signer`, `verifier`; PEM and DER of PKCS#8, SPKI, PKCS#1 and SEC1 (read strictly,
          written as OpenSSL writes them); `keys.public_key_from_pem / private_key_from_pem` read any kind; `der`, `der_reader` and `pem` are
          public for certificate code. PASSWORDS: `password.hash` (argon2id, 64 MiB, 3 passes) / `verify` / `needs_rehash` / `derive`, reading
          argon2, bcrypt and scrypt texts made elsewhere; `argon2`, `bcrypt` and `scrypt` themselves. A wrong signature is `false`, never an
          exception. The new parts need the VM's crypto area and throw a `crypto_exception` without it.
        * `std.net` TLS for SERVERS: `tls_context` (certificates and keys from PEM files or texts, RSA and ECDSA, several certificates chosen by host name / SNI with `*.domain`, `protocols()` for ALPN, `handshake_wait`), `tls_server` (listen and `accept()` encrypted `tls_socket`s), and the server end of `tls_socket` (`tls_socket.accept(socket, context)`, `handshake()`, `requested_host()`, `protocol()`, `version()`). TLS 1.2 with ECDHE and AES-GCM / ChaCha20-Poly1305 only. The cryptography is BearSSL (MIT) in the VM; everything else is Sharp. See doc/HTTPS.md.
        * `http_server`: `tls(context)`, `serve_tls(port, context)`, `start_tls(port, context)`, `is_secure()` - the server is https; `shutdown(wait)` - a graceful stop (no new connections, idle ones closed, requests in progress finish with `Connection: close`, a deadline); `limits` (`http_limits`: `header_wait` - the slowloris defence, `most_header`, `most_headers`, `body_wait` + `slowest_body`, `write_wait`), answers 408 for a head or body that takes too long and 431 for a head that is too large; `http_exchange.query_string()`.
        * `https.redirect_server(port)` (plain http that answers 308 to https) and `https.hsts(server, seconds)`.
        * `http_line.set_deadline()` / `set_longest_line()`: a deadline for everything read, and the longest line, for the HTTP server's limits.
        * Fixed: `tls_socket` on Windows (SChannel) returned the server's close_notify record as 31 bytes of data at the end of a stream read to its end.
        * NEW PACKAGE std.pki (manual: doc/PKI.md): certificates, chains and tokens, all in Sharp on std.crypto. PEM files (`pem_codec`: strict and lenient reading,
          bundles, encrypted PEM refused with a message) and ASN.1 values (`asn1`: booleans, signed integers, bit strings with unused bits, every character string
          type, UTCTime and GeneralizedTime; `asn1_tree`: a strict DER tree with a depth limit).
        * std.pki X.509: `x509_certificate` reads certificates strictly (names with RFC 4514 text and RFC 5280 comparison in `x509_name`, validity, RSA / EC / Ed25519
          keys, basicConstraints, keyUsage, extKeyUsage, subjectAltName, key identifiers, authorityInfoAccess, crlDistributionPoints, nameConstraints, signatures with
          RSA PKCS#1 v1.5, RSASSA-PSS, ECDSA and Ed25519; SHA-1 refused unless allowed, MD5 never). `trust_store` loads roots from PEM bundles or files;
          `x509_verifier` builds chains by search (any order, extra and cross-signed certificates) and checks signatures, times, critical extensions, CA flags, key usage,
          path length, extended key usage, name constraints and host names (`x509_hostname`: RFC 6125, subject alternative names only, wildcard rules) and fails with
          a `certificate_exception` whose `reason` is a stable word. `x509_builder` makes self-signed and CA-signed certificates and `x509_request` reads and makes
          PKCS#10 requests (OpenSSL accepts what they make).
        * std.pki tokens: `jwk` / `jwk_set` (JSON Web Keys of RSA, EC P-256/384/521, Ed25519, X25519 and oct; RFC 7638 thumbprints; strict reading), `jws`
          (HS256/384/512, RS256/384/512, PS256/384/512, ES256/384/512, EdDSA), `jwt_verifier` (the verifier is told the algorithms and keys; `none` refused; a public key is never an
          HMAC secret; `jku` / `jwk` / `x5u` ignored; `crit` refused; duplicate members refused; size, depth and key size limits; exp / nbf / iat with leeway, iss, aud,
          sub, typ, required claims, max age), `jwt.sign` / `jwt.claims`, `jwks_client` (fetch, cache, `Cache-Control`, rate limited refresh on an unknown key id, stale use during an outage).
          JWE is not done.
        * `std.sql`: databases through one interface (like Go's database/sql and JDBC), all of it Sharp code: `databases.open("postgres://user:pw@host/db?sslmode=require")` (also `mysql://`, `sqlite:///file.db`, `sqlite::memory:`) gives a `db_pool`; `pool.sql("... ?").with(v).run() / list() / rows() / all<t>() / first<t>() / whole() / text() / exists()`, `pool.transaction { tx -> }` (isolation levels, read only, `tx.savepoint { }`, `transaction_retrying`), `pool.with_connection { c -> }`; `?` is the placeholder for every database
          * `db_pool`: max open / idle, idle timeout, max lifetime, health check (ping before hand-out), waiting in order of arrival with a timeout, `on_connect`, `stats()`, `prune()`; a connection that broke, was left in a transaction or half-read is thrown away
          * results stream: `db_rows` reads the rows off the connection as `next()` asks; `db_row` reads by name or position, typed (`whole` is exact to the last digit, `text`, `number`, `flag`, `bytes`, `date_value`, ...) and refuses NULL unless asked (`maybe_text`, `text_or`); `all<t>()` maps rows to objects of a class
          * `db_error` carries the SQLSTATE, the vendor code, the server's message, detail and hint, and the statement; `is_unique_violation()`, `is_deadlock()`, `is_retryable()` and others; `db_connection_lost`, `db_timeout`, `db_protocol_error`, `db_pool_error`
          * a driver interface (`db_driver`, `db_connection`, `db_prepared`, `db_cursor`) and `databases.register(driver)`
        * `std.sql` PostgreSQL driver (`pg_connection`): wire protocol 3 over tcp / tls: SSL request, logins cleartext, md5 and SCRAM-SHA-256, simple and extended protocol with a prepared statement cache, results in the text and the binary format (bool, ints, floats, numeric as exact text, text, bytea, dates, times, timestamps, uuid, json, jsonb, arrays), notices, `LISTEN` / `NOTIFY`, `COPY` in and out, cancel requests, timeouts
        * `std.sql` MySQL / MariaDB driver (`mysql_connection`): client protocol over tcp / tls: handshake v10, `mysql_native_password`, `caching_sha2_password` (fast path; full path over TLS), authentication switch, text protocol and prepared statements (binary protocol) with a cache, common types, several results, `KILL QUERY` cancel, timeouts; LOCAL INFILE is never answered
        * `std.sql` SQLite driver (`sqlite_driver`) over the `sqlite` class: streaming rows, exact types, SQLSTATEs worked out from SQLite's result codes
        * Not in the drivers: the RSA key exchange of MySQL's `caching_sha2_password` without TLS, SASLprep, SCRAM channel binding, GSS / Kerberos; the network drivers were checked against the documented messages and fake servers, not a real PostgreSQL or MySQL (doc/SQL.md lists the smoke test)
        * std.log: STRUCTURED LOGGING in the manner of Go's log/slog. A record is a time, a level, a message and typed
          attributes (`attr.text / integer / number / flag / elapsed / nanos / millis / moment / problem / group / lazy`);
          `slog` is the logger (`debug info warn error trace`, `log(level, ...)`, `with(attrs)`, `group(name)`, `enabled(level)`,
          `with_source(true)` for the file and line of the call); a lazy attribute is worked out only for a line that is written,
          and a disabled line allocates nothing. Levels are plain numbers (trace -8, debug -4, info 0, warn 4, error 8, and any
          number between: `log_level.info + 2` is "INFO+2"). Handlers: `text_handler` (logfmt, `key=value`, quoted and escaped
          so that a record is always one line), `json_handler` (one object per line, keys in a stable order, correct escaping,
          bytes that are not UTF-8 written as �), `console_handler` (colours with `ansi`), `multi_handler`, `level_filter`,
          `redacting_handler` (values of keys like password / token / authorization are replaced by [REDACTED]),
          `sampling_handler` (the first N of a repeated message per window, then `suppressed=N`), `async_handler` (a queue and a
          worker thread: with `drop_newest`, `drop_oldest` or `block` when it is full, a "log records dropped" note for a hole,
          `flush()` and `close()` write what is queued), and `rotating_writer` (a text_writer that appends to a file and rotates it
          by size, by day, or both, keeping the newest N). `log_context` keeps a request id and attributes per thread (`localized`)
          that every record carries. `access_log.install(server, logger)` adds one access line per request to an `http_server`
          through its before/after hooks (method, path, status, duration, bytes, remote) and a request id (the `X-Request-Id`
          header of the request when it is safe, else a new one; set on the answer too). `system_logger_bridge.attach(old, new)`
          sends a std.system `logger` into a `slog`. `log.info(...)` and the other helpers write to a default logger
          (`log.set_default`, `log.flush_on_exit()`). Manual: doc/LOGGING.md. std.system's `logger` is unchanged.
        * `std.sync` (new module, manual `doc/SYNC.md`): concurrency primitives and `context`, for threads and coroutines alike, built on
          the runtime's wait queues (no busy waiting, every wait has a `_for(ms)` form)
          * `rw_lock`: read-write lock, writer-preferring, `try_acquire_*`, `acquire_*_for(ms)`, `downgrade`, `with_read` / `with_write`
          * `once`, `once_value<t>`: run / compute once; `once.retrying()`, `once_value<t>.retrying(...)`, `run_for`, `value_for`
          * `wait_group` (`add`, `done`, `go`, `wait`, `wait_for`), `count_down_latch`, `cyclic_barrier` (with action, `barrier_broken_exception`, `reset`)
          * `event` (one-shot broadcast signal), `select_channel<t>` and `selector`: `new selector().receive(c, {...}).send(c, v, {...}).on_event(e, {...}).on_done(ctx, {...}).after(ms, {...}).otherwise({...}).run()`; random choice among ready cases
          * `context`: `background`, `with_cancel`, `with_timeout`, `with_deadline`, `with_value`, `cancel`, `check`, `err`, `done()`, `on_cancel`, `attach(job)`, `run(block)`; `context_cancelled_exception`, `deadline_exceeded_exception`
          * `error_group` (`with_context`, `set_limit`, `go`, `go_with`, `try_go`, `wait`, `wait_result`): the first error cancels the rest
          * `single_flight<t>`, `keyed_mutex` (`with_keys` locks in sorted order), `object_pool<t>` (plain and `bounded`), `sharded_map<k, v>` (`compute`, `get_or_create`)
        * std.time: TIME ZONES. `zone_id` (`zone_id.of("Europe/Paris")`, `of_offset`, `utc()`, `system_default()`, `available_ids()`,
          `of_windows_name("W. Europe Standard Time")`; also the ids "+02:00" and "UTC+2"), `zone_rules` (`offset_at`,
          `valid_offsets` of a local time, `next_transition` / `previous_transition` / `transitions_between`, `is_daylight_saving`,
          `standard_offset`, `daylight_saving`, `abbreviation_at` - CET, CEST, EST, PST), `zone_offset_transition` (a gap or an
          overlap) and `zoned_date_time` with the rules of java.time: a time in a gap moves forward, a time in an overlap takes the earlier
          offset (`with_earlier_offset_at_overlap` / `with_later_offset_at_overlap`), `plus_days` keeps the local time while `plus_hours`
          keeps the moment, `with_zone_same_instant` / `with_zone_same_local`, ISO text with the zone in brackets
          (`2024-03-10T03:30:00-04:00[America/New_York]`) and `parse`. Patterns get `VV` (the zone id), `z` (the short name) and `O`
          (`GMT+2`): `zoned_date_time.format(pattern)` / `parse(text, pattern)`. `instant.at_zone`, `date_time.at_zone` and
          `offset_date_time.at_zone_same_instant` make one from the older classes. The database is the IANA tz database 2026f, bundled
          as Sharp source (`zone_database_data.sharp`, 143 KB, generated by `tools/tzdata/generate_zone_data.py` from the pinned release),
          so Windows and Linux agree and nothing is read from the system; the far future follows the POSIX rule of each zone. The system
          zone is found from `TZ`, `/etc/timezone`, `/etc/localtime` or `tzutil /g`. Manual: doc/TIME_ZONES.md. Tested against 3,900
          moments, 2,800 transitions and 900 local times computed by Python's zoneinfo.
        * YAML is a package, not part of the standard library: `github.com/androdevcd/yaml` (`hone install github.com/androdevcd/yaml`, then `import ( yaml )`; YAML 1.2 read into and written from the `json_value` tree like the other data formats, with its own tests; manual: its README)
        * Data formats, all in Sharp, all on the `json_value` tree (so a class with `@json` goes through any of them with `to_json_value()` / `from_json()`); manual: doc/FORMATS.md
          * `std.data` TOML 1.0 (`toml`, `toml_reader`, `toml_writer`, `toml_document`): the whole grammar, all string kinds, integers in every base with 64 bit range checks, floats with inf / nan, offset / local date-times, dates and times (checked), inline tables, arrays of tables, the redefinition rules of the specification, line/column errors; dates and whole floats keep their type through `toml_document`; a writer
          * `std.data` MessagePack (`msgpack`, `msgpack_writer`, `msgpack_reader`, `msgpack_ext`, `msgpack_timestamp`): every type and width in the smallest form, the timestamp extension (4, 8, 12 bytes), float32, typed streaming reads (`has_value()` / `value_length()` cut a stream of pieces into values), strict bounds checks on every length, depth limit, UTF-8 validation
          * `std.data` CBOR (`cbor`, `cbor_writer`, `cbor_reader`): RFC 8949 with the preferred serialization (shortest heads, shortest exact float16 / 32 / 64), indefinite lengths, tags, simple values, big numbers; every example of Appendix A is a test
          * `std.proto` Protocol Buffers: `proto_writer` / `proto_reader` (the wire format: varints, zigzag, fixed, packed, groups, unknown fields, strict bounds, depth limit 100); `@proto_message` / `@proto_field(number, kind)` write `to_proto()`, `from_proto(bytes)`, `write_proto`, `read_proto`, `proto_unknown()` for a class (every scalar type, enums, messages, repeated with packing, maps, proto3 presence, unknown-field preservation); `proto_schema` reads a `.proto` file (proto2 / proto3) and encodes / decodes messages as `json_value`s without classes, `to_sharp(module)` writes the Sharp classes for it
          * `format_text` (`std.data`): the few helpers the formats share (UTF-8 append and validation, hex digits, the line and column of a byte)
          * `msgpack_floats`: float16 / float32 bits and numbers, used by CBOR, MessagePack and Protocol Buffers
        * std.net: INTERNET ADDRESSES. `ip_address` parses and writes IPv4 and IPv6 (every RFC 4291 form, written the RFC 5952 way, an address inside
          another `::ffff:a.b.c.d` with `unmap()`, zones with `parse_scoped`), says what an address is (`is_private`, `is_loopback`, `is_link_local`,
          `is_multicast`, `is_shared`, `is_global`), converts to numbers and bytes and gives the reverse-DNS name; `ip_network` is a CIDR range
          (`contains`, `overlaps`, `first`, `last`, `netmask`, `address_count`, strict or lenient parsing). Text that is ambiguous ("127.1", "010.0.0.1") is refused.
        * std.net: DNS. `dns_resolver` is a real DNS client (RFC 1035): A, AAAA, MX, TXT, CNAME, SRV, NS and PTR lookups over UDP with a random id,
          answers checked against the question and the server, retries across servers, TCP when an answer is truncated, CNAME chains, a TTL cache (and
          negative caching), and the system's own name servers (`/etc/resolv.conf`, or `ipconfig` on Windows). `dns_message` reads and writes the wire format
          and refuses hostile packets (looping or forward compression pointers, overlong names, lying lengths) with `dns_format_exception`.
        * std.net: MAIL. `mail_message` builds e-mail (text and html alternatives, inline images, attachments, encoded-word headers, quoted-printable and
          base64, correct folding, Message-ID and Date) and refuses header injection; `smtp_client` sends it (EHLO, STARTTLS required by default, implicit TLS,
          AUTH PLAIN / LOGIN / CRAM-MD5 / XOAUTH2, pipelining, SIZE, dot-stuffing with line ends made CRLF against SMTP smuggling); `mail_mime` and `net_dates`
          hold the encodings and the RFC 5322 / HTTP dates.
        * std.net: HTTP MIDDLEWARE for `http_server`, each installed with `install(server)` on the server's before / after hooks: `static_files` (ETag, 304, one
          range per request, directory index, path-traversal and Windows-name protection, symlink policy), `response_compression` (gzip / deflate by Accept-Encoding with
          q-values, size and type rules, Vary), `sessions` with `csrf_protection` (signed id cookie, store interface and an in-memory store, regeneration, timeouts, secret
          rotation), `cors` (origins and subdomain patterns, preflights, credentials rules), `security_headers` (nosniff, frame options, referrer policy, CSP, HSTS only over https),
          `request_limits` (path, headers, body by path, methods) and `http_cookie`.
        * std.net: HTTP CLIENT. `http_client.proxy` / `use_proxy_from_environment()` send requests through an HTTP proxy (CONNECT tunnel for https, HTTP_PROXY / HTTPS_PROXY /
          NO_PROXY); `jar_http` with `cookie_jar` keeps cookies between requests and across redirects; `retrying_http` repeats safe requests with backoff and `Retry-After`;
          `redirect_policy` limits redirects. The client now refuses a redirect from https to http (`refuse_downgrade`) and drops Authorization, Proxy-Authorization and Cookie
          when a redirect leaves the origin. `url.resolve` now removes "." and ".." segments from a relative redirect.
        * `std.compress`: streaming compression and decompression for every format, one interface (`stream_compressor` / `stream_decompressor`: write / flush / finish, feed / finish / is_done / unused)
          * `deflate_compressor` / `deflate_decompressor` (raw, zlib, gzip: `deflate_format.RAW / ZLIB / GZIP`): flush modes, preset dictionaries (zlib), multi-member gzip, `gzip_header` (name, comment, time, system, extra field), checksums kept as the data passes, data cut anywhere
          * `zstd` (+ `zstd_compressor`, `zstd_decompressor`): Zstandard 1.5.7, levels -7 to 22, dictionaries, checksums, concatenated and skippable frames, streams
          * `bzip2` (+ streams): libbzip2 1.0.8, block sizes 1 - 9, several streams in one file, small-memory decoding
          * `lz4` (+ streams): the LZ4 frame format (written in Sharp over liblz4 1.10.0's blocks), `lz4.compress_block` / `decompress_block`, `xxhash32_running`
          * `tar_reader` / `tar_writer` / `tar_extractor` and `tar`: ustar, pax and GNU long names, base-256 numbers, streaming events, byte for byte what Python's tarfile writes in ustar; `tar.extract_file` reads `.tar`, `.tar.gz`, `.tar.bz2`, `.tar.zst`, `.tar.lz4` in pieces; `tar.pack`, `tar.pack_gzip`
          * `crc32_running`, `adler32_running`, `compressing_writer`, `decompressing_reader` (std.io byte streams)
        * `std.compress`: guards against hostile data. The one-shot `decompress` functions stop at `compress_limits.output` (256 MiB) with `compress_limit_exception` and take a limit of their own (`gzip.decompress(data, limit)`, `deflate.decompress(data, limit)`, `zstd.decompress(data, limit)`, ...); stream objects take `limit(n)` and `ratio(n)`; zstd refuses windows over 64 MiB; tar has `tar_limits` and refuses `..`, absolute paths, drive letters, backslashes, and links / devices on extraction (`tar_unsafe_exception`)
        * `inflater` (deflate.sharp) has a `limit` (default `compress_limits.output`) and reads the stream through the native `which` 241 when the VM has the compress area
        * `std.text`: Unicode, native tables (Unicode 18.0.0): `utf8` (validate, code points, scrub, UTF-16 / UTF-32), `unicode` (category, script, numeric value, width, simple case of one code point), `unicode_text` (normalization NFC / NFD / NFKC / NFKD, equivalence, full case mapping with the final sigma, case folding and caseless comparison, grapheme clusters, words and sentences by UAX #29 (rules in `unicode_boundaries`, Sharp), display width, truncate / pad / center / wrap by columns)
          * verified against the official Unicode 18.0.0 test files (NormalizationTest, GraphemeBreakTest, WordBreakTest, SentenceBreakTest, CaseFolding, SpecialCasing)
        * `std.text`: `html` (escape for text, attribute, URL, JavaScript and CSS contexts, the HTML Standard's character references incl. all 2125 named ones, `strip_tags` - not a sanitizer), `html_template` (the `template` placeholders with escaping by context, refuses places that cannot be made safe)
        * `std.text`: `glob` / `glob_pattern` (`*`, `?`, `**`, classes, braces, escapes; linear-time matching), `mime` (about 150 extensions both ways, sniffing of about 40 magic numbers, `detect`), `text_diff` (Myers' lines and words, unified diff, patch apply and reverse), `idna` (Punycode RFC 3492, UTS #46 main steps for host names)
        * std.io: byte streams in the manner of Go's `io`: `byte_reader` / `byte_writer`, `bytes_reader`, `bytes_sink`, `stream_reader` / `stream_writer`, `limit_reader`
          (quiet or strict with `limit_exceeded_exception`), `tee_reader`, `multi_reader`, `multi_writer`, `section_reader`, `counting_reader` / `counting_writer`,
          `streams.copy` / `copy_n` / `read_all(source, most)`; `pipe`, a synchronous in-memory pipe between threads or coroutines with close and error propagation.
        * std.io: file systems as values (`fs`, `writable_fs`; Go's io/fs): `dir_fs`, `memory_fs`, `fs_zip` (a zip archive), `embedded_fs`, `fs_utils.sub` (a directory as a root),
          `walk`, `copy_tree`, and `glob` over any of them (`*`, `?`, sets, `{a,b}`, two stars for any depth). Paths are cleaned and cannot leave the root.
        * std.io: `@embed("file")` and `@embed_dir("folder")` (optionally with a glob) put files into the program while it is compiled, each stored as text, or deflated, or in base 64,
          whichever is smaller, and unpacked when read; usable wherever an `fs` is accepted.
        * std.testing: `benchmark` (warm-up, calibrated runs, samples until stable, ns/op, ops/s, bytes per run, comparison of two implementations, JSON / CSV output) and
          `fuzzer` (mutation and structure-aware input, shrinking, a corpus folder replayed on every run, deterministic by seed) for use inside ordinary `test` blocks.
        * std.cache (new module): `cache<k, v>` (LRU by count and weight, expiry after write / access, loading with single flight, eviction callbacks, stats), `ring_buffer<t>`,
          `bloom_filter`, `expiring_set<t>`.
        * std.schedule (new module): `cron_expression` (5 or 6 fields, names, ranges, steps, `L`, `W`, `#`, shorthands, `next_after`, `previous_before`) and `scheduler` (fixed delay, fixed rate,
          cron, one-shot; overlap policies, failure isolation, graceful stop; testable with a manual clock).
        * std.resilience (new module): `retry` (backoff, jitter, limits), `circuit_breaker` (rolling window, half-open probes, events), `bulkhead`, `timeout_guard`, `hedge`.
        * std.image: PICTURES. `image` is width * height RGBA pixels (8 bits, one `_int8[]`) with `image.load / decode / save /
          to_png / to_jpeg / to_gif / to_bmp / encode`, `pixel / put / fill / fill_rect / line / rect / circle / fill_circle`,
          `crop / resize(filter) / scale / fit / rotate_90 / rotate_180 / rotate_270 / flip_horizontal / flip_vertical / transpose /
          rotate(degrees, expand, background, smooth)`, `gray / brightness / contrast / gamma / invert / threshold / map_colors /
          blur / flatten / histogram`, and `draw(other, x, y, mode, opacity)` with the Porter-Duff rules (`blend_mode`). Reads PNG
          (every colour type and bit depth, interlaced), JPEG (baseline and progressive), GIF and BMP, found by their bytes; writes PNG
          (gray / palette / RGB / RGBA picked from the pixels, filters, compression level), JPEG (quality, 4:4:4 or 4:2:0), GIF
          (median cut, dither) and BMP. `animated_image` reads and writes GIF animations (delays, loop count). `image_info.of(bytes)`
          gives format, size, frames and the EXIF orientation WITHOUT decoding; `image.decode_upright` applies the orientation.
          Resizing has `nearest / bilinear / bicubic / lanczos / box` and filters properly when shrinking (premultiplied alpha).
          SAFETY: the size is read from the header first and refused above `image_limits.max_pixels` (50 million) with
          `image_limit_exception` before anything is allocated; GIF frames and animation pixels are limited too; a PNG stream that
          expands past what its header says is stopped. `encode_options` chains the choices of the encoders. Manual: doc/IMAGES.md.
        * std.metrics: METRICS for a server, in the Prometheus way. `counter`, `gauge`, `histogram` (the latency buckets, `linear`, `exponential`, or
          your own), `summary` (quantiles over a sliding window in bounded memory - a merging t-digest) and the labelled forms `counter_vec`,
          `gauge_vec`, `histogram_vec`, `summary_vec` (`with("GET", "200").increment()`), made through a `registry` (`registry.shared()`, or the `metrics`
          class, which is the shared one shorter) with metric and label names checked as Prometheus checks them. Counting takes no lock - atomics: two
          threads that count 100,000 each leave 200,000 (30 ns for a counter, 70 ns for a histogram observation). The number of series of a labelled
          metric is capped (2000): the ones after it go to one `overflow` series and are counted, or throw. `exposition` writes the Prometheus text
          format 0.0.4 and OpenMetrics text, with the exact escapes of both. `metrics_http.mount(server)` is `GET /metrics` (OpenMetrics when the request asks for it).
          `http_metrics` counts requests, requests in flight, duration and the size of answers by method, route PATTERN and status,
          either by wrapping the routes (`instrument(server)`, exact, also when a handler throws) or through the server's hooks (`attach`).
          `process_metrics.install(registry)` adds the process (start time, uptime, CPU, resident memory, threads and open files on Linux) and
          the runtime (memory, limit, pressure, collections young and full, pause times). Manual: doc/OBSERVABILITY.md.
        * std.health: HEALTH CHECKS. `health.shared().check("database", { -> check_result.of(ping(), "no answer") })` with a timeout (a check that
          is stuck is "down" at its timeout while the report goes on), `cache_for`, `depends_on` (a check whose dependency is down does not run),
          `kinds("live" | "ready" | "startup")`, `not_critical`; the checks of a probe run at the same time. `health_http.mount(server)` is
          `GET /health /live /ready /startup`: 200 for up and degraded, 503 for down, a JSON report (messages only with `verbose`).
          `set_ready(false)` makes readiness say "draining" for a graceful shutdown.
        * std.trace: TRACING. W3C Trace Context (`trace_context.parse` of `traceparent` with every invalid form of the specification refused,
          `trace_state` for `tracestate`), spans (`tracer.shared().in_span("name") { ... }`: attributes, events, links, status, the current span of
          each fiber, `carry` to hand it to another thread or coroutine), samplers (`always_sampler`, `never_sampler`, `ratio_sampler`,
          `parent_sampler`), exporters (memory, console, JSON lines to a file, OTLP/HTTP JSON for any OpenTelemetry collector) behind a batch
          processor with a bounded queue that DROPS spans instead of making the program wait, and `trace_http.instrument(tracer, server)` /
          `trace_http.send(tracer, request)` to carry a trace from one server to the next. The current span is kept in a `localized` variable.
        * std.vars: PUBLISHED VARIABLES (Go's expvar). `vars.shared().integer("jobs")`, `.text`, `.decimal_number`, `.counts`, `.function`;
          `vars_http.mount(server)` is `GET /debug/vars` (all of them as one JSON object with the runtime's memory and collector figures) and
          `GET /debug/profile` (the table of `-profile`), for requests from this machine only unless you give a rule.
        * `http_server`: when a handler throws (`http_error(404)`, or any exception answered with 500) the `after` hooks now run
          for the answer the server makes, so the access log, metrics, CORS, security headers and compression see error answers
          too. A hook that throws in that case is passed over.
        * std.testing: `SHARP_TEST_TIMES=1` (or the argument `-test-times`, `-test-times 60`) prints, after the summary, the slowest tests of the run
          (seconds and full name; 40 by default) and the time of the tests in every group two and three names deep. Normal output does not change.
        * std.testing: `@slow` (`@slow("why")`) on a test or a group, and FAST mode: `SHARP_TEST_FAST=1` or the argument `-test-fast` leaves every `@slow`
          test and group out, shows each as `skip ... (skipped (slow: why))`, and counts them in the summary (`all 16404 tests passed, 8 skipped as slow`).
          A `@slow` group is left out whole (its lines do not run); its declared tests are the ones counted.
    # Virtual machine
        * A program built with `-profile` (or `-profile all`, `-profile locks`) watches its `lock(x) { }`
          blocks and writes, when it ends or is asked to stop (Ctrl+C), for every place that has a lock: how
          often the block was entered, how often it had to wait, how long it waited and how long it held
          the lock; and the threads still waiting, with who holds what they wait for. Two threads that wait
          for each other are reported the moment the second one starts to wait, with the place each waits
          at. A program built without it pays nothing.
        * A decimal is turned into text without making strings on the way and, for the ordinary ones (up to 6
          places: prices, coordinates), without trying digit counts: 60 ns to 8 for one decimal, in printing,
          `to_string()`, text + number and JSON alike. The text is the same as before (67 million values
          compared). JSON writing looks at the characters of a text 8 at a time, asks memory for the objects
          it will write ahead of time (a page of 20 users that were not just used: 53 Âµs to 47 Âµs), and writes
          a whole list of objects in one call. Together a JSON-heavy answer is about twice as fast.
        * Windows: the VM asks for a 1 ms timer for its process, and `thread.sleep` uses `Sleep` - a sleep of
          1 ms took 15.6 ms before (a wait with a timeout in the system's `poll` too).
        * Two instructions for the text of a string, compiled into machine code instead of an interrupt (about 25 ns
          each): `strhash` (the hash `string.hash_code()` gives, one read of the string's header once it is
          worked out) and `streq` (do two strings hold the same characters: the same object, a different length,
          up to eight characters in one read, or two known hashes that differ end it without a call; longer texts
          are compared by the runtime). Written in an `asm` block as `strhash ebx, [text]` and
          `streq ecx, [left], [right]`; the x64 JIT inlines them, the ARM JIT calls the runtime, the interpreter
          does the same. `string.hash_code()` and `string == string` use them: a hash is read from the header (21 ns -> 2 ns) and equal texts compare in 7 ns (23), so a lookup in a map of texts is about three times faster.
        * Every object has `identity_hash()`: where it is in memory, the number that is its alone
          while it lives (objects never move) - Java's identityHashCode.
          A call of it is no call: the compiler writes the VM's instruction in its place (with and
          without -O, in the interpreter and in machine code).
        * `to_json()` of a class with `@json` is written by the VM itself, in one call: it walks
          the object and writes the text. An order with five lines is written about three times
          as fast. Text, bools, numbers, enums, other such classes and lists of those are done
          this way; a class with a date or a time, a map, type parameters or a class above it
          is written by the code in Sharp, as before, and gives the same text.
        * `from_json(text)` of a class with `@json` is read by the VM too: it goes through the text and puts
          every value straight into its field, asking the program only to make objects and lists (so their
          constructors run) and to check the class's rules. About 2.5x as fast. Read in Sharp as before: date
          and time, map, `@format`, type parameters, a base class, and any text that is refused - so errors say
          what they said. Needs the VM and the library of the same state (VM 4.0.38).
        * A program built with `-profile` also writes its table to a file when the environment
          variable `SHARP_PROFILE_FILE` names one: a line a function, with its times, its calls
          and the file and line it is written at (for tools; the table on the console is as ever).
        * JSON is read by yyjson, built into the VM (runtime/interrupts/native/yyjson, version
          0.13.0), and the document's values are made by the VM itself, straight from what it
          read - no code of the library runs for a value. 200,000 small documents read and
          written: 191 ms -> 99 ms (Node: 106); a megabyte: 14.5 -> 9.3 ms. A text that is not
          JSON, one nested too deep, and an object that names a member twice are read by the
          parser in Sharp, as before.
        * The VM's own JSON scanner and its own loop for regular expressions are gone: yyjson and
          PCRE2 do that work now.
        * The native library writes JSON as well as reading it: `json_writer` (and so
          `to_string()` of a document) hands the whole document to the VM, which walks it and
          writes the text - on one line or indented, with or without characters outside ASCII. A
          megabyte of JSON is written in 1.7 ms instead of 3.9. Sorted names are still written
          in Sharp.
        * Regular expressions are searched by PCRE2, the Perl-compatible library, built into the
          VM (runtime/interrupts/native/pcre2, version 10.49) - in machine code made for the
          pattern on x86-64 and ARM. `count`, `find_all`, `replace_all` and `replace_first` are
          one call into it for all matches. A megabyte of log searched three ways: 17.7 ms ->
          6.6 ms, level with Node.
        * A thread coming back from a C function no longer takes a lock that the whole program
          shares (it does so only while a collection is running). Threads that each talk to their
          own socket or file no longer wait for each other: the http server at 64 connections
          went from 52,000 to 102,000 requests a second by this alone.
        * Three interrupts for the timing of functions (0x7b - 0x7d), asleep unless the program
          was built with `-profile`.
        * A native library inside the VM (`runtime/native_library`): SHA-256, SHA-1 and MD5,
          CRC-32, DEFLATE both ways, the search of a regular expression, and the reading of JSON, done by the processor directly - SHA-256 with the
          processor's own instructions for it where it has them. The folder stands on its own
          (bytes and lengths in, bytes and numbers out; nothing of the VM), reached through one
          file, so that it can be built as a shared library of its own later.
        * `x is shape` and a cast (`x as shape`) are answered from one bit. Whether an object of
          one class is another is worked out for every pair of classes when the program is loaded
          (a table of bits: 280 KB for 1,500 classes); before, each test walked the class's bases
          and interfaces, and machine code left for C++ to ask. In machine code on x64 the bit is
          read in place: one `is` 66 -> 1.2 ns, one cast 11 -> 1.4 ns. A cast that is wrong still
          raises its exception, with the same message.
        * Three instructions, written by the compiler for choices that are looked up: `jtab_s`
          (the number in a slot picks one of the jumps that follow it), `classof_s` (the number of
          an object's class) and `vtab_s` (the number in a slot picks one of the numbers that
          follow it). The interpreter and the machine-code compilers for x64 and ARM have them; in
          machine code `jtab_s` is one indexed jump. A program built by this compiler needs this VM.
        * The time never goes backward. `nano_time()`, the system clock and everything that reads
          them still get the nanoseconds since 1970, but when the machine's date is corrected
          backward while a program runs, the program's time goes on counting from where it was
          instead of stepping back (a measured amount could be negative before). A correction
          forward, and the time a machine slept, are followed. What the VM itself waits for (a
          thread that is asked to stop inside C++, a sleeping thread) is measured on a clock
          that does not jump at all.
        * Holds the annotations of every class, field and function, for `std.reflect`.
        * Calls between compiled functions are cheaper on x86-64 (4.0.24): a call no longer writes
          the fiber's record of what runs (function, frame, call depth) on the way in and on the
          way back - compiled code keeps it in registers and writes it only when the runtime is
          about to look. A function that calls itself, or one compiled earlier, is called at its
          address without asking whether it is compiled. Recursive fib(42): 2.71 s -> 1.59 s with
          -O, 90 -> 61 machine instructions a call. (ARM is as before.)
        * Windows: a program no longer uses a whole processor core while it does nothing. The
          collector's helper thread sleeps half a millisecond between two looks, and on Windows
          that sleep returned at once, so the thread ran without pause for as long as the program
          lived - an idle server used 3 s of processor time in 3 s. A program that had to share
          one core with it (a small cloud machine, a container) ran at half speed.
        * Two instructions for a division by a number written in the program, `idiv_s` and
          `imod_s` (the number is in the instruction): what the compiler writes for `x / 10`
          and `x % 10` with `-O`.
        * x86-64: a function whose loops keep more than four whole numbers going has six of them
          in processor registers, where every function had four. Such a function keeps two of
          the VM's own registers in memory, which code built with `-O` hardly uses in a loop.
          A hand-written SHA-256 1.16 times as fast, scanning numbers out of text 1.5 times.
          (`SHARP_X64_SIX_HOMES=0` in the environment: four, to compare.)
        * The native library has a CRYPTO AREA (numbers 100 to 199 of the `native_library` interrupt, `runtime/interrupts/native/area_crypto.cpp`):
          SHA-224/384/512, SHA-512/224 and /256, SHA-3, SHAKE and BLAKE2 as running hashes, HMAC and PBKDF2 with any SHA-2, AES-GCM, AES-CTR,
          AES-CBC, ChaCha20-Poly1305 and XChaCha20-Poly1305, X25519, Ed25519, ECDSA and ECDH on P-256, P-384 and P-521, RSA (PKCS#1 v1.5, PSS,
          OAEP, key generation), Argon2, bcrypt and scrypt. The cores are BearSSL, Monocypher, tiny_sha3 and crypt_blowfish (all
          permissive; `runtime/third_party`), built whole as published; they take the same time whatever the secrets are.
        * Native library `which` 401 - 407 (area `misc`, `area_tls.cpp`): TLS server sessions over BearSSL (certificates and key, a session per connection, a "pump" that exchanges the bytes that arrived and the bytes to send). New vendored library `runtime/third_party/bearssl` (MIT).
        * Native library: the area `compress` (`which` 200 - 249, `runtime/interrupts/native/area_compress.cpp`): Zstandard, bzip2, LZ4 blocks, xxHash32, DEFLATE in parts (`sn_deflate_part` / `sn_inflate_part` added to `runtime/native_library/deflate.cpp` and `inflate.cpp`)
        * Libraries of others in `runtime/third_party/`: zstd 1.5.7 (BSD-3-Clause), bzip2 1.0.8 (bzip2 licence), lz4 1.10.0 (BSD-2-Clause); stream state lives in arrays of the VM's own (zstd static contexts, bzip2 allocator hooks), so nothing is allocated outside the VM and nothing can leak
        * Native library: the area `text` (`which` 250 - 299, `runtime/interrupts/native/area_text.cpp`, door `platform.kernel#text_door`): UTF-8 check / decode / encode, properties, case mapping, normalization, grapheme boundaries, class arrays for word / sentence / script
        * Libraries of others in `runtime/third_party/`: utf8proc 2.12.0 (MIT, Unicode 18.0.0 data, about 360 KB), `ucd_tables` (generated by `generate.py` from the Unicode Character Database 18.0.0: scripts, word and sentence break classes, numeric values, special casing; about 100 KB)
        * Native library, area `image` (numbers 300 to 349; runtime/interrupts/native/area_image.cpp, door_image.sharp): decoding
          with stb_image (PNG, JPEG, GIF, BMP), the JPEG encoder of stb_image_write, own PNG and GIF encoders (PNG on the VM's
          DEFLATE, GIF with LZW and a median-cut quantizer), resize (five filters, widened for shrinking), gaussian blur, Porter-Duff
          compositing, rotation by any angle, right-angle turns, colour maps, crop. New: runtime/third_party/stb/ (stb_image 2.34,
          stb_image_write 1.19, public domain / MIT) with three small changes listed in its VERSION.txt (JPEG chroma choice, top-down
          BMP, a ceiling on the zlib expansion of a PNG).
        * `thread.join()` no longer returns at once for a thread that the machine has not got round to running yet. On a busy
          computer a thread could still be waiting to start when the old code stopped waiting for it after about 50 ms; `join()`
          then answered "failed" without waiting, and `start()` answered 255 for a thread that started fine a moment later.
          Both now wait for the thread. (Found by a rare failure of a test that closes a channel after joining its producers.)
        * On Linux a thread that has ended gives its stack back at once. Threads were created in a way that keeps the stack of every
          finished thread until somebody joins it, and most threads are never joined: a program that started thousands of short
          threads (a server that makes workers for every start, a thread for each request) kept 2 MB of address space for each and,
          on a 32-bit system such as a Raspberry Pi, died with "out of memory" after about 1500 of them while its heap was nearly
          empty. 2,600 short threads now leave 230 MB of address space mapped, where they left 5.4 GB. `join()` waits for the thread to
          say it has ended

        * The Linux VMs (x86-64, ARM 64 and ARM 32 bit: `sharp`, `sdb`, `sharpgui.so`) run on systems with glibc 2.35 or newer: Ubuntu 22.04, Raspberry Pi OS Bookworm and everything newer. They were built on Ubuntu 24.04 (glibc 2.39) and needed 2.38 before. The build includes `runtime/glibc_compat.h` in every Linux compile; no code and no speed changed.
    # CLion plugin (0.5.19)
        * Typing the places of an `annotation` declaration - after `on`, and after each `,` - lists
          the ones not written yet (class, field, function, param, test), each with what it means.
        * The Sharp Profile panel also shows the table of a plain Run when the project's
          settings.json says `"profile"`; and when nothing was timed it says why.
        * A "Sharp Profile" panel: "Run with Sharp Profiler" on a green arrow, or "Profile" in a
          run configuration, runs the program with every function timed and then lists them -
          own time, share, whole time, calls, time a call, time waited - slowest first. A click
          on a column's title sorts by it, a field narrows the names, a check box leaves the
          library out, and a double click opens the function. It shows the run that just ended,
          not a live one. Every function is timed (`-profile all`) unless the configuration's
          compiler options name `-profile` themselves.
        * `inline` is coloured and completed as a keyword.
        * Reformat Code lays out an annotation that names several places with `on` on a line of its
          own and one place on a line, the later ones under the first; one place stays on the
          declaration's line. `on` is coloured there too.
        * Reformat Code moves a text block with the line it opens on: its lines stand one level in
          from that line and the closing backtick under its start. The lines keep their places
          among each other, so the text is the same.
        * Text blocks (a string between backticks, over several lines) are coloured as strings, with
          their `$name` and `${ }` and the two escapes `\$` and `` \` ``; the formatter leaves what
          is inside one alone.
        * What generators wrote is known to the editor after a check: a function a generator added
          to a class is offered by completion, and calling it is not marked as a mistake.
        * Annotations in front of a parameter (`def user(@path("id") id: _int64)`) and in front of
          an `annotation` declaration are coloured; hovering an annotation shows `param` and `test`
          among the places it goes.
        * Annotations: `annotation`, `on` and the name after `@` are coloured; hovering `@route`
          shows the annotation with its values and defaults, and Ctrl+click goes to its declaration;
          the names of values written by position are shown in front of them (`path: "/users"`);
          completion after `@` lists the annotations, and inside the brackets the names of the
          values that are not written yet.
        * Completion after a call that ends in a block: `names.filter { it.size() > 1 }.` now lists
          what the call gives, like `names.filter({ ... }).` did. The whole call no longer has to be
          put in parentheses first.
        * Packages (hone): for a project with a settings.json the plugin reads `packages.lock` and `packages.local` beside it (and again whenever they or
          settings.json change, also when `hone` changed them from a terminal) and lists the folder of every locked package under External Libraries
          like the standard library: the folder a link names in packages.local, else `<cache>/<address>/<version>/` (the cache is `HONE_CACHE`, else
          `%LOCALAPPDATA%\Sharp\packages` or `~/.sharp/packages`). A package's tests and build folders are left out, as the compiler leaves them out;
          a package that is not in the cache is skipped. Completion, go to declaration, find usages and documentation for the package's names come from the
          compiler's index as before
        * A file of a package shows a banner: from the cache, `github.com/x/y 1.2.0 from the packages cache (read-only). To edit a package use: hone link
          github.com/x/y <folder>`; from a linked folder, `linked working copy of github.com/x/y`
        * New tool window "Sharp Packages": every package of the lock with its version, its status (installed, MISSING from the cache, linked to
          <folder>), who needs it (this project, or the packages whose settings.json list it) and the lowest Sharp it says it needs. Buttons: Run hone
          install (the output goes to the Run window, the panel reads again when it ends), Open in Explorer, Open settings.json
        * A balloon when a project opens, and when the lock changes, if locked packages are not in the cache: `2 packages are not installed:
          github.com/x/y 1.2.0, ...` with the action Run hone install (once per change; the same list is not said again; it goes away when everything is there).
          The `hone` that runs is the one beside the configured Sharp (`bin/hone.cmd`, `bin/hone`), else the first on the PATH; if there is none the
          plugin says so and how to install Sharp's newest build
        * settings.json: a weak warning on a line of `packages` that packages.lock does not list (`not locked: run hone install`) or lists at another version
          (`the lock has 1.2.0: run hone install`)
    # Tools
        * The latest snapshot is in the repository (snapshots/latest/sharp-snapshot.zip, kept
          with git LFS): every snapshot replaces it and is committed with its pin, so any commit
          can rebuild its own compiler - the chain takes the zip from there when the numbered one
          is not on the machine.
        * Every build of the compiler starts from that pinned snapshot - it compiles the sources,
          and what it makes compiles them again - and never from a compiler left on one machine.
          A new language feature used by the compiler or the library therefore needs a snapshot
          first; the build says so when the pinned compiler cannot read the sources.
        * `benchmark/node`: Sharp measured at what Node does best - pipelined requests, 10,000
          quiet connections, a browser's headers, every processor, and JSON, regular expressions,
          text, timers, maps, SHA-256 and gzip (`bash benchmark/node/run.sh`).
        * The licences of everything built into Sharp are in one file, `THIRD_PARTY_LICENSES.txt`
          (the old `NOTICE` is folded into it), and it now includes PCRE2, sljit and yyjson. Every
          release and every snapshot carries it, with `LICENSE`.
        * `benchmark/http/load.js` counted every reply sent in pieces (Node's) twice and then sent
          two requests for it; it reads such replies whole now. `benchmark/http/server.js` is the
          same server on Node.
        * A stress test of annotations (`python3 test.py only 22`): a generated program of 5000
          classes with 32,500 annotations, each read back; it prints compile time, start-up time
          and memory beside the same program without annotations.
        * The scripts that build, test and release Sharp are Python instead of bash:
          `python3 build-scripts/build.py`, `python build-scripts\release.py` and `test.py` at the top
          of the repository take the place of `build.sh`, `release.sh` and `test.sh`, with the same
          words (`build.py install`, `build.py snapshot 0.7.1`, `test.py vm full`). They are made of
          one file for each kind of work, in `build-scripts/steps/`. On Windows they start from any
          terminal (Git Bash is no longer needed to build) and run the Linux half inside WSL
        * One test command: the numbered tests are words of `test.py` too (`test.py numbers`,
          `test.py only 8 9`, `test.py short`)
        * A Raspberry Pi builds and installs with `python3 build-scripts/install_from_source.py`
        * What a release's zip carries is unchanged: its installers are bash and cmd, and need no Python
        * hone, the package manager of Sharp, written in Sharp (hone/, its own version number, its own suite: `python test.py hone`):
          `hone install <package>[@version]`, `hone install` (everything settings.json lists, from the lock), `hone uninstall`, `hone update
          [package]` (newest version of the same major number), `hone list` (who needs what, and a mark where a newer version exists),
          `hone link <package> <folder>` / `hone unlink`, `hone check` (is a package ready to publish), `hone login` / `hone logout`
          (a GitHub token, optional: `login` asks GitHub whether the token is good before it keeps it, and stores nothing when GitHub refuses it or cannot be reached), `hone --version`, `hone help`; `-p <project>` names the project. A package is a GitHub repository
          (`github.com/<owner>/<repo>`, written in lower case everywhere), a version is a git tag `v1.2.3`; public repositories only, for now
        * hone changes only the `packages` member of settings.json, as text (every other byte of the file stays: its indentation, arrays, line ends, final newline), and writes `packages.lock` (every package the build uses, also those that
          came in through others, with the sha256 of its unpacked files); a command that fails changes nothing. Two packages that want
          different versions of a third: the higher wins; never a newer one unless `hone update` moves it; two different major numbers is an
          error naming who asked for which. A downloaded tree whose hash differs from the lock is refused ("is not the code this project was
          locked to"). A package's settings are checked at install: `kind`, `package` (its address), `version` (its tag), `sharp` (not newer
          than the installed Sharp), modules named after the package, and `required` blocks of `native` (an arm-only package is refused on x86
          with the reason, and nothing is changed)
        * hone reads tags from git's own list (`.git/info/refs?service=git-upload-pack`) and downloads the tag's zip: no GitHub REST API for
          the usual work; the API is the fallback for the tag list only; "the anonymous limit is used up" says to run `hone login`
        * hone goes through the proxy the environment names (`HTTPS_PROXY`, `HTTP_PROXY`, `NO_PROXY`, the lower case names too) for every request: the tag list, the archive, the REST fallback and the token check. A login in the proxy address is used and never printed; a proxy that cannot be reached or refuses says `hone: could not reach GitHub through the proxy <host:port>`; the GitHub token goes only into the tunnelled request
        * `python test.py hone [group]` runs hone's suite on Windows and Linux (no WSL needed); no test needs the internet except the group
          `hone.live`, which skips itself when GitHub cannot be reached
        * Every version of Sharp now lives in its own folder, side by side: `%LOCALAPPDATA%\Sharp\versions\<version>` (Linux: `~/.sharp/versions/<version>`), a text file `current` names the one in use, and `bin` holds small starters (`sharp`, `sharpc`, `hone`, `sdb`) that never change and run that version. An install adds a version, makes it the one in use, and never replaces another (the same version again is replaced; on Windows it stops, changing nothing, when a program of that version is running). Development builds (`build.py install`, the Raspberry Pi installer) are `<version>-dev` folders beside the releases
        * `sharp` on Windows is now a tiny native starter (6 KB, no C library): it reads `current` and starts that version's `sharp.exe` with the same arguments, input, output and exit code, for about 2 ms a run on Linux (a script) and 10 ms on Windows (starting the second process); `SHARP_VERSION=<version>` chooses another version for one run (also for `sharpc` and `hone`), `SHARP_INSTALL_ROOT=<folder>` another install folder. The starters say `no Sharp version is selected: run hone sharp use <version>` when `current` is missing and `version <v> is not installed` when it names a folder that is not there
        * The installers move an old flat install (sharp, compiler and lib directly in the install folder) to `versions\<its version>` before they install, and delete nothing. They take `/root <folder>` (Windows, with `/quiet`) and `--root <folder>` (Linux): another install folder, the PATH is then left alone. The uninstallers remove `bin`, `versions` and `current` and keep the `packages` folder and `github.token`
        * `build.py install library` changes the library of the version in use only when it is a development build; the starters tell the programs they start `SHARP_ROOT`, and the `hone` starter also `HONE_HOME` (the folder of the version in use)
        * `hone sharp` manages the installed Sharp versions side by side: `hone sharp list` (installed, the one in use marked, development
          builds marked `dev` / `snapshot`, then the releases there are that are not installed and `newest: <v>` / `up to date`; `--offline`
          asks nobody), `install [version] [--use]` (the newest when none is named; checks the download's sha256 against versions.json;
          unpacks into versions/<v>.part and renames when whole; takes shared/ and the part for this machine; a failure leaves nothing),
          `use <version>`, `update` (installs the newest and switches), `uninstall <version>` (refuses the version in use), `prune` (removes
          every release but the one in use after asking; `--yes` does not ask). Development builds are never downloaded over, never pruned,
          never offered as newer; removing one needs `--yes`. packages/ and github.token are never touched
        * The versions come from versions.json on the Sharp site (https only, through the proxy the environment names); an unknown `format`
          is refused ("run hone sharp update with a newer hone"). For tests and CI: HONE_SHARP_HOST_FOLDER (a folder with versions.json and
          the zips) and SHARP_INSTALL_ROOT (the install root; else SHARP_ROOT, else the folder above versions/ when HONE_HOME is
          <root>/versions/<v>, else the default)
        * The website now has `versions.json` at its root: the list of Sharp releases (version, date, VM version, link to the notes, and the
          address, size and checksum of the download) that `hone sharp` installs from. It is made with the rest of the site from the release
          zips and the changelist; only releases from the first one that contains hone are listed, never development builds or snapshots.
          `python3 tools/site/versions_json.py` shows it without building the site.
        * Releases are now built for platforms, one zip each, all with the same version: `sharp-<version>-windows-x64.zip`, `-linux-x64.zip`, `-linux-arm64.zip`, `-linux-arm32.zip` (ARMv7 and newer, hard float: a Raspberry Pi 2 and up); `linux-x86` can follow. A zip holds only its platform's VM, debugger and GUI library plus the shared compiler, library and examples, and a `platform:` line in VERSION.txt. The ARM zips have no GUI library yet (`gui library: not included`). Linux programs need glibc 2.35 or newer. Windows 32-bit and ARMv6 (Pi Zero and 1) are not built: build from the repository
        * `platform_info.platform_id()`, `processor()`, `bits()`, `machine()` and `vm_matches_machine()` (std.system): the VM says what it was compiled for ("windows-x64", "linux-x64", "linux-arm64", "linux-arm32", "linux-x86") and what the machine really is (no process started: uname(2), IsWow64Process2); new VM interrupts 0x7f and 0x80
        * `hone sharp` picks the zip of the platform of the running VM (not `uname -m`), downloads only that one, lists only releases that have a build for it, says `Sharp <v> has no build for <platform> (it has: ...)`, shows `this machine: arm64 (kernel), Sharp VM: linux-arm32` (and a note when the VM is smaller than the machine) in `hone sharp list`, and takes `--platform <id>` to install another platform's zip. versions.json is format 2 (`downloads` per platform)
        * `unix-install.sh` warns when its zip is for another platform than the machine
        * `test.py check`: the everyday test. The files git says changed since the last commit are mapped (tests/test_map.txt, one rule a line, the longest
          prefix wins) to suite groups and numbered tests; those run in fast mode with a smoke set of core groups, on the machine's own system (Windows VM on
          Windows, Linux VM in WSL / Linux). `--both`, `--linux`, `--windows`, `--all-groups` (every group, fast: the run before a push), `--plan` (say what
          would run), `--files a b` (as if these files changed), `check suite.library.net` (named groups), `--groups` (list the groups).
          It prints the changed files, the groups and why, the estimate, builds only what changed (compiler and Windows VM: a fingerprint of their
          sources in build/test/check_stamps.json), and ends with one line, `CHECK: PASS (N tests, M skipped as slow) in X min Y s`.
        * `test.py nightly`: everything the old `full` did (the suite four ways, kind checks, codegen, self-hosting, collector stress, the ARM JIT under qemu,
          the Windows half, the plugin, hone). `test.py full` is the same with a warning that it takes hours and what to use instead.
        * numbered test 23, the ARM smoke: the JIT, the language, maths and the native-area groups under qemu in fast mode (a few minutes); test 17, the whole suite
          under qemu, does not start when it fails, and its time limit is now 4 hours (`ARM_SECONDS=<n>`; it was 3600 s).
        * The number of tests and of compiles at once is decided from the FREE memory (steps/capacity.py: Windows GlobalMemoryStatusEx, Linux MemAvailable,
          in WSL the lesser of that and what Windows has free; about 600 MB a compile). The run prints it
          (`running 2 tests at once, 3 jobs inside each: 3.1 GB free`). `TEST_JOBS` and `TEST_GROUPS` are caps, never exceeded. On Windows they and
          `SHARP_TEST_FAST`, `SHARP_TEST_TIMES`, `WAYS`, `SUITE_SECONDS`, `ARM_SECONDS` are handed on into WSL (WSLENV).
        * `test.py suite ... -test-fast -test-times 60`: arguments that start with `-` go to the suite's program.
        * The suite's program is killed after `SUITE_SECONDS` (default 3600) instead of 600 s.
        * Unit tests of the map and of the memory plan: build-scripts/tests/test_test_map.py (`python -m unittest discover -s build-scripts/tests`).
        * doc/TESTING.md: the one page that says which command when, with the measured times.
        * The ARM zips (`linux-arm64`, `linux-arm32`) now carry the GUI library: it is built with the cross compilers against the SDL2 development files of the build machine (multiarch) and uses the machine's own SDL2 (`libSDL2-2.0.so.0`) at run time, as on x86-64; nothing of SDL2 is shipped. Without SDL2 for that CPU the zip is still made and says `gui library: not included`
        * New platform `linux-x86` (32-bit Linux, `sharp-<version>-linux-x86.zip`, optional: a release never waits for it): the VM and sdb are built with `g++ -m32` and run the interpreter only (no machine-code compiler), without a GUI library. `platform_id()` says `linux-x86`, `processor()` `x86`, `bits()` 32
        * Calling C (`extern`) works on 32-bit x86 Linux (cdecl: arguments on the stack, struct results through a pointer, float results in st0); handing a function to C (callbacks) does not there yet
        * Linux build scripts: `CXX` may hold a compiler with flags (`CXX='g++ -m32'`); 32-bit x86 builds use 64-bit file offsets (`-D_FILE_OFFSET_BITS=64`), so files on file systems with large inode numbers (WSL's /mnt/c) and files over 2 GB work

        * Every `test.py` run, whatever it ran (`check`, a group, a part, `nightly`), ends with its total time as the very last line: `took 7 min 32 s`
        * A release's archives: `.zip` for Windows, `.tar.gz` for every other platform (linux-x64, linux-arm64, linux-arm32, linux-x86); `hone sharp install`, `versions.json`, the site's download button and the install-from-source script read both
        * `releases/` has a folder for every version (`releases/0.7.0/sharp-0.7.0-linux-x64.zip`, ...): `release.py` makes it, and `versions.json`, the site and the chain read it
    # Not compatible with 0.6.10
        * The `native` setting of settings.json is one flat block (`sources`, `flags`, `libraries`, and blocks per system and
          processor). `toolchain` and `c_libraries` are gone, and so is the C++ compiler inside `native`: `"cxx"` is a setting
          of its own. A settings.json that still has the old forms gets the "unknown setting" warning and builds without them
        * On a class with `@json`, `from_json_value(value)` is now `from_json(value)` (the same name as the text form)
        * YAML is not part of the standard library any more: it is the package `github.com/androdevcd/yaml`
          (`hone install github.com/androdevcd/yaml`, then `import ( yaml )`)
        * `import std.data` no longer holds `yaml`; `std.data.json` readers are unchanged
        * Sharp is installed side by side: `%LOCALAPPDATA%\Sharp\versions\<version>` with starters in `bin`; the installers
          move an older flat install into `versions` and keep it
        * Programs compiled by 0.6.23 and later still run (tests/compatibility); the virtual machine is 4.1.0r19, a new
          minor version because of the native areas, the platform queries and the thread change

    runtime version: 4.1.0r19
    compiler version: 0.7.0
    debugger (sdb) version: 0.3.3

    Backwards compatibility support tested Version: 0.6.23
##### Version 0.6.10 (December 4, 2026)
    # The standard library
        * `hash_map`, `hash_table` and `dictionary` can hold plain numbers as values
          (`hash_map<string, _int64>`, `decimal`, `bool`), stored as they are. A map of texts to
          numbers counts about three times as fast as before, and every map lookup makes one
          object fewer
        * New on the maps: `update(key, start) { old -> new }` changes a key's value with one
          lookup: `counts.update(word, 0) { old -> old + 1 };`
        * Hashing has one name: `hash_code()`, which gives a plain number. Every class of the
          library gives the same numbers as before, so maps and sets list their entries in the
          same order
        * A new, empty `hash_map` takes almost no memory: its table is made when the first entry
          goes in. A program that keeps a map in every node of a tree, most of them never used,
          runs about a quarter faster and needs less memory. Looking a key up also makes fewer
          calls inside the map
        * A map or set can have plain numbers as keys: `hash_map<_int64, node>`,
          `hash_set<_int64>`, and the same for `hash_table`, `dictionary` and `linked_hash_map`. The
          number is stored as it is - no object is made for it - so a tree of maps keyed by digits
          runs about a fifth faster than with `hash_map<int, node>`
        * Whole numbers inside the library are whole numbers (`_int64`) instead of `decimal`:
          counters, positions, sizes, indexes and character codes in text building, readers and
          writers, binary data, collections, csv, json, hashing, big numbers, matrices and bits.
          Every result is the same as before (the same hashes, the same random sequences), only
          faster; `big_integer` keeps 9 digits in each part instead of 7
        * `long` is exact over its whole range when written in another base or read back
          (`to_hex_string()`, `to_string_radix()`, `parse_radix()`, `parse_or()`): past 2^53 they
          used to round, and the smallest and largest `long` were "too large"
        * `bit_set` keeps 64 bits in each word instead of 30
        * `string_builder.find("text")` compiles with a text literal (it used to say two versions
          of `find` fit equally well)
        * `std.reflect`: `functions()` of a class no longer lists the functions the optimizer
          adds with `-O` (`move$rare`, `scale$value`)
        * `std.testing`: two tests with the same name in one group are no longer both counted: the
          second one fails ("a second test called `<name>` in `<group>`: each test needs a name of
          its own") and does not run - names made as the program runs (in a loop) included
        * `realloc` is gone: an array keeps the length it was made with. `resized(array, length)`
          gives a NEW array of that length with the elements copied over (as many as fit; the rest
          0, 0.0 or null), and the old one is left as it was: `items = resized(items, 64);`. An
          array of a class comes back as `object[]` (`resized(items, 64) as T[]`). The library's
          lists, texts, string builders, regular expressions and guikit buffers grow this way
        * A `string` never changes once it is made. Every function that gives other text gives a
          NEW string and leaves the one it was called on as it was: `s += "x"` gives `s` a new
          string (another name for the old one keeps the old text), `s.with_char_at(0, 'X')` is
          the string with one character replaced. `to_string()` of a string is the string itself.
          Text built piece by piece belongs in a `string_builder`, which makes the string once, at
          the end. `read_line()` builds its line that way
        * `std.testing`: a test program started with `-only-failures` prints only the tests that
          fail, and the summary
        * `std.testing` runs the tests written as declarations (below, under The compiler): groups
          that are opened, run and closed by their file and line, and set-up that runs once for a
          group (`before_all`, `after_all`)
        * `std.testing`: a word used where it does not work says so in the words of the
          declarations: "`mock<...>()` only works inside a `tests "..." { }` group", "`provide<...>()
          { ... }` only works inside a `test "..." { }`", and a group's name that is not one word is
          answered with `tests "a_view_model"`
        * The documentation of `std.testing`, `std.guikit.testing`, the mocks and the stand-ins shows
          tests written as declarations (`tests "x" { test "y" { } }`, built with `-tests`), and a
          UI test that is watched is told to call `watch_ui_tests()` in a group's `before_all`
        * `std.testing`: `test_run.at_end_of_test { ... }` runs a step when the running test ends,
          passed, failed or skipped - after its `after_each`, before its result is said, the last
          one given first; a step that fails fails the test. `test_run.test_name()` and
          `test_run.failure_so_far()` tell it which test it is and what went wrong
        * `std.guikit.testing`: the screen `set_content` puts up belongs to the test: when the test
          ends, passed or failed, the screen is closed and every timer stopped, and a watched
          test's window is titled with the test's name

    # The language
        * A list, or any generic class, of a type that may be null (`list<part?>`) now compiles
        * Generic code can ask what its type parameter is: `if(t is _int64) { ... } else { ... }` is
          decided when the program is compiled, and each use of the class or function keeps only the
          part its type takes - so a part may do what only that type can (`item * 2` for a number,
          `item.sound()` for an animal) and costs no test when the program runs. It works with `&&`,
          `||`, `!`, `else if` and in `when`, and `t is _int64` is also a plain true or false. When a
          condition also depends on the running program (`if(ready() && t is _int64)`), it still runs;
          a part that then has to be kept for a type it does not compile for is an error that says why
        * `a += b` on an object whose class has no `operator+=` for `b`, but an `operator+`, is
          `a = a + b` (as in Kotlin) - how a string, which never changes, is added to
        * `text.data` is the string itself, read as the `_int8[]` of its characters: nothing is
          copied. Writing a character through it (`name.data[0] = 'B'`) is the error E0728: a
          string never changes, and the same text may be held in many places
        * A constructor of `string` returns the string it makes (`string(str: _int8[]?) { return
          ...; }`): a string is made by the VM in one go, so there is no `self` to fill in.
          `new string(x)` is written as before

    # The compiler
        * With `-O`, a number made with `:=` (`total := 0`, `sum := 0.5`) and changed in a loop
          (`total += x`) is a plain number in the compiled code, not an object: about four times as
          fast in such a loop. A value that nothing reads is no longer computed even where it shares
          a place with one that is read, and a counting loop that does nothing - and provably ends -
          is not run at all
        * Fixed (in 0.5.14 and 0.6.0, with `-O`): a store into an array of objects after a loop
          over it - after a search loop that found nothing, after the index moved on one branch, in
          an inner loop that moves the index - could write past the end of the array without an
          exception. It raises `out_of_bounds_exception` again, as without `-O`
        * With `-O`, a function whose loop or `throw` is only on a rare path - a list that grows
          when it is full, a tape that grows when the position passes its end, a check that throws
          on a bad argument - is split: the common path is copied into each caller like a small
          function, and only the rare path is still a call. A call that takes the common path costs
          nothing; one that takes the rare path costs the one call it always did. The Brainfuck
          benchmark runs mandel.b in 21.5 s instead of 52.5 s. `-nfunction-splitting` turns it off
        * Tests can be written as declarations - `tests "basket" { }`, `test "a new basket is
          empty" { }`, and `before_each { }` / `after_each` / `before_all` / `after_all` in a group -
          in any file, with no `main`. `sharpc -P app -tests` (or
          `sharpc -tests a.sharp b.sharp -o t` for files without a project) runs every one of them
          in a fixed order: the files by their paths, a group's own block, then the groups of other
          files that name it as their parent (`tests "ui.login"`), with the parent's set-up around
          them. Any other build leaves them out, so a program file may hold its tests beside its
          `main`. The compiler says at once when a declaration stands where it cannot (in a
          function, in an `if`, a test in a test), when a group's name is not one word, when a
          test's name is empty or has a space at an end, when a name is given twice - in one group,
          or for two groups anywhere in the build - when a parent group is declared nowhere, and
          when a `;` follows the `}`. Tests in a project's `src/` run with a warning that they
          belong in `tests/`; a `main` in the tests folder is not called, with a warning. A program
          built without `-tests` that has only tests and no `main` - or whose tests are all in its
          tests folder - is told to build them with `-tests`. The editor's check
          (`-ide`) reads them too, with the tests folder. `test`, `tests` and the set-up words are
          not reserved: functions and variables with those names keep working. sdb, the debugger,
          opens a tests build at the start of the tests. A library's tests are never built into a
          program's tests, the mocks they ask for included. With `-test-only`, a group in another file that names a parent runs its own
          lines after the parent's `before_all` also when something else was named, so they can read
          what it set up; the last line of a run whose `-test-only` name fit nothing says so apart
          from the count of failed tests
        * A coverage report (`-coverage`) leaves out every line of test code - the tests, and the
          helpers of a test file - also in a file that holds the program and its tests together,
          where only the program's lines are counted, and in such a file that only other such files
          use
        * A coverage report counts a file that imports std.testing and holds a `main` as the
          program's, with or without tests beside the `main`
        * `sharpc --new-project` makes its first test as a declaration, `tests "hello_world" { }`
          in `tests/main_tests.sharp`, with no `main`; `sharpc --h` says that `-tests` builds the
          declared tests of a project or of the files named
        * A text literal used as a `string` IS that string: no array is copied into a new one
          (it was three objects for every literal). With `-O` a literal that is only read is the
          one shared string of its text, as before; the pass that appended in place to the
          temporaries of `a + b + c` is gone with the strings that could grow

    # The virtual machine
        * Programs are written in file version 7: each function says whether it is test code, which
          a coverage report leaves out. The VM reads version 7 only
        * The compiled machine code keeps a function's busiest local numbers in the processor's
          registers and writes them to memory only when something else may look at them (a call, an
          exception, the thread being switched). Programs run about 13% faster on average, number
          loops up to a third faster
        * The compiled machine code remembers, within a run of instructions with no call or jump
          into it, which object, field array and checked array element it already has in a
          register, and does not load or check them again: `a[i] = a[i] + 1` checks `a` and `i`
          once. The Brainfuck benchmark (bench.b) runs about 15% faster, nbody about 24%.
          `SHARP_X64_REG_TRACK=0` turns it off; `SHARP_X64_REG_TRACK=check` checks every remembered
          value against memory as it is used
        * A stack trace names a function the optimizer made from one of the program's own (the
          rare path of a split function, the twins of native returns) by the program's name for it:
          `tape.move()`, not `tape.move$rare()`. Its file and lines were already the function's
        * Inside the VM, C++ reads and writes objects only through named functions of the object
          (`length()`, `object_field(i)`, `whole_at(i)`, `element<T>(i)`, `text()`, `is_old()` ...),
          so that the coming smaller object layout changes in one place. They cost nothing - a test
          reads their machine code back and finds only the loads and stores a field read by hand
          has. A VM built with `-DSHARP_CHECKED` (the kind-check VM includes it) checks each of them:
          the kind of object, the index, and that a number slot is not read as a reference. Programs
          behave as before
        * A new heap. Every object is one block of a 64 KB page that holds blocks of one size (39
          sizes, 16 bytes to 8 KB; a larger object gets a region of its own), its data right behind
          its header - a large array no longer has a separate block for its elements. The header is
          half as big, 16 bytes instead of 32, and holds no pointer to the data: the fields or
          elements always start right after it, so compiled code and the VM reach a field or an
          element with one memory read instead of two. An object of two fields takes 32 bytes, an
          empty one 16 (48 and 32 before). Each thread allocates from
          its own pages without a lock, a few KB of a page at a time; the collector marks what it
          reaches in a bitmap of the page and frees page by page from the bitmaps, without reading a
          dead object; empty pages are reused by any size, and those beyond 16 MB of written memory
          are given back to the system after the collection, while the program runs on - not
          inside the pause. A large object of up to about 63 KB (a list's array of a few thousand
          elements) takes an empty page, so growing lists and texts reuse memory with no call to
          the system; larger ones get a region of their own, kept (up to 64 MB of them) for the
          next one when they die. A thread that ends gives its pages to the others
        * A string is ONE object: its 16-byte header and its UTF-8 bytes right behind it. "hi" takes
          one 24-byte block (it was a string object, an array for its characters and their two
          headers: 72 bytes, 108 before the new heap). Every reader of an `_int8[]` - the array
          instructions, `sizeof`, every native function that takes text - reads a string as one,
          so nothing is copied to read it. A string keeps the hash of its text in its header once
          worked out: a map of texts asks for it on every call. Joining two strings, adding a
          number to one, a substring and the end of a `string_builder` make the new string with
          one copy of each part
        * `std.export` writes a string as text (format 3): smaller, and read back as one object
        * `std.system gc`: memory in use counts the blocks handed to the threads that allocate - a
          few KB at a time - so it is the memory really taken (it used to count an object's own
          bytes, not the block it was in). `SHARP_GC=log` lines say how many pages, empty pages and
          large objects there are
        * An array longer than 4294967295 elements (`new _int8[5000000000]`, `resized(a, ...)`) is
          refused with `invalid_operation_exception` instead of being made with a wrong length; on
          a 32-bit machine one of 4 GB or more (`new _int32[1073741825]`) is an
          `out_of_memory_exception` the program can catch - it used to be made a few bytes long, and
          writing to it overwrote the objects next to it. Two texts too long to join are refused
          the same way, and `resized` refuses anything that is not an array
        * A page whose memory went back to the system is taken as empty of old bytes only where
          the system promises that (Linux, Windows) and the call succeeded; anywhere else it is
          cleared before an object is made in it
        * A program with threads could, rarely, crash after its last line had run ("corrupted
          double-linked list" or a double free): a thread still ending while the process exited
          handed its last notes to the collector after the collector's lists were already gone

    # Tools
        * The language's own test suite (tests/suite, about 11,400 tests) is written as test
          declarations and built as a tests build: each folder's `entry.sharp` declares the folder's
          group, and a file's group names it as its parent, so a new file needs no list to be added
          to. The tests that need a process of their own (tests/suite/isolated) are programs of
          their own, built beside the suite with the same compiler and options - a file whose tests
          start a child is built twice, as those tests and as the child. `bash test.sh suite` builds
          it the way every other test script does
        * The examples (examples/testing, examples/gui/ui_tests), sdb's own tests, GETTING_STARTED,
          the README, the GUI guide and the site show and use tests written as declarations, built
          with `-tests`. `examples/testing/mock_checks` is also built as a program: its `main`
          checks that the mock words are refused outside a group. sdb's tests stop at a breakpoint
          on a program line and on a test line of a file that holds both, and at a loose test by
          the name of its function (`break test@till_mixed@24`)
        * The editor's files (`-ide`) list every group and test written as a declaration by its
          full name, with its file and place (`tests` in declarations.json)
        * Building Sharp from its sources no longer depends on a compiler that exists on one
          machine only. `build-scripts/seed.txt` pins the published compiler that builds the
          sources - a release, or a snapshot - with the checksum of its zip; a machine without a
          compiler builds its first one up from that, and a new test (20) proves on every test run
          that the pinned compiler still builds the sources, in three generations of which the
          last two are the same bytes
        * Snapshots: `bash build-scripts/build.sh snapshot <version>` keeps the state between two
          releases as `snapshots/sharp-snapshot-<version>.zip` - the VM for Linux and Windows, the
          compiler, the library and the installers, in about a minute - and moves the pin to it.
          It refuses when the pinned compiler cannot build the sources, and never replaces a zip.
          `build.sh toolchains` unpacks every release and snapshot on the machine into
          `build/toolchains/`, ready to run. Snapshots are unsupported (snapshots/README.md)
        * Backwards compatibility is tested from this release on: 46 programs as they were written
          for 0.6.10 (tests/compatibility/0.6.10) must compile with every later compiler and
          library and print the same (test 21). Source programs only: a program compiled by an
          older release is compiled again
        * A release moves the pin to itself (`release.sh`), so the sources of a release are always
          built by that release

    # CLion plugin (0.5.15)
        * Tests written as declarations: `tests "group" { }`, `test "name" { }` and the set-up words
          (`before_each { }` ...) are coloured as words of the language; a green arrow stands beside
          every group and test of any file of the program that declares them, and on the module's
          name for all the tests of the file. A group runs by its full name (`ui.login`); a file's
          loose tests by the file's name. A plain folder (no settings.json) runs its tests too
        * Help with group names: typing `tests "ui.` lists every group of the program whose name
          starts so, each with its file - a group to put the new one inside (`ui.` is written),
          and the names inside groups struck out as taken; a name that is already taken, or a parent that is declared
          nowhere, is marked as it is typed (Alt+Enter: go to the other one, change to the closest
          name, or create `tests "ui" { }` in a new file of the tests folder); Ctrl+click on `ui` in
          `"ui.login"` goes to the group `ui`; a group has an arrow to its groups in other files
        * The Structure view lists a file's groups and tests by their full names, and Go to Symbol
          finds every group and test of the program
        * Completion offers `tests` and `test` where a declaration may stand (in any file, no import
          needed), and the set-up words inside a group; new test files and a new project's first
          test are written as declarations, a new test file's group named after what it tests
          (`basket_tests.sharp`: `tests "basket"`)
        * Override completion, as in Android Studio: in a class body, the first letters of a
          function the class can override list it (`override def now_ms() : _int64 {...}`, the
          interface or class that declares it on the right) - what it owes first (no body in an
          interface or in a class above it), then what it may write again; choosing one writes the
          whole member with an empty body and the caret inside. Works after `def ` and `override `
          too, keeping what is typed; what the class already writes is not offered. Where a member
          starts, such a function is listed once, as the override (not also as a function to call)
        * New > Sharp File > UI Test writes a `test "..." { }` that calls `set_content`

    # Not compatible with 0.6.0
        * A class used as a map key or set element writes `override def hash_code() : _int64`.
          `override def hash() : int` and calls of `.hash()` no longer compile; the compiler's
          message says what to write instead
        * A map that stores null says so in its type: `hash_map<string, part?>`. `put(key, null)`
          on a `hash_map<string, part>` no longer compiles. Such a map now lists its null values
          in `values()` and `entries()`
        * Library functions that give a size, a count, a position, an index or a character code
          give `_int64` instead of `decimal`, and those that take one take `_int64`: `size()` of
          every collection, `index_of`, `char_array.length()`, `csv_row.at`, `json_value.at`,
          `matrix.rows`, `byte_buffer` and the binary readers' whole numbers,
          `text_reader.read_char()` and `text_writer.write_char()` (a class of your own that
          implements them changes the same way), `version.major`, `uuid.to_bytes()`,
          `seeded_random.next_int()`, `permutation()` and more. An enum value's `ordinal` is an
          `_int64`. Code that stores such a result in a `decimal` still compiles; an array result
          (`permutation()`, `to_bytes()`) is now an `_int64[]`. A fraction passed where a whole
          number is taken is cut off instead of throwing (`json_value.at(1.5)` reads item 1)
        * `collection_functions.ordered_by_number` / `ordered_by_text` take `backwards: bool`
        * `int.max_value` and the other whole-number limits are whole numbers, so
          `int.max_value / 2` is 1073741823 (it was 1073741823.5)
        * The call form of tests (`tests(...)`, `test(...)`, `before_each(...)`, `after_each(...)`,
          `finish_tests()`, `show_only_failures()`) and `sharpc -testdir` are removed
        * `ui_test(...)` is removed: a UI test is a `test "..." { }` that calls `set_content`
        * `string.append(...)`, `string.replace(position, character)` and `operator=` of string
          are removed: a string never changes. `s.append(x);` is `s += x;` - which no longer
          changes the string that other names for it hold - or a `string_builder`;
          `s.replace(i, c)` is `s = s.with_char_at(i, c)`. `s += x` copies all of `s` each time, so
          a loop that builds a long text with `+=` slows down with the square of its length (20,000
          characters one at a time: about 40 ms instead of 1.4); such a loop belongs in a
          `string_builder`
        * `-nstring-concatenation` is no longer an optimization name
        * `std.export` reads format 3 only: bytes written by 0.6.0 are refused - serialize again
        * The compiler of 0.6.0 cannot build these sources (they use the new strings): building
          from the sources starts from this release

    runtime version: 4.0.22r19
    compiler version: 0.6.10
    debugger (sdb) version: 0.3.3

    Backwards compatibility support tested Version: (n/a - tested from this release on: tests/compatibility)

##### Version 0.6.0 (December 2, 2026)
    # The language
        * A number can now be a value that may be null: `count : _int64? = null;`. The same for
          `decimal?`, `bool?` and the other number types. Use it like any value that may be
          null: `found ?: 0`, `found!!`, `found == null`, `found == 3`
        * So lists of plain numbers work: `list<_int64>`, `list<decimal>`, `list<bool>`.
          `first_or_null()`, `find { }` and the like give a number that may be null. Not there
          yet: a list of numbers that may be null (`list<_int64?>`)
        * `with(count) as n { ... } else { ... }` works on a number that may be null; `n` is
          the plain number inside the block
        * A plain number and a number that may be null are two types. A function that overrides
          another cannot swap one for the other as its result (E0343)
        * A number that may be null is not an object: it cannot be cast or tested with `is`
          (E0726)
        * A function can say `: self` as its result: it returns the object it was called on.
          Settings then chain in any order, also through the classes below:
              class thing { def at(x: decimal) : self { ...; return self; } }
              class flock base thing { def spread(by: decimal) : self { ...; return self; } }
              new flock().at(3).spread(9);
          Such a function may only return `self` (E0428)
        * `private` and `protected` now hold for functions, constructors and setters, as they
          always did for fields. Using one from outside is an error; it was only a warning
          (E0700)
        * A class cannot run a `private` constructor of the class it is based on (E0700)
        * A private setter is now also checked for `+=`, `-=`, `++` and `--`
        * `const` now holds: giving a `const` variable, field or global a new value is an
          error; it was only a warning. The object it holds can still change: `p.x = 4;` is
          fine, `p = other;` is not (E0714)
        * A `const` field without a value is still given one in a constructor or `init` - but
          only the object's own field, not another object's
        * A field whose type cannot be null (a class, an interface, an enum, an array, a
          function type) must be given a value for certain: where it is declared, in an
          `init { }` block, or on every path through every constructor. The error names the
          field and the constructor that leaves it out. It was a warning that only `-wextra`
          showed (E0727)
        * Not checked that way: `t?`, plain numbers, `string`, `object`, properties, `inject`
          fields (fields a component fills in), and a field marked `excuse` - the way to say
          "this is set later"
        * `x!!` on null now throws nullptr_exception right there, on its line. Before, nothing
          was tested and the program went on until a field of the null was read. The test
          costs about 0.2 ns. An array is not tested
        * `x as shape?` now gives null when `x` is null; it threw. `x as shape` still throws
        * An `inject` field or variable can no longer be assigned: its value is the
          component's. The assignment used to compile and quietly win (E0715)
        * A value that may be null cannot go into a new array whose items cannot be null:
          `{ sure, maybe }` is an error; it was a warning. Write `maybe!!` when it is
          certainly there (E0721)
        * A function handed over as a value must fit the function type that is wanted, results
          too. Before, only the parameters were compared, and a function returning a number
          where a string was wanted crashed the program (E0810)
        * What fits: a result of the same class, of a class below it, `t` where `t?` is
          wanted - or any result when none is wanted. A parameter may take `t?` where it is
          handed a `t`, never the other way round
        * A function with a result can be handed where one without a result is wanted, as
          often as you like. A loop of such calls used to end in stack_overflow_exception
        * You cannot make an object of a class that still has a function without a body; it
          was a warning, and the program stopped when the function was called (E0519)
        * `18446744073709551615` is now a correct `_uint64`; it was stored as
          9223372036854775807. `-9223372036854775808` is the smallest `_int64`, without a
          warning
        * A whole number written in digits that is too large for its type is an error; it was
          a warning (E0425)
        * Comparing two function values (`f == g`, `f != g`) gives a `bool`; it gave an `_int8`

    # The compiler
        * You name the standard library to build with: `-stdlib <folder>` on the command line,
          or `"standard_library"` in settings.json. Without either, the installed one is used
        * `-L` and `"extern_lib"` only add libraries. Two standard libraries are one clear error
        * A program starts at the `main` in its own files. The `main` of a library is an
          ordinary function, so a project can pull in another program to test it
        * A program with no `main` of its own, built with a library that has one, is an error;
          it used to start at the library's (E0931)
        * Small programs build in about a third of the time: the compiler now reads only the
          parts of the standard library the program uses. The program that comes out is the
          same. `-nolazylib` checks all of the library, as before
        * `-args "<text>"` gives the program its command line when the compiler runs it:
              sharpc -P shop -run -args "orders.json 100000"
        * One run on a command line: `-run`, `-coverage` and `-profile` (see Tools) cannot be
          combined. `-watch` goes with `-run` only
        * An option that builds no program (`-c`, `-lexstats`, `-parsestats`, `-parsetree`)
          cannot be combined with one that runs it. `-args` needs an option that runs the
          program
        * The warning about a member named like a class of its module is no longer given when
          the member is reached through an object (`a_file.path`), where no class can be
          meant (W1001)
        * Clearer errors: a type that two modules both have is shown with its module
          (`std.time#clock`, `common#clock`); `provide<clock> { ... }` without its `()` is one
          error that says so, not several
        * A mistake in a component definition in another file no longer ends in an internal
          error where the component is used
        * For editors (`-ide`): an error carries its repair when the compiler is certain of it
          (a misspelt name, a missing `;` or `()`), and the editor's unsaved text can be
          checked in place of the file on disk

    # The virtual machine
        * An exception's list of calls is clean. Each call is
          `Source "<file>", line <n>, in <function>()`. The list ends at the line that threw,
          and the last line is `illegal_state_exception: the till is closed`
        * A cast that fails for an array or a number names the class that was asked for:
          `invalid cast from: _int64[] to: main#till`
        * Windows: file names, arguments and the environment are UTF-8. A file with a letter
          outside ASCII in its name used to get a wrong name on the disk. Needs Windows 10
          version 1903 or later
        * Windows: an argument with `*` or `?` reaches the program as it was written. It used
          to be replaced by the names of the files that fit
        * Fixed: "out of memory" with almost nothing in use. A program that grew lists for
          long enough ended in `out_of_memory_exception`
        * Fixed: with the machine-code compiler (JIT), a value read right after a delay in a
          coroutine could be read too early
        * Fixed: a list made with `new` and never added to could say it held millions of items
        * Coroutines that wait for each other are several times faster: two coroutines handing
          a number back and forth 36 times, starting 100,000 coroutines 4 times
        * `lock(x) { }` takes the same short time however many objects are locked; it grew
          slower with every object that had ever been locked
        * A program no longer runs slower after a full garbage collection (it could, up to
          4.6 times)
        * Reading and writing a whole file is faster: writing 2 MB took 27 ms and takes 0.4
        * Faster text: comparing, searching, hashing, upper and lower case. Looking for a word
          in 1,000 characters took 1,700 ns and takes 50
        * Putting a number behind a text (`"key" + i`) and `io_strings.parse_int` are about
          twice as fast
        * Calls of C functions that hand over no text and no struct are faster
        * A program built by this compiler does not run on an older VM. This VM still runs
          programs built by 0.5.14

    # The standard library
        * New atomics, without locks: `atomic_int`, `atomic_decimal`, `atomic_bool` and
          `atomic_ref<t>` (std.io). They have `read`, `write`, `exchange`, `compare_and_set`,
          `update { }`; the numbers also `add`, `subtract`, `increment`, `decrement` and the
          operators `++ -- += -=`
        * Removed: `atomic<t>` and `atomic_counter` (use `atomic_int` and the others), and
          `atomic_ref.value` (use `read` and `write`)
        * `list` doubles its room when it is full, so long lists fill much faster
        * `new list<T>(0)` and a list made from an empty array can now be added to; it threw
          nullptr_exception. A negative size is an illegal_argument_exception
        * `file.append_text` and `append_line` write at the end of the file; they used to
          read and write back all of it
        * `file_stream.read_line` is about five times faster, and a line with a 0 byte in it
          is no longer cut short
        * A file stream opened for reading and writing ("r+", "w+", "a+") can do both in
          turns, with no flush or seek in between
        * Many text functions are faster (`slice`, `trim`, `split`, `starts_with`, `compare`
          ...)
        * `realloc` and `copy` take a `bool[]`
        * An exception nobody caught in a coroutine is printed like one of a thread: a heading,
          the calls, then `its_class: what it said`. It is printed in one piece and is no
          longer lost when the program ends
        * A fiber started without arguments hands its function an empty array; it was null
        * `subprocess.run(program, arguments, vm_options)`: options for the `sharp` that runs
          the program, such as `{ "-mem", "64mb" }`
        * subprocess, Windows: arguments with quotes or back slashes, and empty ones, arrive
          exactly as given
        * `nano_time()` and `instant.now()` are exact; they were rounded to 256 ns
        * `date_time.of_epoch_milli(n)`: a date and time from milliseconds since 1970
        * `data_size` (std.util): an amount of data in steps of 1024, from bytes to yottabytes.
          `data_size.of_gigabytes(2).megabytes()` is 2048; `data_size.parse("512 MB")`;
          `to_string()` gives "1.5 GB"
        * Removed: `fake_http`. `test_network()` takes its place (see Testing)
        * New examples: `examples/http_github.sharp`, `examples/testing/network`,
          `examples/testing/subject`

    # GUI (std.guikit)
        * `lazy_row { }`: the lazy list sideways, with the same `item { }` and `items(n) { }`
        * `scroll_state()`: a handle on a lazy list's position. Write `lazy_column(where) { }`,
          then `where.scroll_to(n)` or `where.animate_scroll_to(n)`
        * `new theme()` is the dark theme; its colours were null until `dark()` or `light()`
          set them
        * 3D scenes (std.guikit.three): every setting (`at`, `turn`, `color`, `glow` ...)
          chains in any order on every kind of thing - `terrain`, `plant` and `endless` too

    # Testing (std.testing)
        * A group's name is one word. A group inside a group is named with dots:
          `-test-only shop.basket` runs that group and every group inside it
        * `-test-only` also takes the end of a group's name: `system_clock` runs the group
          `unit.common.system_clock`. If several groups fit, the run fails and lists them
        * A `-test-only` name that fits nothing is a failure. The summary says when only a
          part of the tests was run
        * `expect(condition)` checks a yes or no: `expect(a == b);`. With words of your own:
          `expect(a == b, "the same object");`
        * When `expect(a == b)` fails it shows both sides: "expected left == right / left: 2 /
          right: 3". Also for `!=`, `<`, `<=`, `>`, `>=`
        * `expect_true` and `expect_false` take a `bool` and nothing else: write
          `expect_true(count != 0)`
        * `expect_throws` no longer passes on the wrong kind of exception
        * In a console, `ok` is green, `FAIL` red and `skip` yellow
        * An exception a test did not expect is shown in full: the calls, starting at the
          test's own lines, then `its_class: what it said`. It used to be the message alone,
          often an empty line
        * `note("the total", total)`: a test says what it is doing. The notes are shown under
          the test's line
        * A test can take over the system, with no change to the program's code:
            - `test_time()`: the time stands still until the test moves it (`set_millis`,
              `advance_seconds` ...)
            - `test_random()`: a fixed sequence, or the numbers the test names
            - `test_environment()`: only the variables the test sets
            - `test_programs()`: commands answer without being started -
              `programs.command("git status").prints("...").exits(0)`
            - `test_files()`: every file lives in memory. The test can look at them
              (`files.text(path)`), fill them (`put`) and make writing or reading fail
              (`fail_writes()`, `fail_reads()`, `stop_failing()`)
            - `test_signals()`: the test presses Ctrl+C - `keys.interrupt()`
            - `test_network()`: the test plays the server; nothing leaves the program
        * `test_network()` for HTTP: `hub := net.server("https://api.github.com");`, then
          `hub.GET("/users/{name}") { ... }` says what comes back (`it.respond.json(...)`,
          `status`, `timeout()` ...). `net.requests()` says what the program asked
        * `test_network()` for sockets: `net.tcp(host, port)`, `net.udp(host, port)` and
          `hub.socket("/room/{id}")` are pretend servers for TCP and TLS, UDP and web sockets
        * A request, connection or command the test said nothing about fails the test
        * `replaceable<t>() { ... }` marks a definition of a component that a test can
          replace. It now works inside `single` (one shared object) as well as `factory` (a
          new object each time): `single { replaceable<t>() { ... } }`. `replaceable_single`
          is gone
        * Every `replaceable<t>()` definition is asked by its own type:
          `replaceable<reader>()` and `replaceable<writer>()` that each make a `disk` are two
          disks; they were one
        * `subject<t>(...)` makes the class under test with a mock (a stand-in the test
          controls) in every field it injects:
          `desk := subject<checkout>("EUR");  given { desk.gateway.charge(30); }.returns(true);`
          No interfaces, `mock<...>()` calls or `provide` are written for it
        * `mocked<t>(subject)` reaches a mocked field the test cannot name, such as a private
          one; `mocked<t>(subject, "field")` when there are two of that type
        * `subject<t>()` leaves plain values alone: text, numbers, lists, maps, enums, arrays
          and function values keep their definition
        * `mock<t>()` works for an ordinary class, not only an interface. The object is made
          without the class's constructor, and none of its functions' bodies run
        * Not mocked in a class: `static` functions, operators and properties. A function with
          type parameters of its own is refused (E0717)
        * `mock<t>()` works for types with type parameters (`mock<store<order>>()`) and with
          a module (`mock<shop#gateway>()`)
        * When two modules each have a `gateway`, `mock<gateway>()` means the one the file
          sees; it was the first one found anywhere in the program
        * Mocks keep whole numbers whole, however large: two ids that differ by one are two
          ids. True and false are answered and shown as such
        * `any_number()` works for a parameter of every number type; it never matched `_int8`,
          `_int16` or `_uint8`
        * A wrong kind of answer (`returns("yes")` for a bool) fails in words, not with a
          failed cast
        * Mocks and subjects can be used from several threads

    # Tools
        * Code coverage: `sharpc -P shop -tests -coverage` builds the tests, runs them, and
          says which lines of the program's own files ran:
              coverage: 56.2% of lines (9 of 16) in 1 file
                  src/till.sharp   56.2%   9 of 16    not run: 19, 27, 30, 36-43
        * Counted: the program's files and the folders it adds with `-L` or "extern_lib". Not
          counted: the standard library and the tests
        * `-coverage-min 80%`: the run ends with exit code 1 under that percentage
        * The coverage report (`-coverage-out <folder>`): `lcov.info`, `cobertura.xml`, and
          pages with every file's source in green and red. Not there yet: branches, and which
          test ran a line
        * A profiler: `sharpc -P shop -profile` builds the program, runs it, and says which
          functions and lines took the time:
                own time           with calls     waiting         calls     instructions   function
               649.18 us  19.7%     649.18 us        0 ns           300          100,800   bakery#knead
        * For every function that ran, the library's too: its calls, its own time, its time
          with what it calls, the time it waited, and an exact count of instructions
        * The profile report (`-profile-out <dir>`): a page with the functions to sort and
          search, the call tree, a flame graph and the busiest lines; `callgrind.out` and
          `stacks.folded` for other tools
        * Coverage and the profile run on sdb, the debugger, so they are slower than a plain
          run. The plain `sharp` is no slower for them
        * The installed `sharpc`: an option left without its value at the end of the line
          (`-o`, `-test-only`) now says so
        * Windows `sharpc`: an empty argument (`""`) and an argument with a quote inside work
        * `build.sh install`: puts the branch on this machine as `<version>-dev`.
          `build.sh install library`: only the standard library, in seconds
        * `build.sh` builds the compiler on a machine with 1 GB of memory
        * The test suite is one program of groups: `bash test.sh suite [group]`
        * `benchmark/sweep`: twenty small benchmarks against JavaScript

    # CLion plugin
        * Errors as you type: the editor's text is checked 0.4 seconds after the last key
          press, without saving
        * "Recompile Sharp Program", a button in the main toolbar: starts the compiler over
          when the errors in the editor no longer follow the code
        * "Sharp Problems", a panel that lists every error and warning of the whole program; a
          double click opens the place
        * A green arrow beside a program's `def main`: Run or Debug builds and runs it
        * Coverage: "Run with Sharp Coverage" on a test file. A panel lists the files with
          their percentages, and a green or red bar stands beside every line with code
        * Each call an exception lists in the run console is a link to its line
        * Find Usages (Alt+F7), and marks on every use of the name under the caret
        * Rename (Shift+F6) changes a name in every file it is used in
        * Arrows in the gutter from an interface to the classes that implement it, from a
          function to the ones that override it, and back
        * Arrows from `get<t>()` / `inject` to the component definition that answers, and from
          a definition to every place that asks for it
        * Alt+Enter offers the compiler's repair on an error ("Change to `length`", "Add
          `;`"), and "Import module ..." on a name the file cannot see
        * "Implement members" writes the functions a class owes its interfaces and base class
        * Inlay hints: the type of a `:=` variable, and parameter names in front of bare
          values
        * The hint with a call's parameters opens by itself when `(` or `,` is typed
        * Completion after a `: self` function offers the members of the object it was called
          on
        * Reformat Code (Ctrl+Alt+L) formats a Sharp file; Enter puts the new line where the
          formatter would
        * New > Sharp File: a file with its module line, a class, or a first test
        * `subject<t>()`, `mock<t>()` and `mocked` are coloured as the built-in words they are
        * Fixed: a check that was cancelled before it started stopped all later checks until
          the project was reopened

    # Not compatible with 0.5.14
        * A program built by this compiler does not run on an older VM
        * A standard library is no longer taken from `-L` / `"extern_lib"`: name it with
          `-stdlib` / `"standard_library"`
        * `-c` together with `-run` is an error
        * CAN REFUSE CODE THAT COMPILED - each of these was a warning, or nothing, in 0.5.14:
            - using a `private` or `protected` function, constructor or setter from outside
              (E0700)
            - giving a `const` a new value (E0714)
            - a field that cannot be null and is not given a value for certain (E0727)
            - assigning an `inject` field or variable (E0715)
            - a value that may be null in a new array whose items cannot be null (E0721)
            - handing over a function whose result or parameters do not fit the function type
              (E0810)
            - making an object of a class with a function without a body (E0519)
            - a whole number in digits too large for its type (E0425)
            - a program whose only `main` is a library's (E0931)
        * `x!!` on null throws at the `!!`; before, the program went on
        * `expect(a == b);` by itself checked nothing in 0.5.14; it is a check now
        * `expect(a == b).should_be(1)` no longer compiles: write `expect(a == b);`, and
          `expect_false(a == b);` for `.should_be(0)`
        * `expect_true` / `expect_false` of a number no longer compile: write
          `expect_true(n != 0)`
        * A test group named with spaces or other signs is refused: write
          `tests("shopping_basket")`
        * A `-test-only` name that fits no group fails the run
        * `replaceable_single` is gone: write `single { replaceable<t>() { ... } }`
        * Two `replaceable` definitions of different types that make the same class give two
          objects; they gave one
        * `fake_http` is gone: write `test_network()`
        * `atomic<t>`, `atomic_counter` and `atomic_ref.value` are gone: write `atomic_int`,
          `atomic_decimal`, `atomic_bool`, `atomic_ref<t>` with `read` and `write`
        * `scroll { }` and `scroll_row { }` are gone: write `lazy_column { }` and `lazy_row { }`
        * A list made with a negative size throws illegal_argument_exception
        * The text of an exception's list of calls changed (see The virtual machine)
        * Windows: an argument with `*` or `?` is no longer replaced by the files that fit

    runtime version: 4.0.21r19
    compiler version: 0.6.0
    debugger (sdb) version: 0.3.3

    Backwards compatibility support tested Version: (n/a)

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