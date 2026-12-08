# PCRE2 inside the Sharp VM

The regular expressions of `std.text#regex` are searched by PCRE2, the Perl-compatible library
(<https://github.com/PCRE2Project/pcre2>), compiled into the VM.

- **Version 10.49**, from the release file `pcre2-10.49.tar.gz`
  (sha256 `929f0b20e62879252a15886b06c89f1edef61a363cbd5826fb041080a5e557ae`).
- `src/` holds the files of the library its `NON-AUTOTOOLS-BUILD` names, unchanged, with
  `pcre2.h` (its `pcre2.h.generic`) and `pcre2_chartables.c` (its `pcre2_chartables.c.dist`).
- `deps/sljit/` is the machine-code generator PCRE2 brings along, unchanged.
- **The one file written for Sharp is `src/config.h`**: 8-bit characters, Unicode tables, machine
  code on x86-64 and ARM.
- Licences: `LICENCE.md` (PCRE2, BSD 3-clause with an exception for its machine code) and
  `deps/sljit/LICENSE` (BSD 2-clause).

What the VM asks of it is `../regex_pcre2.h` / `../regex_pcre2.cpp`; the door from Sharp is
`runtime/interrupts/native_library.cpp` (functions 32 and 33). The build compiles `src/*.c` as C
(`build-scripts/steps/vm.py`, `C_FLAGS`).

**A newer version:** unpack it, copy the same files over these (the list in its
`NON-AUTOTOOLS-BUILD`, the headers, `deps/sljit/sljit_src`), keep `src/config.h`, and run
`python3 test.py suite O native_library suite.library.text`.
