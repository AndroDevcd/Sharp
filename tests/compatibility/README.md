# Backwards compatibility

Programs as they were written for a **release**, one folder per release. Every later compiler and
library must still compile each of them and get the same output (`python3 test.py`, test 21:
`compiler/tests/compatibility.sh`).

```
tests/compatibility/<version>/name.sharp       a whole program, compiled alone with the library
tests/compatibility/<version>/name.expected    what it printed when <version> was released
```

The rules:

- **A folder is frozen.** Its programs are not edited to keep up with the language.
- **A failure means a program written for that release no longer works.** When that is a mistake,
  fix the compiler or the library. When it is meant, the change list says so in plain words, and
  the program (or its `.expected`) is changed to what works now in the same commit.
- **A new folder at every release**: the programs of the newest folder, as they are then, plus
  programs for what that release added.

It is deliberately light: it checks source programs only. A program *compiled* by an older
release is not promised to run on a newer VM - compile it again.

The 0.6.10 folder is the first: the example programs of `examples/` and the code generation
tests of `compiler/tests/codegen` (with the small printing file they use appended to each).
