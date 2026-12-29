# Legacy instructions: which numbers the VM can give back

A PLAN, not a description of what is built. One instruction of this list is gone (`brh`, below); the rest is
written down so that it can be decided, one group at a time.

## Why

A bytecode instruction is named by one byte, so the VM can have 256 of them, and all 256 are taken. A new
instruction therefore needs the number of an old one.

Many of the old ones are from the first compiler, the one written in C++. Today's compiler, written in Sharp, works
with frame slots where the old one worked through the VM's registers and the operand stack, and it never writes
those instructions. They are still fully there in the VM: in the interpreter, in the machine-code compiler for
x86-64 and for ARM, and in the optimizing compiler. Each one that goes takes that code with it.

An instruction can still be in use in four ways, and a survey of the repository looked at all four:

1. the compiler's code generator writes it;
2. an `asm { }` block in Sharp source names it (the standard library's `platform` folder, tests);
3. the VM itself builds it while a program runs (it builds none);
4. a test exists only to exercise it.

What the survey could not see is code outside this repository: packages, and anybody's own programs. An `asm` block
there that names a removed instruction stops compiling.

## How one is removed

- THE NUMBER IS FREED IN PLACE. Nothing is renumbered: the compiler and the JITs do arithmetic on instruction
  numbers (the slot form of an addition is "the first slot form, plus which operation"), and several tables are
  indexed by the number.
- THE EXECUTABLE FILE VERSION GOES UP when a number is given to a new instruction, so that a VM from before refuses
  the file instead of running the new instruction as the old one.
- THE `asm` BLOCK NO LONGER TAKES THE NAME: it leaves the compiler's two tables of asm instructions, and writing it
  is the ordinary "no such instruction" error.
- THE PINNED SNAPSHOT is a matter of order, not a reason to keep anything: an instruction the pinned compiler does
  not write can go at once; a NEW instruction in the freed number is first taught to the VM and the compiler, and a
  snapshot is taken before the compiler's own sources or the library depend on it.

## Done: `brh` became `atomic_s`

`brh` was a jump to the instruction whose number is in the `adx` register. The C++ compiler used it to leave a
`finally` block; today's compiler copies the block for each way out and only jumps to known places. Nothing wrote
it and no `asm` block named it.

Its number, 0x1e, is now `atomic_s`: one step on an atomic number (load, store, exchange, compare and set, add).
Before, every step of `atomic_int` and `atomic_bool` left compiled code for an interrupt of the VM; now the JITs
write the processor's own instruction for it. This was the first removal, done alone to show that the way works.

## Group A: removable now

Nothing writes these: not the compiler, not one `asm` block in the repository (tests included), not the VM.

| family | instructions | what they were |
|---|---|---|
| early jumps | `ifne` `skip` `skpe` `skne` `loadpc` | jumps through a register, and jumps by a distance: the first form of the jump instructions. `jmp`, the slot jumps (`jlt_s` ...) and the jumps on a constant took their place |
| old comparisons | `cmp` `dcmp` `and` | a register compared with a constant; the logical "and" into a register (the compiler leaves a condition early and uses `uand` for bits) |
| "op= on a local" | `addl` `subl` `mull` `modl` `andl` `orl` `xorl` `daddl` `dsubl` `dmull` `ddivl` `didivl` `diaddl` `disubl` `dimull` | a local changed in place from a register or a constant: the slot forms do this |
| a decimal and a constant | `diadd` `disub` `dimul` `didiv` `dinc` `ddec` | a decimal register changed by a constant |
| through the stack pointer | `smovr` `smov` `isadd` `disadd` `distore` `rstore` | a value written or pushed relative to the top of the stack |
| others | `mov64` `movu64` `dec` `movsl` `del` `dup` `swap` | copies that change nothing, one less, the pointer on a stack slot, a delete that already does nothing, the top slot copied or swapped |

`ife`, `ifne`'s partner, is in group B: one test names it.

## Group B: removable after a small rewrite

| instructions | who still names them | what takes their place |
|---|---|---|
| `inc` `ife` `movr` `loadval` `istore` | only the compiler's own tests of `asm` blocks | another instruction in the test: `iadd`, `je`, a move through a local, `ipopl` |
| `dsqrt` `dfloor` `dceil` `dabs` | four `asm` blocks of the library's math functions, and the compiler for a function with more slots than a slot form reaches | `dmath_s` / `dmath` with the function's number: the JITs already write the processor's instruction for these four there |
| `dmovi` | one test, and its frozen copy among the compatibility programs | `movi`, then `i2d` |
| `pushobj` | two lines where a program starts | the object through a local, then `pushl` |

## Group C: possible, and most likely kept

These could be freed, each at a price. They are written down for completeness: as chosen by the developer, they
are most likely NOT to be removed.

| instructions | the price |
|---|---|
| `je` `jne` | the code that writes them looks unreachable, but that is reasoning and not a proof; the JITs and the verifier know them as jumps in many places |
| `returnobj` `popobj_2` | the compiler never writes them, but the library's `platform` folder does, in dozens of `asm` blocks that hand an object back from an interrupt |
| `hlt` `sleep` `get` `put` `putc` `dput` | system instructions an `asm` block writes; they could become interrupts, but the frozen compatibility programs write three of them, so the names would have to stay and mean something else |

## What stays

Everything the compiler writes: the slot forms, the register forms it falls back on when a slot is out of a slot
form's reach, calls, objects, arrays, the math and text instructions. `strhash` and `streq` are written only by
`asm` blocks of the library's string, and are needed.

## Also found

- The VM carries a builder of instruction words, a function for every instruction, that nothing calls.
- The table of instructions in `compiler/doc/codegen.md` has a "used" column that is out of date for several of the
  instructions above.
