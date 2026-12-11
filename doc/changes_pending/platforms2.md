# Pending changes: platforms, part 2 (area "install" / "tools" / "VM")

Lines for doc/CHANGELIST.md, "Current development" (not added there by this work):

```
        * The ARM zips (`linux-arm64`, `linux-arm32`) now carry the GUI library: it is built with the cross compilers against the SDL2 development files of the build machine (multiarch) and uses the machine's own SDL2 (`libSDL2-2.0.so.0`) at run time, as on x86-64; nothing of SDL2 is shipped. Without SDL2 for that CPU the zip is still made and says `gui library: not included`
        * New platform `linux-x86` (32-bit Linux, `sharp-<version>-linux-x86.zip`, optional: a release never waits for it): the VM and sdb are built with `g++ -m32` and run the interpreter only (no machine-code compiler), without a GUI library. `platform_id()` says `linux-x86`, `processor()` `x86`, `bits()` 32
        * Calling C (`extern`) works on 32-bit x86 Linux (cdecl: arguments on the stack, struct results through a pointer, float results in st0); handing a function to C (callbacks) does not there yet
        * Linux build scripts: `CXX` may hold a compiler with flags (`CXX='g++ -m32'`); 32-bit x86 builds use 64-bit file offsets (`-D_FILE_OFFSET_BITS=64`), so files on file systems with large inode numbers (WSL's /mnt/c) and files over 2 GB work
```

For the integrator (the lead reviews these)

- runtime edits: `runtime/cffi/c_call.cpp` (new `C_ABI_X86` plan and call for i386 Linux; callbacks in c_callback.cpp stay unsupported there); `runtime/third_party/crypt_blowfish/crypt_blowfish.c` (BF_ASM is 0 on i386: the x86.S file is not built, so it did not link) and its VERSION.txt.
- build scripts: steps/vm.py (`CXX` split into words, `i686-linux-gnu` for `g++ -m32`, no JIT, `-D_FILE_OFFSET_BITS=64`), steps/places.py (`CROSS_PLATFORMS`, `X86_COMPILER`), steps/platforms.py (x86 in the cross step, `cross_tools("linux-x86")`, the ARM GUI library built in the same step, non-fatal), steps/gui_library.py (`build_for_cross`), steps/package.py (x86 packed natively and its VM run to check the version; compiler word splitting).
- glibc: linux-x86 programs need glibc 2.35 (the baseline). runtime/glibc_compat.h needed no change for i386 (libm has only the old fmod there).
- machine needs: doc/RELEASE_CHECKLIST.md ("What WSL needs for the five platforms"), build-scripts/README.md.
- The cffi tests (tests/cffi/calls.sharp line 111-112 `nothing!!`, structs.sharp `nested12`) do not pass on x64 either at the moment; nothing to do with this change.
