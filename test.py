#!/usr/bin/env python3
"""
TEST SHARP: the one command for every test of the repository.

Linux / WSL:               python3 test.py ...
Windows (any terminal):    python test.py ...

    test.py                      everything, the quick version
    test.py full                 everything, all of it   (14 minutes on Linux, 8 more for the Windows half)
    test.py vm                   one part, quick          (several: test.py compiler library)
    test.py vm full              one part, all of it
    test.py changed              the parts whose files changed since the last commit, quick
    test.py changed full         ... all of each
    test.py suite                THE SUITE (tests/suite, one program): built with the VM, the compiler and the
                                 library of the repository as they are now - never the installed ones - and
                                 run; every test
    test.py suite suite.library.collections      ... one group of it and the groups inside (several may be named)
    test.py suite O windows      ... built with -O; and on the Windows VM too
    test.py hone                 HONE alone, the package manager (hone/): its own suite, built and run on whichever side
                                 this is (Windows too, no WSL); under a minute, no internet needed (its one live group
                                 skips itself offline). Run it every time hone changes
    test.py hone hone.install    ... one group of it and the groups inside (several may be named)
                                 (hone is also a part like the others: in test.py, test.py full and test.py changed)
    test.py try app/main.sharp   any one file - or a project folder - compiled with what is in the repository
                                 now, and run   (a folder: try shop -tests  builds its tests)
                                 (what follows the file goes to the program: try a.sharp --port 80)
                                 (compiler options go before the file: try -O a.sharp)
    test.py list                 the parts, what each one runs, how long it takes
    test.py help                 this text

THE PARTS
    compiler    reading and checking source, the error messages, the chain; full: code generation, self-hosting
    library     the standard library compiles; full: the suite compiles, and runs four ways
    vm          the suite run once, calls to C++, the accessors' machine code; full: the suite four ways, the
                kind checks, collector stress, the ARM JIT under qemu, the Windows VM
    debugger    sdb driven by its own tests; full: on Windows too
    tools       the command line, the files the editor reads; full: the CLion plugin's tests
    programs    the examples and the benchmarks still compile and run; programs written for earlier releases too
    hone        the package manager's own suite (hone/tests), the same quick and full; it needs no WSL and runs on
                the side test.py runs on; a full run on Windows runs it once more on the Linux VM in WSL;
                `changed` picks it when a file under hone/ changed

MORE WORDS, anywhere on the line
    windows     a quick run does the Windows half too (a full run always does); with `suite`: run it on the
                Windows VM too
    linux       a full run leaves the Windows half out
    O           with `suite`: build it with -O

BY NUMBER. Each part is some of the numbered tests of the Linux half (build-scripts/steps/testing.py
lists them, and says what TEST_JOBS, TEST_GROUPS and WAYS do):
    test.py numbers              the numbered tests
    test.py only 8 9             the build, then exactly the tests named
    test.py from 9               the build, then test 9 and every one after it
    test.py short                the short set (1 2 4 5 12 14 15 16 20 21): what a release runs
When a full run fails at one test, fix the cause and rerun just that one (`only 9`) until it passes.

WHERE IT RUNS. On Windows: the Linux half runs inside WSL, the Windows half here. On Linux or in
WSL: the Linux half only, and the Windows half is listed as not run. Everything is built first, and
only what changed is built again.

THE LAST LINES say how it went, one line for each part:
    compiler   PASS
    vm         FAIL   see ...            and the command that runs just that part again
    tools      not run
    ALL TESTS: PASS    or    ALL TESTS: FAIL    (the exit code is then 1)

The tests themselves are bash scripts (compiler/tests, debugger/tests, tests/): they can still be
run alone. This script only chooses them, runs them in order and adds up the result.
"""
import os
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent / "build-scripts"))

from steps import places, testing                                   # noqa: E402  (after the path is set)
from steps.shell import need_wsl, run, say, wsl_command             # noqa: E402


def main(words):
    if words[:1] == ["try"]:            # everything after `try` belongs to the compiler and the program
        return _on_linux(words) if places.ON_WINDOWS else testing.try_program(words[1:])
    if words[:1] == ["only"] or words[:1] == ["from"] or words == ["short"] or (words[:1] == ["numbers"] and len(words) > 1):
        return _by_number(words)
    # `test.py hone [group ...]` alone: hone's own suite, fast (a word that is a part or a level makes it an ordinary run: `hone full`)
    if words[:1] == ["hone"] and not any(word in testing.PARTS or word in ("quick", "full", "changed", "windows", "linux", "list", "help", "numbers")
                                         for word in words[1:]):
        return 0 if testing.run_hone(words[1:]) else 1
    if words[:1] == ["suite-once"]:
        testing.suite_once("O" in words[1:], [word for word in words[1:] if word != "O"])
        return 0
    if words == ["hand-over-compiler"]:
        testing.hand_over_compiler()
        return 0

    level, chosen, groups = "quick", [], []
    changed = suite_mode = optimized = False
    windows = None
    for word in words:
        if word in ("help", "-h", "--help"):
            print(__doc__.strip())
            return 0
        if word == "list":
            print(testing.PARTS_LIST)
            return 0
        if word == "numbers":
            print(testing.numbered_tests_list())
            return 0
        if word in ("quick", "full"):
            level = word
        elif word == "changed":
            changed = True
        elif word in ("windows", "linux"):
            windows = word == "windows"
        elif word == "suite":
            suite_mode = True
        elif word in ("O", "-O"):
            optimized = True
        elif suite_mode:
            groups.append(word)         # (a group is named by its folders: suite.library.collections)
        elif word in testing.PARTS:
            chosen.append(word)
        else:
            print("test.py: unknown word '%s'\n" % word)
            print(__doc__.strip())
            return 2
    if windows is None:
        windows = level == "full"

    if suite_mode:
        return 0 if testing.run_suite(optimized, groups, windows) else 1
    if changed:
        chosen = testing.changed_parts()
        if not chosen:
            print("nothing that a test covers changed since the last commit (git status).   test.py   runs everything.")
            return 0
        say("changed since the last commit: %s" % " ".join(chosen))
    return 0 if testing.run_parts(chosen or list(testing.PARTS), level, windows) else 1


def _by_number(words):
    """The numbered tests of the Linux half, chosen by number."""
    if places.ON_WINDOWS:
        return _on_linux(words)
    if words == ["short"]:
        numbers = testing.SHORT
    elif words[0] == "from":
        numbers = [number for number in testing.ALL if number >= int(words[1])]
    elif words[0] == "numbers":
        # (what run_parts asks for: the suite `once`, plainly, or `fourways`; then the numbers)
        if words[1] == "once":
            os.environ["WAYS"] = "plain"
        numbers = [int(word) for word in words[2:]]
    else:
        numbers = [int(word) for word in words[1:]]
    everything = sorted(set(numbers) | {1}) == testing.ALL
    return 0 if testing.run_numbered(numbers, every_test_was_asked=everything) else 1


def _on_linux(words):
    """Windows: this command belongs to the Linux half - run it inside WSL."""
    need_wsl()
    return run(wsl_command(Path(__file__).resolve(), *words), keyboard=True)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
