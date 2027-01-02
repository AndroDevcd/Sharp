# The optimizing tier

A second machine-code compiler above the one the VM has. This is the design; nothing here is built until the
stage that names it. Decided with the owner: the tier itself, inlining from what the program was seen doing,
real machine calls, and objects that never leave a function - in that order.

## Why a second compiler

The compiler the VM has (tier 1 from here on) writes machine code one bytecode instruction at a time. Values
live in the fiber's stack in memory, a call builds a VM frame, and a virtual call searches a small cache.
What it produces is correct and quick to make, and it cannot get much faster: every remaining gain needs the
whole function to be seen at once.

The optimizing tier (tier 2) sees a hot function as a graph of values, keeps those values in processor
registers for as long as they live, and only writes the VM's own picture of the function - the frame, the
registers, the position in the bytecode - where something else is about to look at it.

Tier 1 stays exactly as it is. It is the quick first compiler, and it is where tier 2 goes when it gives up.

## The three rules everything follows from

They are the VM's, not this design's. Tier 2 is shaped by them.

1. **The collector reads VM memory only.** It scans each fiber's stack slots up to `sp` and a few fields of
   the fiber. It never looks at the machine stack or at processor registers. Objects never move.
   So: a reference may sit in a register for as long as the object is kept alive from VM memory, and at every
   place a collection can happen, each live reference must also be in a stack slot of the frame.
2. **A fiber that is switched out loses its machine frames.** It continues later from the VM frame, at a
   position in the bytecode, in tier 1 or the interpreter.
   So: wherever a switch can happen, everything tier 2 holds only in registers must be writable into an
   ordinary VM frame.
3. **A stack trace and a `catch` read the VM's frames and positions.**
   So: the same.

Rules 2 and 3 are one mechanism: **falling back**. Tier 2 code can, at chosen places, write the VM frame the
way tier 1 expects it and carry on in tier 1 at a given instruction. Tier 1 already has a machine address for
every instruction of a function and a frame laid out like the interpreter's, so the receiving end exists.

## The intermediate form

One function is a list of blocks; a block is a list of operations and ends in one jump, branch, return or
fall-back. Every operation produces at most one value, and every value is produced exactly once (static
single assignment: where two paths join, a "which path" operation picks the value).

A value is one of: a whole number, a decimal, a reference, or a place (an address inside the frame, an object
or a class's statics - what the bytecode's object pointer stands for; a place never outlives the instruction
group that made it).

The bytecode is turned into this by walking it once with a picture of the VM in hand: for every frame slot
(its number half and its reference half separately), every VM register and every operand-stack position,
"which value is here now". An instruction then only connects values: `ADD_S a, b, c` becomes one add whose
inputs are whatever values slots b and c hold, and slot a now holds its result. No store happens.

The bytecode says whole number or decimal on every arithmetic instruction but not on moves, so a slot's kind
is found from what makes and what uses the value. Where the two disagree the bits are reinterpreted, as the
VM itself does.

Not taken into this tier (the function stays in tier 1): jumps through a register and the three old relative
jumps, which the compiler never writes.

### Frame states

Every operation that can fall back - a guard, a call, a place a signal is looked at - carries a frame state:
for each slot half, VM register and stack position that tier 1 would need at that instruction, the value
that belongs there, and the instruction to continue at. After inlining a frame state is a chain: the inlined
function's state, then its caller's. A frame state may also say "an object of this class with these field
values" for an object that was never made (see the last stage).

Frame states keep values alive, so they are kept small: a slot nothing reads again is not in them.

## From the form to machine code

- **Passes on the form**, each small: constants folded, copies removed, dead operations removed, a repeated
  read or test answered by the first (the same field of the same object, null and class tests), work that
  does not change moved out of loops, an index proven inside the array for a whole loop tested once.
- **Lowering** to machine operations of the processor, with the VM's fixed registers (thread, fiber) kept.
- **Register allocation** over the whole function: every value gets a processor register or a place in the
  machine frame for exactly the stretch it is alive. This is the piece tier 1 cannot have.
- **Emission** through the assembler the VM already carries.

The form, the passes and the layout are the same for every processor. Only the last step - turning each
operation into instructions - is a processor's own: x86-64 first, then 64-bit ARM and 32-bit ARM (see "One
compiler, three processors" below).

## Where the VM's picture is written

| place | what tier 2 does |
|---|---|
| straight-line code, loops | nothing: values stay in registers |
| the bottom of a loop | tests the thread's signal word; only when it is set does an out-of-line piece write the frame state, let the VM do what it must, and read back |
| a call that is not inlined | writes the live references into frame slots before it (rule 1); numbers stay in registers the callee preserves. If the callee comes back unfinished (a switch, an exception), an out-of-line piece for that call writes the rest of the frame state and passes the answer up |
| a call into the runtime | as tier 1: the frame is written first when the runtime can look, switch or throw |
| a guard that fails | the frame state is written and tier 1 continues at that instruction |

So the price of rules 1 to 3 is paid on the rare path. The usual path pays one test at a loop bottom and
stores of references before a real call.

Who called whom (the VM's frame records) is written late, from a table of call places, as tier 1 does it
today; an inlined call's entry in that table is a chain.

## Moving a function up

Which functions are hot is found by asking, not by counting: a counter in every call and loop of tier 1 code
would be paid by every program for ever. The scheduler's monitor ticks every millisecond anyway; at each tick
it asks every running thread which function it is in, with one bit in the word compiled code already looks
at when a loop turns and when a call comes back. The thread answers at that place, and a function named
twice is compiled again by tier 2, on that thread. A function with no loop and no call never answers; its
caller does, and tier 2 builds such a function into its caller.

Compiled code is never taken away, and callers hold tier 1's address. So tier 1's entry is patched to jump to
tier 2's. Everything that called the function now reaches tier 2 with no change to the callers, and tier 1's
body stays for falling back into. A loop that is already running moves up at its next pass.

A function that falls back too often at one guard is compiled again without that guess. One that keeps
falling back stays in tier 1.

## Inlining

- **Direct calls**: the callee's form is built into the caller's, parameters become the argument values, the
  return becomes a value. Chosen by size and by how hot the call place is.
- **Virtual calls**: tier 1's per-call cache gains counts. Where one class is nearly always seen, tier 2
  tests the receiver's class and inlines that one function; any other class falls back. Two classes: two
  tests. More: the call stays a call.
- **Function values** whose target is known in the caller (a lambda made there and passed down) follow from
  inlining the function it is passed to.

The bytecode compiler's own inlining with `-O` stays. This adds what it cannot know: which calls are hot, and
which class a virtual call really sees.

## Real machine calls

Between two tier 2 functions: arguments in processor registers, one call instruction, the result in a
register. The callee's VM frame is reserved (the frame arithmetic is unchanged, so falling back works) and
not written. The callee writes its own parameters into the frame only if it falls back or lets the runtime
look.

## Objects that never leave

After inlining, an object that is made in a function and never stored into the heap, passed to a real call,
returned, locked, or asked for its identity is not made. Its fields are values. A frame state that would
have referred to it describes it, and falling back makes it then.

Nothing in the language can see an object die (no finalizers, no weak references), which is what makes this
safe. What changes is only what the collector's own counters show.

## How the code is written

The owner's rules for this tier. They come before cleverness.

- **Plain names**, words joined by underscores, that say what the thing is: `call_compiler`, `frame_state`,
  `register_allocator`, `emit_field_read`. No invented vocabulary, no abbreviations to decode.
- **Small functions, not a swarm of them.** A function does one thing a reader can hold in their head. It is
  split where there is a real piece to name, not to make a count go down.
- **Every function that writes machine code says what the code does** in a comment of several lines above
  it, as the C++ it stands for. The pieces are then read together in the function that calls them: no long
  unbroken run of assembly.
- **A function that writes machine code is handed the registers it works on** as parameters. The caller
  shows which value is in which register and how one piece feeds the next; nothing is taken from a register
  everybody is supposed to know about.
- **Easy to follow beats quick to compile.** How long tier 2 takes to compile a function is not a concern.

## One compiler, three processors

Everything up to the layout knows no processor: which functions are hot, the form, the passes, the line of
operations, which value gets which register. A processor adds one folder with a **code writer** in it and
answers two questions (`optimizing/machine_code.h`): how many registers of each kind it gives, and "write
this form with this layout".

| folder | processor | assembler |
|---|---|---|
| `optimizing/x64` | x86-64 | AsmJit |
| `optimizing/arm64` | 64-bit ARM | AsmJit |
| `optimizing/arm32` | 32-bit ARM | the VM's own (`jit/arm/arm32/arm32_assembler.h`), shared with the first compiler |

The three writers are the same files with the same functions, each a few instructions of its processor under
a comment that says what they do. What a writer works out without writing an instruction - which block
stands next, what moves on the way into a block, which registers wait across a call, what a fall back writes,
in which order moves that happen at once are made - is shared (`optimizing/writing/writer_plans.h`); every
writer is made from that class.

**What a processor needs from its first compiler.** Optimized code lives beside the first compiler's code of
the same function and goes back into it at any instruction. So each first compiler gives the same few things:
a test at its two direct doors that sends a call on to the optimized code when there is some; a place where
optimized code that fell back carries on; the place a call that did not finish goes to; and, for every direct
call, where the callee returns to - what a callee that was built in returns to when the code fell back in the
middle of it.

**The machine frame.** On x86-64 the optimized code keeps the first compiler's small frame and its own part
below it. On ARM the first compiler's body frame is longer and holds the marks its late records go by, so
the optimized frame starts with those very bytes and has its own part above: the walk that writes callers'
records late reads it like any other frame, and falling back moves those bytes up over the own part. Every
call a frame makes is registered with that frame's length, since frames of two lengths now stand on one
stack.

**32-bit ARM is the odd one.** A VM number is 64 bits and a register 32, so a whole number lives in a pair
of registers and every operation on one is two steps; a reference is one register. The layout is told so in
the only way it needs to know: some of the whole registers hold references only. The first compiler keeps
the VM's register array, its stack top, the object pointer and the fiber in registers; the optimized code
takes those four for values and puts them back wherever it leaves. With that there are three pairs and one
reference register, where the first compiler keeps no whole number in a register at all. So few registers
are handed out in another order than elsewhere: by how much a value is used for as long as it holds one, so
that the many short-lived values take turns in the first registers, and the values that carry one variable
round a loop take their turn together and keep one place. What the processor cannot
do - divide, turn a whole number into a decimal and back - the runtime does.

**How it is proved without an ARM machine.** The ARM VMs are cross-built and run under an emulator: the
compute programs with no function optimized, with every function optimized, with the hot ones, and with
guards made to fail now and then must give the same results, and the suite's short run must pass with every
function optimized. The emulator says nothing true about speed - it charges a memory read that misses the
cache what it charges an add - so on ARM what is known is that the optimized code does less, not how much
faster a real board runs it.

## Proving it

- **Every test, in tier 2.** A way of running the suite where a function goes to tier 2 at once. Tier 2 has
  to pass everything tier 1 passes.
- **Falling back, forced.** In the debug VM: every Nth guard fails although it is true. The suite must still
  pass. This is the only way the fall-back pieces get run enough.
- **The collector, pushed.** The existing collector stress, with tier 2 on.
- **A checker of the form** in the debug VM after every pass: each value made once and before its uses, each
  frame state complete.
- **A printer of the form** in the debug VM, per function and per pass.
- Speed is read from `benchmark/compute` against tier 1 after each stage. A stage that wins nothing is
  looked at before the next is started.

Switches for all of it are debug-VM settings. The VM people run has none.

## The stages

Each ends with something that runs.

1. **Which functions are hot** (built). The asking and answering above, and the way a function is handed
   over.
2. **The form** (built). Built from bytecode, checked, printed.
3. **Machine code for number work** (built). Register allocation and emission on x86-64 for arithmetic,
   branches, loops, fields and array elements. Anything not yet handled is an immediate fall-back at that
   instruction, so every later stage only removes fall-backs.
4. **Calls, the runtime, exceptions** (built, but for interrupts, `throw`, function values and locks, which
   fall back). Calls that are not inlined - also of an overridden function that has met several classes -,
   allocation of instances and short arrays, casts, `when` tables, string comparison and hashing, the
   collector's write barrier, safe points that come back.
5. **The passes on the form** (built: unused values, the same value twice, a guard asked twice, arithmetic on
   32-bit numbers done in 32 bits, decimals kept as decimals where ways meet. Not built: work moved out of
   loops).
6. **Inlining** (built), direct and - where a call has met one class - virtual.
7. **Real machine calls** (the part that paid is built: the record of a call is written when someone asks for
   it, as the first compiler leaves it. The rest was tried and taken out again: see below).
8. **Objects that never leave** (not built: counted first, and too few objects qualify - see below).
9. **ARM, 64 and 32 bit** (built: the same operations, guards, calls, callees built in and late records as
   on x86-64. See "One compiler, three processors").

## What was tried, and what it was worth

Every piece was measured on the VM people run, against the released VM and against C and Java, on the twenty
programs of `benchmark/compute` (one warm round each). A piece stayed when the programs as a whole got clearly
faster or a couple of them much faster; otherwise it was taken out again, so that what is left is what pays.

**The lesson that cost the most.** How many instructions a piece of code has says little about how long it
takes. The first compiler's code runs at close to the most instructions a processor can finish in a cycle: its
loads and stores to the fiber's stack are nearly free. Counting instructions sent a lot of work at the call
path, which turned out to be a small part of the time. What decides is where the processor's time goes, and
the debug VM can now say that: by kind of operation inside optimized code, and instruction by instruction
(`SHARP_OPTIMIZE_MAP`). Measure that first.

Kept:

- **A VM register no instruction of the function writes is not followed at all.** It is right in the register
  array all along. Following all of them - because a call that is hardly ever made could change them - cost
  a copy of each wherever two ways met. One line; the largest single gain (the object-oriented programs).
- **Arithmetic on 32-bit numbers in 32 bits, and a rotation as one instruction.** Large where a program does
  such arithmetic (a hash), nothing elsewhere.
- **A short array is made in place**, like an instance. Large where arrays are made in a loop.
- **An array of no elements is null, answered in place.** Every new list starts with one, and optimized code
  took the longest way there is for it - the whole frame state written, every register saved, a call into the
  VM - to be handed null. A tenth of the programs that make lists and sets in their loops.
- **The heap asks for the next blocks' memory ahead of time** (not the optimizing compiler's: `memory/heap.cpp`,
  for every kind of code). A thread is handed free blocks a few KB at a time, and each such handing-out waited
  for memory the processor did not have in its cache - a fifth of a program that does little but make objects.
  Now the memory of the next lot is asked for while this one is used up. The largest gain on the programs that
  make the most objects.
- **A guard asked twice is asked once.** Worth more than any other pass, across the board.
- **`when` tables, string comparison and hashing** in the form: without them the functions that hold them
  were handed back whole.
- **A callee that holds an instruction the form cannot hold is called, not built in.** Built in, it took its
  caller out of optimized code at that instruction. (A `throw` is no such instruction: falling back at a
  throw loses nothing.)
- **A comparison of two references never waits across a safe point.** It did when a loop ended with one; the
  check that the collector sees every reference then refused the whole function - rightly.
- **The record of a call is written late**, also for a call made from a callee that was built in. A few
  percent on the programs that call most.
- **A value that waits across a call is read back from the frame slot it was written to** instead of being
  saved a second time. Small.
- **Deep in a recursion a call stays in the first compiler's code.** Found by the test suite, not by a timing:
  optimized code's machine frame is several times the first compiler's 32 bytes, and a function that called
  itself twenty thousand deep used the thread's stack up once it was hot. Now a call goes on in optimized code
  only in the first sixteenth of the stack (two instructions at the first compiler's door). First tried the
  other way round - optimized code handing every deep call back - which made the deep part three times
  slower than it is without any optimized code. As it is, the deep part runs as it always did, and such a
  function gets about a twentieth less deep.
- **Eight registers** for whole numbers and references instead of seven. Small, broad.
- **Decimals stay decimals where ways meet.** One program only (the one that sums decimals in a loop); kept
  because it is the only program of its kind in the set.

Tried and taken out:

- **A field or element that was just read or written is not read again.** Correct, and worth nothing: the
  Sharp compiler has done it before the VM sees the code.
- **A frame-state value is written before a call only when it changed since it was last written.** Correct;
  a few percent on two programs, nothing on the rest.
- **A door of its own for optimized code calling optimized code** (no hop through the first compiler's door,
  two VM registers not shuffled in and out). A dozen instructions fewer on every call, and no difference in
  time.
- **A null test left out behind the program's own `== null`.** The loop it was aimed at got a third shorter and
  no faster: following a pointer from one object to the next is what the loop waits for.
- **Building larger and deeper callees in.** As many programs slower as faster, and the optimizing compiler
  itself got slow on the large functions.
- **Objects that never leave a function** were counted before anything was built: of the places in the hot
  functions that make an object, about one in eight makes one that stays. The rest are stored into another
  object, passed to a function that is really called, or returned.
- **The next blocks' memory asked for two lots ahead** instead of one: slower again. It is more than the
  processor keeps at hand.

Planned, measured first, and not built:

- **A young generation whose objects move** (making an object by moving a pointer, survivors copied). The
  collector is a hundredth or two of most of the programs, and what making an object cost turned out to be
  waiting for memory - which the heap now asks for ahead of time. The riskiest piece of the plan, for a gain
  the numbers do not show.
- **A machine stack for every fiber**, so that a coroutine that is switched out keeps its machine frames. In a
  program where two coroutines hand a value back and forth, machine code is about an eighth of the time and
  taking up the frames again after a switch a twentieth; the rest is the scheduler's lock and the locks of the
  channel. The optimizing compiler changes nothing there, in either direction. What would is in the scheduler
  and the channels, not in the compilers.

Looked at, measured, and left alone - each a few percent of one program for a good deal of code:

- **The VM's built-in services (`INT`) in the form.** Small library functions that wrap one (the string
  operations) are handed back to the first compiler's code for good. To hold them the form would have to know
  what every service does to the stack.
- **A call of an overridden function that has met more than four classes.** The function that holds it stays
  the first compiler's.
- **The late call records written from optimized code go through C++**, where the first compiler's code has a
  routine of its own in machine code.
- **The hash of a string** is a fifth of a program that counts words: two remainders for every character. It can
  be worked out somewhat faster with the same numbers, for less than a tenth of that one program.

Measured, and the owner's to decide (it is the collector):

- **A minor collection makes every object it reaches old with an atomic write to its header** - more than half
  of the collector's own time where a program keeps a large graph alive (a twentieth of the whole program).
  While the world is stopped the collecting thread is the only one that may write a header - that is the rule
  of a safe region - so a plain write would do there. The atomic one forgives a thread that breaks the rule.

Where the time still is, by what the measurements say: the collector's marking (the programs that keep large
graphs alive), the VM's own code for strings - the hash of a new string above all -, and, in loops over arrays,
the test that an index is inside the array.

**Where it ended.** On the twenty programs the VM with the optimizing compiler takes about seven tenths of the
time of the VM before it; against Java the gap went from about twice its time to a little under one and a
half. A handful of the programs are level with Java or within a tenth; the ones furthest behind are the ones
that live in the VM's string code and in the collector.

## Open

- ARM has only been run under an emulator. What the optimized code is worth on a real board - a Pi with a
  64-bit system, and one with a 32-bit system - has to be measured there.
- 32-bit ARM: a reference that lives in a pair of registers leaves the pair's other register idle; when a
  thread is asked which function it is in, the optimized code lets the VM answer (the other two take the
  question back themselves); a text of up to eight characters is compared in two words.
- Windows on ARM: Sharp has no build for it at all, so neither has this.
- The emulator misleads in one more way: it joins two pieces of code directly only when both lie on the same
  page of memory, so a hot loop that happens to straddle a page looks slower there than it is. On ARM, trust
  the count of instructions a loop runs over the emulator's time for a whole program.
- On a program that runs for a fraction of a second and has large functions, the optimizing compiler's own
  work shows; one step that is redone after every pass takes most of it.
- A function that is sure to be handed back - it starts with a lock, or with one of the VM's built-in services -
  is still compiled, falls back until it is given up, and runs the first compiler's code from then on. Harmless
  (measured on a coroutine program: no difference), and a waste of the compile.
- A function can be optimized too early. When it is handed over is a matter of time, and how much the first
  compiler's code has seen by then - which classes its virtual calls have met - depends on how fast the machine
  is. On a slow one the optimized code guesses wrong, keeps falling back and is given up. Such a function is
  tried again, after twice the wait each time and a few times at most, and only gets new code when its calls have
  met more classes than at the try before: the falling back itself is what taught the first compiler's code the
  rest. A function given up for another reason is looked at again and left alone.
- Compiling on another thread, so the program does not wait: later, if the wait shows.
- Whether tier 2 functions should be handed their loops' counts per branch (to lay the code out): later.
