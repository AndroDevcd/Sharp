# platform/kernel: the back of the house

**The standard library talks to the VM in one place: this folder.** No `asm` block and no `int 0x..` anywhere else
in `stdlib`. The test that compiles the library (`test.py library`, test 2) fails, naming the file, when one appears,
and when an interrupt written here is not one of the VM's (`runtime/interrupts/vm_interrupt_flag.h`).

Everything outside this folder is ordinary Sharp: it calls the functions below by their names and knows nothing of
registers, the stack or interrupt numbers.

## Where things are

| folder | what is asked of the VM there |
|---|---|
| `start/` | the program's start (`platform.srt_init`, the main thread joining its group), a thread's start (`_srt_thread_start`), the build's facts (`build.os`) |
| `vm.sharp` | the VM's own object: threads, fibers, locks, the clock, libraries, random numbers, the stack trace |
| `memory/` | `memcopy`, `copy`, `resized` for every kind of array; the identity of an object |
| `text/` | what a string needs of the VM: making a string, `hash_code`, `==`, `to_lower`, finding a character or a text, reading a whole number |
| `threads/` | atomics, the waiting of fibers, a thread's sleep and end |
| `console/` | printing, reading, the console's helpers (`flush`, `key_waiting`, `sys`, `strtod`, `snprintf`) |
| `files/` | the real disk (`disk_hal`: every call of the runtime a file needs) and the C library's file stream |
| `math/` | `sin`, `sqrt`, `pow` ... the VM calculates them |
| `time/` | the table of `-profile` (`timings`) |
| `system/` | the collector, signals, whether the terminal shows colours |
| `reflect/` | the VM's answers about classes, fields and functions, and calling a function by its number |
| `native/` | the VM's native library: one door (`native_door`) for everything that calls it - JSON, regular expressions, hashes, compression - and the serialization calls |
| `c/` | calls of C and the threads C calls back from |

A file here has the **same `mod` line and the same class as the code it was cut out of** (a class is added to with
`mutate`): the names of every function, class and module are what they were before the move.

## What must not move or change its name

The compiler and the VM look some functions up by name:

| name | who looks |
|---|---|
| `platform.kernel#platform`: `srt_init`, `static_init`, `tls_init`, `annotation_init` | the VM starts a program at `srt_init`; the compiler writes the bodies of the other three (E0961 when they have code) - `backend/compiler/program/platform_functions.sharp` |
| `platform.kernel#function_value`, `platform.kernel#stack_state`, `std.io#thread` | the VM finds the classes by name when it starts (`runtime/vm_initializer.cpp`, `runtime/memory/function_value.cpp`) |
| `std.io#memcopy` (every overload) | `-O` shares text literals because it knows memcopy only reads its first argument (`optimizer/passes/calls/shared_literals.sharp`) |
| `std.math#sin`, `cos`, `sqrt` ... | `-O` turns a call into the VM's instruction (`optimizer/passes/calls/math_instructions.sharp`) |
| `std.io#_srt_thread_start` | named in an `asm` operand in `std.io#thread` |

## Speed: what to know before adding or moving a call

- **The optimizer does not touch a function that holds `asm`** (`can_be_optimized`), and never inlines one, not even
  with `inline def`. A function that is only an asm block costs one call, as it always did.
- A plain function that calls an asm function *can* be inlined: at `-O` a public function that is just
  `return kernel_call(...)` disappears into its caller and the cost is the one call of the asm function. Without `-O`
  it is one call more.
- So: **a hot primitive (a string's hash, `==`, an atomic step, `memcopy`) is the function people call**, with the
  asm in its own body, only placed in this folder (`mutate string { ... }`). No wrapper in front of it.
- A function that does real work besides the call - checks, a fallback in Sharp - keeps the work outside and calls a
  small kernel function for the VM's part (`native_door`, `gc.collector_state`, `thread.sleep_for`).
- `stable` classes (`_object_`) cannot be `mutate`d: the member stays in its class and calls a function here.

## Adding a call

1. Find the folder; add the function there under the module (and class) the callers already know.
2. Take the interrupt's number from `runtime/interrupts/vm_interrupt_flag.h` and say in a comment what goes on the
   stack and what comes back (`runtime/interrupts/<file>.cpp` is the other side).
3. For a call of the native library add a function to `native/door.sharp`: the numbers that pick a function are
   written there and nowhere else.
4. Test it through the function people call: `tests/suite/library/kernel/` has a group for each kind.
