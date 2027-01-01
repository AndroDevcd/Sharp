# The C interface: what to improve

**Status: notes, 2026-12-30. Nothing here is built or designed.** Written after typed views and structs at an address
were added to `std.c`, from a comparison with how other languages call C. Each item is its own decision; the order is by
how much everyday use it would change.

## Where the interface stands

- **Convenience** is level with C#'s P/Invoke and Python's ctypes: a C function is declared in an `extern` block and
  called, with no glue code and no build step. Structs by value, callbacks and variable arguments work.
- **Help** is ahead of most. A library that is not found lists where it was looked for; a struct whose size does not
  match C's is refused when the function is linked; a crash names the C function, or the struct and the address, and
  says the fault is not the VM's.
- **The API** is behind in the places below.

## What is missing

1. **Declarations from a header.** Every C function and struct is typed by hand, which is where most mistakes come
   from. Rust (bindgen), Java (jextract), Go and LuaJIT read the `.h` file. A tool that writes the `extern` block and
   the struct classes from a header would close the largest gap. It fits the generator and written-code machinery the
   compiler already has, or it can be a separate tool that prints Sharp source.

2. **Fields that read C's memory live.** A struct object is a copy: `c_memory.read<T>(address)` copies in and
   `write_to(address)` copies out. C#, Rust, Go and LuaJIT read and write a field in C's memory directly. Wanted: a
   struct bound to an address, where `r.width` reads and `r.width = 5` writes that memory, with no copy and nothing to
   forget. The copy stays for when a snapshot is what is wanted.

3. **Typed pointers.** Every pointer and handle is a `long`, so a window can be passed where a renderer is expected and
   nothing complains. Wanted: a handle type per C type that costs nothing at run time and is checked by the compiler.
   This touches the compiler and the VM.

4. **Calling a function pointer C returned.** A callback goes from Sharp to C, but a function pointer that C hands
   back (a table of functions, a `dlsym`-style lookup) cannot be called.

5. **Views for C's `long` and `size_t`.** The typed views cover the fixed sizes and `pointer`; the two C types whose
   size depends on the system have no view.

6. **Raw reads in one VM step.** A read through a typed view or `int32_at` is one call to C's `memcpy` each, several
   times slower than a struct read, which is one VM step. The same treatment would make walking C's memory fast, at the
   price of `c_memory` no longer being written in Sharp alone.

7. **A bad address as an exception.** An address that is no memory ends the program with a crash report. Reads and
   writes made by the VM itself (structs at an address, and raw reads once they are a VM step) happen at a known place,
   so the fault could be turned into an exception the program can catch. Faults inside C's own code stay crashes.

8. **No limit on the functions C can hold.** A Sharp function handed to C needs a C function of its own, and those are
   compiled into the VM: a fixed number per shape of call. Python, C# and Java write a small piece of machine code for
   each function when it is handed over, so they have no limit. The VM makes machine code already (the JIT); the C
   interface was written without any. Set aside on 2026-12-31: the fixed number was raised instead.

## Not checked

- Unions and bit fields: the documentation does not mention them, and nothing was tried.
- ARM: the C calls have not been run on ARM hardware.
