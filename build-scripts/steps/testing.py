"""
THE TESTS: what test.py (at the top of the repository) runs. Its top says how to start them; this
file says what they are made of.

THE NUMBERED TESTS are the Linux half. Each is a bash script of compiler/tests, debugger/tests or
tests/ (the scripts say at their top what they check), started here with the VM, the compiler and
the library that were just built:

      1  the VM and the compiler build                         (development.build)
      2  the standard library compiles with no error
      3  the suite compiles (one project; not run)
      4  frontend: reading and parsing source                  compiler/tests/run.sh
      5  backend: types, checks, the error messages            compiler/tests/backend.sh
      6  helps: the fix every error message proposes compiles  compiler/tests/helps.sh
      7  code generation: small programs compiled, run, output compared     compiler/tests/codegen.sh
      8  THE SUITE (tests/suite): its one program built twice and RUN, four ways   compiler/tests/suite_runner.sh
      9  kind check: the program of 8 on a VM that checks every value's kind   (needs 8)   compiler/tests/kindcheck.sh
     10  kind check of the -O build                                             (needs 8)
     11  the repository's programs: benchmark/kostya and examples/             compiler/tests/programs.sh
     12  driver: the command line, projects, the build cache   compiler/tests/driver.sh
     13  self-hosting: the compiler compiles itself, twice, to the same bytes  compiler/tests/selfhost.sh
     14  the editor's files: what the CLion plugin reads       compiler/tests/ide.sh
     15  the native interface: Sharp calling C++               compiler/tests/sni.sh
     16  the debugger: sdb is built and driven by a Sharp program             debugger/tests/run.sh
     17  the ARM JIT: the VM built for ARM 64 and 32, the -O program of 8 run on it under qemu
         (needs 8; skipped where the cross compilers or qemu are not installed)   compiler/tests/arm_suite.sh
     18  collector stress: the programs of 8 with a collection every 40 objects   (needs 8)   compiler/tests/gc_stress.sh
     19  the accessors of an object cost what a field read by hand costs: their machine code
         read back with objdump, x64 and ARM 64                tests/vm/accessor_shape.sh
     20  THE CHAIN: the published compiler that build-scripts/seed.txt pins builds these sources,
         three generations, the last two the same bytes        steps/chain.py
     21  backwards compatibility: the programs frozen at each release (tests/compatibility)
         still compile and print the same                      compiler/tests/compatibility.sh
     22  annotation stress: a generated program of 5000 classes with annotations on every class,
         field and function - each read back as written; compile time, start-up time and memory
         printed beside the same program without annotations   tests/stress/annotations/run.sh
     24  proof check: the -O program of 8 with the x64 machine code checking every element the optimizer proved
         (SHARP_X64_UNCHECKED=check: a wrong proof is a crash)   (needs 8)   compiler/tests/proof_check.sh
     25  the documentation's examples: every example a page shows (examples/docs), run as its page says   test.py examples
     26  every function optimized: the -O program of 8 with every function in the optimizing compiler's code from its
         second call on (SHARP_OPTIMIZE=all: a fault in that code shows every time, not in one run of ten)
         (needs 8)   compiler/tests/optimized_all.sh
     23  the ARM smoke: the JIT, the language, maths and the native areas under qemu on ARM 64 and 32, in fast
         mode - a few minutes (needs 8; 17 does not start when this one fails)   compiler/tests/arm_suite.sh

SIDE BY SIDE: the tests run at the same time, and inside each test many compiles and programs do. How many is
decided from the FREE memory (capacity.py: about 600 MB a compile; the run prints `running 2 tests at once, 3 jobs
inside each: 3.1 GB free`). These two are CAPS - never exceeded, never below 1:
    TEST_JOBS=<n>     compiles and programs at once inside a test
    TEST_GROUPS=<n>   tests at once                                  (1 = one after the other)
7, 8, 9, 10, 24, 26, 23, 17 and 18 always run one after the other: they run the suite's program (two runs of it
at once spoil each other's files), and 9, 10, 24, 26, 17 and 18 use what 8 built. (3 and 13 only compile the
suite, each in a copy of its folder.) What each test printed: ~/sharp_work/out/test_logs/<number>.txt

TEST 8, THE SUITE, builds the one program of tests/suite twice and runs it four ways:
    plain         compiled normally,   run with the machine-code compiler (the JIT)
    plain-nojit   compiled normally,   run by the interpreter alone
    O             compiled with -O,    run with the JIT
    O-nojit       compiled with -O,    run by the interpreter alone
A bug in the optimizer shows as a test that passes plain and fails with O; a bug in the JIT as one
that passes with -nojit only. A run that crashes is run again one top-level group at a time, which
names the group.   WAYS="plain" python3 test.py only 8   runs one way.
What each way printed: ~/sharp_work/out/suite_runner/<way>/run.txt     (tests/suite/README.md: writing a test)

THE PARTS (compiler, library, vm, debugger, tools, programs) are how test.py speaks of them: each
is some numbered tests, and for three of them a Windows half (PARTS below).
"""
import os
import re
import shutil
import sys
import time
from concurrent.futures import ThreadPoolExecutor

from . import capacity, compiler, development, places, plugin, sources, suite, vm
from .shell import (errors_in, fail, git_bash, has_line, last_lines, output_of, read, run, run_and_keep, say,
                    show_errors, wsl_command)
test_jobs = capacity.test_jobs          # (what decides how many run at once: capacity.py, in one place)

TEST_SCRIPT = places.REPO / "test.py"
BUILD_SCRIPT = places.SCRIPTS / "build.py"
T = places.REPO / "compiler" / "tests"
W = places.WORK
LOGS = places.REPO / "build" / "test"           # what test.py keeps of a run (the Windows side reads it too)

SHORT = [1, 2, 4, 5, 12, 14, 15, 16, 20, 21]    # after any ordinary change, and what a release runs
ALL = list(range(1, 26))
ARM_SMOKE = ["suite.jit", "suite.language", "suite.library.math", "suite.library.compress", "suite.library.crypto2.hashes",
             "suite.library.image.decode", "suite.library.text.patterns", "suite.library.data.json",
             "suite.library.basics.serialization"]    # test 23: the JIT, the language and the native areas, in fast mode


def numbered_tests_list():
    """The list of the numbered tests, as the top of this file has it (for `test.py numbers`)."""
    lines = __doc__.splitlines()
    first = next(index for index, line in enumerate(lines) if line.lstrip().startswith("1  "))
    last = next(index for index, line in enumerate(lines) if line.startswith("SIDE BY SIDE"))
    return "\n".join(lines[first:last]).rstrip()
ONE_AFTER_THE_OTHER = [7, 8, 9, 10, 24, 26, 23, 17, 18, 22]     # they run the suite's program, or use what 8 built; 22 measures time; 23 before 17
ALL_WAYS = "plain plain-nojit O O-nojit"


# ---------------------------------------------------------------------------------------------
# the numbered tests. Each returns (passed, what to print).
# ---------------------------------------------------------------------------------------------

def _script(script, *arguments, show, env=None):
    """A test that is one bash script: it passes when the script's exit code is 0; its last `show` lines are the report."""
    def test():
        said = output_of(["bash", script, *arguments], env=env)
        return said.ok, "\n".join(last_lines(said.text, show))
    return test


def _kernel_rule():
    """
    THE KERNEL RULE: the standard library talks to the VM in one place, stdlib/platform/kernel. No `asm` block and no
    `int 0x..` anywhere else, and every interrupt the kernel names is one of the VM's (runtime/interrupts/vm_interrupt_flag.h).
    Returns the problems, one line each.
    """
    problems = []
    flags = set()
    header = places.REPO / "runtime" / "interrupts" / "vm_interrupt_flag.h"
    if header.exists():
        flags = {int(n, 16) for n in re.findall(r"=\s*(0x[0-9a-fA-F]+)", read(header))}
    for path in sorted(places.STDLIB.rglob("*.sharp")):
        inside = "/platform/kernel/" in path.as_posix()
        text = re.sub(r"/\*.*?\*/", " ", read(path), flags=re.S)
        text = re.sub(r"//[^\n]*", " ", text)
        name = path.relative_to(places.STDLIB).as_posix()
        if not inside:
            if re.search(r"\basm\s*\{", text):
                problems.append("%s: an `asm` block outside platform/kernel" % name)
            elif re.search(r"\bint\s+0x[0-9a-fA-F]+", text):
                problems.append("%s: `int 0x..` outside platform/kernel" % name)
        elif flags:
            for number in re.findall(r"\bint\s+(0x[0-9a-fA-F]+)", text):
                if int(number, 16) not in flags:
                    problems.append("%s: `int %s` is no interrupt of the VM (vm_interrupt_flag.h)" % (name, number))
    return problems


def _library_compiles():
    log = W / "out" / "boot" / "lib.txt"
    library = compiler.source_files(places.STDLIB, tests_too=True)
    run([places.VM, places.COMPILER, "-c", *library, "-timings"], log=log, seconds=600)
    said = read(log)
    errors, reached_end = errors_in(said), has_line(said, "analysis complete")
    report = ["library: %d error(s), reached the end: %s   (whole output: %s)" % (errors, "yes" if reached_end else "no", log)]
    passed = errors == 0 and reached_end
    kernel_problems = _kernel_rule()
    if kernel_problems:
        report += ["the kernel rule (asm only in stdlib/platform/kernel):"] + ["    " + line for line in kernel_problems[:20]]
        passed = False
    # the compiler's own self-check: no expression of the library may be left without a type and without a message
    if not has_line(said, "unknown: 0 "):
        report.append("library: expressions without a type and without a message (the 'unknown:' line must say 0)")
        passed = False
    if errors or not reached_end:
        # the kinds of error, most frequent first (the names in `...` taken out, so that the same mistake counts as one)
        kinds = {}
        for line in said.splitlines():
            if line.startswith("error"):
                kind = re.sub(r"`[^`]*`", "X", line)
                kinds[kind] = kinds.get(kind, 0) + 1
        report += ["%7d %s" % (count, kind) for kind, count in sorted(kinds.items(), key=lambda item: -item[1])[:15]]
        report += last_lines(said, 4)
    return passed, "\n".join(report)


def _suite_compiles():
    # (in a copy of its folder: test 8 builds the suite in WORK/suite at the same time)
    check = W / "out" / "boot" / "suite_check"
    check.mkdir(parents=True, exist_ok=True)
    run(["rsync", "-a", "--delete", "--exclude", "/build", "%s/" % places.SUITE, "%s/" % check])
    log = W / "out" / "boot" / "suite_check.txt"
    compile_it = [places.VM, places.COMPILER, "-P", check, "-c", "-tests", "-stdlib", places.STDLIB]
    run(compile_it, log=log, seconds=1200)
    said = read(log)
    report = []
    # A VM crash (SIGSEGV) while compiling is a FAILURE. The suite is compiled once more, so the
    # report says whether the crash comes back - but it counts as failing either way.
    crashes = 0
    if not has_line(said, "analysis complete") and not has_line(said, "error") and ("SIGSEGV" in said or "Unhandled exception" in said):
        crashes = 1
        shutil.copyfile(log, str(log) + ".crash")
        run(compile_it, log=str(log) + ".again", seconds=1200)
        again = "passed" if has_line(read(str(log) + ".again"), "analysis complete") else "FAILED again"
        report.append("VM CRASH while compiling the suite (output kept: %s.crash); compiled again: %s" % (log, again))
    errors, reached_end = errors_in(said), has_line(said, "analysis complete")
    if errors or not reached_end:
        lines = said.splitlines()
        shown, keep_until = [], -1
        for index, line in enumerate(lines):
            if line.startswith("error"):
                keep_until = index + 6
            if index <= keep_until and len(shown) < 40:
                shown.append(line[:220])
        report += shown + last_lines(said, 2, 200)
    report.append("the suite: %d error(s), reached the end: %s, vm crashes: %d   (whole output: %s)"
                  % (errors, "yes" if reached_end else "no", crashes, log))
    return errors == 0 and reached_end and crashes == 0, "\n".join(report)


def _collector_stress():
    script = T / "gc_stress.sh"
    runner = W / "out" / "suite_runner"
    with_jit = output_of(["bash", script, runner / "plain", runner / "O"])
    without = output_of(["bash", script, runner / "O"], env={"VM_OPTIONS": "-nojit"})
    report = last_lines(with_jit.text, 60) + last_lines(without.text.replace("collector stress, O ", "collector stress, O -nojit "), 40)
    return with_jit.ok and without.ok, "\n".join(report)


def _doc_examples():
    # (the build is step 1's: building again here would replace the compiler under the tests running beside this one)
    said = output_of([sys.executable, TEST_SCRIPT, "examples"], env={"SHARP_ALREADY_BUILT": "1"})
    return said.ok, "\n".join(last_lines(said.text, 40))


def _the_chain():
    said = output_of([sys.executable, BUILD_SCRIPT, "chain"])
    return said.ok, "\n".join(last_lines(said.text, 40))


def _ways():
    return os.environ.get("WAYS") or ALL_WAYS


def _tests():
    """Number -> (the lines that head its report, the test). Made when a run starts: test 8 reads WAYS."""
    suite_runner = W / "out" / "suite_runner"
    kind_check = {"TC": W / "sharp_tc_dev" / "sharp", "SUITE": places.SUITE}
    return {
        2: (["the standard library (0 errors, and the compile reaches its end)"], _library_compiles),
        3: (["the suite compiles (tests/suite, one project of tests, with the library; -c -tests: not written, not run)"], _suite_compiles),
        4: (["frontend"], _script(T / "run.sh", show=12)),
        5: (["backend"], _script(T / "backend.sh", show=30)),
        6: (["helps (the text every tested help proposes, pasted in, must compile)"],
            _script(T / "helps.sh", show=20, env={"WORK": W / "out" / "helps"})),
        7: (["code generation (programs compiled and RUN, with the JIT and with -nojit, compared with the output they",
             "   must print; a program that must be refused gives its error; every program once more with -O)"],
            _script(T / "codegen.sh", show=20)),
        8: (["the suite, its one program built (plain and -O) and run: %s" % _ways()],
            _script(T / "suite_runner.sh", show=100, env={"OUT": suite_runner, "SUITE": places.SUITE, "CONFIGURATIONS": _ways()})),
        9: (["kind check (the program test 8 built, run on a VM built with -DSHARP_TYPE_CHECK: no report allowed)"],
            _script(T / "kindcheck.sh", suite_runner / "plain", show=40, env=kind_check)),
        10: (["kind check of the -O build (the optimizer must not make a value read as the wrong kind either)"],
             _script(T / "kindcheck.sh", suite_runner / "O", show=40, env=kind_check)),
        11: (["the repository's programs (benchmark/kostya, examples/): the same output plain and with -O, JIT and -nojit"],
             _script(T / "programs.sh", show=20)),
        12: (["driver (the command line, the output file and exit code, projects and settings.json, the build cache,",
              "   compilers started side by side)"],
             _script(T / "driver.sh", show=20)),
        13: (["self-hosting (the compiler compiles itself: the second and third generation are the same bytes, also on",
              "   4 threads and with -O; the second generation then passes the library, the frontend and backend tests, and",
              "   builds the suite to the same bytes as the first)"],
             _script(T / "selfhost.sh", show=40, env={"SOURCES": W / "src" / "compiler", "SUITE": places.SUITE})),
        14: (["the editor's files (what -ide writes for the CLion plugin: diagnostics, declarations, types, bodies)"],
             _script(T / "ide.sh", show=20)),
        15: (["the native interface (Sharp calls C++ built from the files -sni writes)"], _script(T / "sni.sh", show=20)),
        16: (["the debugger (sdb is built from the VM's sources and debugger, then started on small programs",
              "   by a Sharp program that types commands and reads the answers)"],
             _script(places.REPO / "debugger" / "tests" / "run.sh", show=20)),
        17: (["the ARM JIT (the VM built for ARM 64 and 32 bit; the suite's -O program run on it under qemu)"],
             _script(T / "arm_suite.sh", show=60)),
        23: (["the ARM smoke (the same, only the groups of ARM_SMOKE in testing.py, in fast mode: a few minutes)"],
             _script(T / "arm_suite.sh", *ARM_SMOKE, show=40, env={"SHARP_TEST_FAST": "1"})),
        24: (["proof check (the -O program test 8 built, its machine code checking every element the optimizer proved:",
              "   a wrong proof is a crash)"],
             _script(T / "proof_check.sh", suite_runner / "O", show=40)),
        26: (["every function optimized (the -O program test 8 built, every function in the optimizing compiler's code",
              "   from its second call on: a fault in that code shows every time)"],
             _script(T / "optimized_all.sh", suite_runner / "O", show=40)),
        18: (["collector stress (the programs test 8 built, with a collection after every 40 new objects:",
              "   an object the collector does not find is freed while in use, and shows at once)"], _collector_stress),
        19: (["the accessors of an object (runtime/memory/sharp_object.h): no call, no branch, only the loads and",
              "   stores the layout needs - read back from their machine code"],
             _script(places.REPO / "tests" / "vm" / "accessor_shape.sh", show=40)),
        20: (["the chain (the pinned compiler builds these sources: build-scripts/seed.txt, steps/chain.py)"], _the_chain),
        21: (["backwards compatibility (the programs frozen at each release still compile and print the same)"],
             _script(T / "compatibility.sh", show=40)),
        25: (["the documentation's examples (examples/docs: every example a page shows, run as the page says; the copies on",
              "   the pages the same as the files)"], _doc_examples),
        22: (["annotation stress (5000 generated classes, every annotation read back; compile, start-up and memory",
              "   beside the same program without annotations)"],
             _script(places.REPO / "tests" / "stress" / "annotations" / "run.sh", show=12)),
    }


def run_numbered(numbers, every_test_was_asked=False):
    """
    THE LINUX HALF: builds the VM and the compiler (test 1), then runs the tests named, side by side.

    THE LAST LINE says how it went:
        TESTS: PASS                       every test ran and passed
        TESTS: PASS (tests 1 2 4 ...)     the ones named ran and passed - the others were not run
        TESTS: FAIL                       the test above it that reports failures names what failed
    Returns True when everything passed.
    """
    say("== [1] the VM and the compiler build")
    if not development.build():
        say("TESTS: FAIL (the build failed)")
        return False
    # every test script reads these
    os.environ.update({"SHARP": str(places.VM), "COMPILER": str(places.COMPILER), "LIBRARY": str(places.STDLIB),
                       "TEST_JOBS": str(test_jobs())})
    tests = _tests()
    wanted = sorted(number for number in set(numbers) if number in tests)
    in_a_row = [number for number in ONE_AFTER_THE_OTHER if number in wanted]
    side_by_side = [number for number in wanted if number not in ONE_AFTER_THE_OTHER]
    logs = W / "out" / "test_logs"
    shutil.rmtree(logs, ignore_errors=True)
    logs.mkdir(parents=True)
    at_once = capacity.test_groups()
    say("== running tests: %s" % " ".join(str(number) for number in side_by_side + in_a_row))
    say("== " + capacity.describe(at_once, int(os.environ["TEST_JOBS"])))

    results = {}
    started = time.time()

    def run_one(number):
        heading, test = tests[number]
        began = time.time()
        passed, report = test()
        text = "\n".join(["== [%d] %s" % (number, heading[0]), *heading[1:], report])
        (logs / ("%d.txt" % number)).write_text(text + "\n", encoding="utf-8")
        results[number] = (passed, text)
        say("   finished test %d in %d s" % (number, time.time() - began))

    def run_in_a_row():
        for number in in_a_row:
            if number == 17 and 23 in results and not results[23][0]:
                # (the whole suite under qemu is hours: it does not start when the ARM smoke before it failed)
                results[17] = (False, "== [17] the ARM JIT: not started, the ARM smoke (23) failed")
                say("   test 17 not started: the ARM smoke (23) failed")
                continue
            run_one(number)

    with ThreadPoolExecutor(max_workers=at_once) as pool:
        if in_a_row:
            pool.submit(run_in_a_row)
        for number in side_by_side:
            pool.submit(run_one, number)

    # the reports come out in number order
    everything_passed = True
    for number in wanted:
        passed, text = results.get(number, (False, "== [%d] did not run (the test itself broke)" % number))
        say(text)
        if not passed:
            everything_passed = False
            say("   TEST %d FAILED   (its whole report: %s/%d.txt)" % (number, logs, number))
    say("all of it took %d s" % (time.time() - started))
    if not everything_passed:
        say("TESTS: FAIL")
    elif every_test_was_asked:
        say("TESTS: PASS")
    else:
        say("TESTS: PASS (tests %s) - the others were not run" % " ".join(str(number) for number in [1] + wanted))
    return everything_passed


# ---------------------------------------------------------------------------------------------
# the parts
# ---------------------------------------------------------------------------------------------

class Part:
    def __init__(self, quick, full, windows="", own=False):
        # own=True: a part that is not made of numbered tests (hone: its own suite, run by run_hone on whichever side this is)
        self.quick, self.full, self.windows, self.own = quick, full, windows, own

    def numbers(self, level):
        return self.full if level == "full" else self.quick


# the numbered tests behind each part (test 1, the build, always runs), and its Windows half
PARTS = {
    "compiler": Part([4, 5, 20], [4, 5, 6, 7, 13, 20]),
    "library":  Part([2], [2, 3, 8]),
    "vm":       Part([8, 15, 19], [8, 9, 10, 24, 26, 15, 23, 17, 18, 19, 22], windows="the suite on the Windows VM"),
    "debugger": Part([16], [16], windows="sdb on Windows"),
    "tools":    Part([12, 14], [12, 14], windows="the CLion plugin's tests"),
    "programs": Part([11, 21], [11, 21, 25]),
    "hone":     Part([], [], own=True),     # the package manager's own suite (hone/tests): run_hone, no WSL needed
}

PARTS_LIST = """THE FOUR TIERS (doc/TESTING.md has the page, with the measured times)
  A pinpoint   test.py try <file> | suite <group> | hone <group>      seconds to two minutes
  B check      test.py check                                          changed files -> groups + smoke, fast: minutes
  C push       test.py check --all-groups --both                      the whole suite, fast mode, both VMs
  D nightly    test.py nightly  (= full)                              everything below, full: HOURS

part        quick                                          full adds
compiler    frontend, backend, the chain         2 min     helps, code generation, self-hosting
library     the library compiles                 1 min     the suite compiles; the suite 4 ways
vm          the suite once, calls to C++,                  the suite 4 ways, kind checks,           + Windows: the suite
            the accessors' machine code                    collector stress, the ARM JIT
debugger    sdb's tests                          1 min                                              + Windows: sdb's tests, 3 min
tools       the command line, the editor's files 1 min                                              + Windows: the plugin's tests, 2 min
programs    examples, benchmarks, compatibility  1 min
hone        the package manager's own suite      under 1 min   the same, and once more on the Linux VM (Windows with WSL)
            (hone/tests; no internet needed: its one live group skips itself offline;   test.py hone   runs it alone)

Everything full ("nightly") took 14 minutes on Linux and 8 more for the Windows half on 4 December 2026, before the
suite grew from 11,000 to 16,000 tests; today it is HOURS (the ARM JIT under qemu alone is one to two). Use
test.py check.   Parts run side by side, so a run takes less than the sum.   test.py help   says how to start them."""


def changed_parts():
    """The parts whose files changed since the last commit (git status)."""
    chosen = []

    def add(*parts):
        chosen.extend(part for part in parts if part not in chosen)

    for file in sources.changed_files():
        if file.startswith("runtime/") or file == "CMakeLists.txt":
            add("vm", "debugger")           # (sdb is the VM)
        elif file.startswith("debugger/"):
            add("debugger")
        elif file.startswith("compiler/backend/ide/"):
            add("compiler", "tools")
        elif file.startswith("compiler/"):
            add("compiler", "library")
        elif file.startswith("stdlib/"):
            add("library")
        elif file.startswith("tests/suite/"):
            add("library", "vm")            # (vm: the suite is run)
        elif file.startswith("tools/clion-plugin/"):
            add("tools")
        elif file.startswith("hone/"):
            add("hone")
        elif file.startswith(("examples/", "benchmark/", "tests/compatibility/")):
            add("programs")
    return chosen


def _linux_half(words, log):
    """Runs test.py's Linux half (inside WSL when this is Windows), shown as it comes and kept in `log`."""
    command = wsl_command(TEST_SCRIPT, *words) if places.ON_WINDOWS else [sys.executable, TEST_SCRIPT, *words]
    return run_and_keep(command, log)


def _in_git_bash(script, env):
    """Windows: a bash test script, run by the bash of Git for Windows. Returns an Output."""
    return output_of([git_bash(), "--login", script.as_posix()], env=dict(env, CHERE_INVOKING="1"))


def _windows_half(part):
    """The Windows half of one part. Returns "PASS" or "FAIL   see <log>"."""
    say("", "======== Windows: %s" % PARTS[part].windows)
    handed_over = {"COMPILER": (LOGS / "sharpc").as_posix()}       # the compiler just built in WSL
    if part == "vm":
        vm.build_vm()
        log, said = LOGS / "windows_suite.txt", _in_git_bash(T / "windows_suite.sh", handed_over)
        passed = "WINDOWS SUITE: PASS" in said.text
    elif part == "debugger":
        vm.build_sdb()
        log, said = LOGS / "windows_sdb.txt", _in_git_bash(places.REPO / "debugger" / "tests" / "run_windows.sh", handed_over)
        passed = "WINDOWS SDB TESTS: PASS" in said.text
    else:
        return "PASS" if plugin.build(with_tests=True) else "FAIL   see what it printed above"
    log.write_text(said.text, encoding="utf-8")
    say(*last_lines(said.text, 12))
    return "PASS" if passed else "FAIL   see %s" % log


def run_parts(chosen, level, with_windows):
    """
    The parts named, quick or full: the Linux half in one run of the numbered tests, then the
    Windows half of each part that has one. Prints a line for each part and ALL TESTS: PASS or FAIL.
    Returns True when everything passed.
    """
    LOGS.mkdir(parents=True, exist_ok=True)
    numbers = sorted({number for part in chosen for number in PARTS[part].numbers(level)})
    # (the suite is run once, plainly, for a quick look at the VM; a full part wants it four ways)
    suite_once = level != "full"
    began = time.time()
    say("testing: %s   (%s%s)" % (" ".join(chosen), level, ", with the Windows half" if with_windows else ""), "")
    if numbers:
        say("======== Linux: build, then tests %s" % " ".join(str(number) for number in numbers))
        linux = _linux_half(["numbers", "once" if suite_once else "fourways", *[str(number) for number in numbers]], LOGS / "linux.txt")
        linux_passed = has_line(linux.text, "TESTS: PASS")
        failed_numbers = [int(number) for number in re.findall(r"TEST (\d+) FAILED", linux.text)]
    else:       # (only parts of their own, hone: nothing of the Linux half to run, and no build of the VM and the compiler)
        linux_passed, failed_numbers = True, []

    # ---- hone's own suite: on the side this runs on, and in a full run on Windows once more on the Linux VM (inside WSL)
    hone_said = None
    if "hone" in chosen:
        say("", "======== hone: its own suite%s" % (" (here)" if places.ON_WINDOWS and level == "full" else ""))
        hone_here = run_hone([], quiet=True)
        hone_said = "PASS" if hone_here else "FAIL   see %s" % (LOGS / "hone.txt")
        if places.ON_WINDOWS and level == "full":
            say("", "======== hone: its own suite on the Linux VM (WSL)")
            on_linux = _linux_half(["hone"], LOGS / "hone_linux.txt")
            if has_line(on_linux.text, "HONE: PASS"):
                if hone_here:
                    hone_said = "PASS   (Windows and Linux)"
            else:
                hone_said = ("FAIL   Linux VM: see %s" % (LOGS / "hone_linux.txt")) if hone_here else hone_said + ";  Linux VM: see %s" % (LOGS / "hone_linux.txt")

    windows_said = {}
    if with_windows:
        for part in chosen:
            if not PARTS[part].windows:
                continue
            if not places.ON_WINDOWS:
                windows_said[part] = "not run (start this on Windows)"
                continue
            run(wsl_command(TEST_SCRIPT, "hand-over-compiler"), log=LOGS / "hand_over.txt")
            windows_said[part] = _windows_half(part)

    # ---- the result, part by part
    seconds = int(time.time() - began)
    say("", "======== RESULT   (%d min %d s)" % (seconds // 60, seconds % 60))
    everything_passed = True
    for part in PARTS:
        if part not in chosen:
            say("%-10s not run" % part)
            continue
        if part == "hone":
            say("%-10s %s" % (part, hone_said))
            if hone_said.startswith("FAIL"):
                everything_passed = False
                say("           again:  test.py hone     one group:  test.py hone hone.install")
            continue
        result = "PASS"
        if not linux_passed:
            failed = [number for number in PARTS[part].numbers(level) if number in failed_numbers]
            if failed:
                result = "FAIL   Linux, test %s: see %s" % (" ".join(str(number) for number in failed), LOGS / "linux.txt")
            elif not failed_numbers:        # (no test named: the build itself failed, and nothing after it ran)
                result = "FAIL   Linux (the build): see %s" % (LOGS / "linux.txt")
        on_windows = windows_said.get(part)
        if on_windows == "PASS":
            result = "PASS   (Linux and Windows)" if result == "PASS" else result
        elif on_windows and on_windows.startswith("FAIL"):
            windows_failure = "Windows: " + on_windows[len("FAIL   "):]
            result = "FAIL   " + windows_failure if result == "PASS" else result + ";  " + windows_failure
        elif on_windows:
            result += "   Windows half: " + on_windows
        elif PARTS[part].windows and result == "PASS":
            result = "PASS   (Linux only)"
        say("%-10s %s" % (part, result))
        if result.startswith("FAIL"):
            everything_passed = False
            say("           again:  test.py %s%s     one group of the suite:  test.py suite <group>" % (part, " full" if level == "full" else ""))
    if level == "quick":
        say("(the quick version: test.py full runs all of each part)")
    say("ALL TESTS: PASS" if everything_passed else "ALL TESTS: FAIL")
    return everything_passed


def hand_over_compiler():
    """
    Linux: copies the compiler just built to where the Windows half of the tests takes it from
    (build/test/sharpc): the compiler is a Sharp program, the same file runs on both VMs.
    """
    if not places.COMPILER.exists():
        fail("no compiler at %s: run  python3 build-scripts/build.py  first" % places.COMPILER)
    LOGS.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(places.COMPILER, LOGS / "sharpc")
    say("handed over: %s" % (LOGS / "sharpc"))


# ---------------------------------------------------------------------------------------------
# the suite alone, and one program
# ---------------------------------------------------------------------------------------------

def _build_quietly():
    """The VM and the compiler, built without a word unless it fails. (The VM too: a run that tries a change to the VM must not run on the VM of before it.)"""
    log = W / "out" / "try_build.txt"
    log.parent.mkdir(parents=True, exist_ok=True)
    if run([sys.executable, BUILD_SCRIPT], log=log) != 0:
        say(*last_lines(read(log), 20))
        fail("the VM or the compiler does not build")


def _suite_seconds():
    """How long one run of the suite's program may take before it is killed (SUITE_SECONDS=<n> changes it)."""
    return int(os.environ.get("SUITE_SECONDS") or 3600)


def suite_once(optimized, groups, program_options=(), without_library=False):
    """
    Linux: THE SUITE, ONCE - its one program (a tests build) and the isolated programs beside it,
    built with the VM, the compiler and the library of the repository as they are now, and run.
    groups: run only these groups and the groups inside them. Its last line is `exit <the program's exit code>`.
    without_library (`test.py suite language`): the program is built WITHOUT tests/suite/library - the language,
    classes, functions, jit ... groups alone, 20 % of the lines - for iterating on the language; the library's
    groups are what guards the library and run in the full suite.
    """
    _build_quietly()
    project, out = places.REPO / "tests" / "suite", W / "out" / ("suite_language" if without_library else "suite_once")
    out.mkdir(parents=True, exist_ok=True)
    options = ["-O"] if optimized else []
    if without_library:
        options = [*options, "-ignoredir", str(project / "library")]
    built = suite.build(project, out / "suite", out / "compile.txt",
                        [places.VM, places.COMPILER, "-P", project, "-j", "1", "-stdlib", places.STDLIB, *options])
    say(*built.text.splitlines())
    if not built.ok:
        fail("DID NOT COMPILE")
    warnings = sum(1 for line in read(out / "compile.txt").splitlines() if line.startswith("warning"))
    say("built: %s/suite, %d warning(s) (what the compiler printed: %s/compile.txt), and beside it: %s"
        % (out, warnings, out, " ".join(sorted(path.name for path in out.glob("isolated_*")))))
    only = [word for group in groups for word in ("-test-only", group)]
    code = run([places.VM, out / "suite", *only, *program_options], cwd=project, seconds=_suite_seconds())
    say("exit %d" % code)


def run_suite(optimized, groups, with_windows, program_options=(), without_library=False):
    """`test.py suite [groups] [O] [language] [windows]`: the suite once on Linux, then on the Windows VM when asked. Returns True when it passed."""
    LOGS.mkdir(parents=True, exist_ok=True)
    words = ["suite-once", *(["O"] if optimized else []), *(["language"] if without_library else []), *groups, "--", *program_options]
    linux = _linux_half(words, LOGS / "suite.txt")
    # (a pass: the program's exit code 0, and its last line says all passed)
    passed = has_line(linux.text, "exit 0") and re.search(r"(?m)^all \d+ tests passed", linux.text) is not None
    if with_windows and not places.ON_WINDOWS:
        say("(the Windows VM: not run - start this on Windows)")
    elif with_windows:
        say("== on the Windows VM")
        vm.build_vm()
        if run(wsl_command(TEST_SCRIPT, "hand-over-compiler"), log=LOGS / "hand_over.txt") != 0:
            fail("the compiler could not be handed over to Windows")
        project, out = places.REPO / "tests" / "suite", LOGS / "suite_windows"
        out.mkdir(parents=True, exist_ok=True)
        options = ["-O"] if optimized else []
        built = suite.build(project, out / "suite", out / "compile.txt",
                            [places.WINDOWS_VM, LOGS / "sharpc", "-P", project, "-j", "1", "-stdlib", places.LIBRARY_SOURCE, *options])
        if built.ok:
            ran = suite.run_way("the suite on the Windows VM", project, out / "run.txt", 900, [places.WINDOWS_VM, out / "suite"], groups)
            say(*ran.text.splitlines())
            passed = passed and ran.ok
        else:
            say(*built.text.splitlines(), "the suite: DID NOT COMPILE on Windows")
            passed = False
    say("SUITE: PASS" if passed else "SUITE: FAIL")
    return passed


def try_program(words):
    """
    Linux: compiles one Sharp file - or one PROJECT folder - with the compiler and the library as
    they are now, and runs it.

        try <file.sharp> [the program's arguments...]
        try <project folder> [compiler options...] [-- the program's arguments...]
            a folder is built as a project (sharpc -P): `try shop -tests` builds and runs its tests
        try -O <file.sharp> ...
            what starts with - before the file or folder is a compiler option

    The path is taken from the top of the repository unless it starts with /.
    """
    words = list(words)
    before = []
    while words and words[0].startswith("-"):
        before.append(words.pop(0))
    if not words:
        say("test.py try [compiler options] <file.sharp> [the program's arguments]   the file's path from the top of the repository")
        return 2
    what = places.REPO / words.pop(0)           # (an absolute path stays what it is)
    if not what.exists():
        say("no file or folder %s" % what)
        return 2
    _build_quietly()
    out = W / "out" / "try"
    out.mkdir(parents=True, exist_ok=True)

    def without_timings(text):
        return [line for line in text.splitlines() if not line.startswith(("time:", "unknown"))][:60]

    if what.is_dir():
        # a project: the compiler's options up to `--`, the program's arguments after it
        options = before + (words[:words.index("--")] if "--" in words else words)
        arguments = words[words.index("--") + 1:] if "--" in words else []
        shutil.rmtree(what / "build" / "outputs", ignore_errors=True)
        log = out / "project.compile.txt"
        run([places.VM, places.COMPILER, "-P", what, "-j", "1", "-stdlib", places.STDLIB, *options], log=log, seconds=300)
        say(*without_timings(read(log)))
        # the program by its exact name (the newest file there could be another program): settings.json's
        # "output" / "output_file", else -o, else the compiler's `out`; `_tests` added for a tests build
        named = re.search(r'"output(?:_file)?" *: *"([^"]*)"', read(what / "settings.json"))
        name = named.group(1) if named else (options[options.index("-o") + 1] if "-o" in options[:-1] else "out")
        if "-tests" in options:
            name += "_tests"
        program = what / "build" / "outputs" / name
        if not program.exists():
            show_errors(read(log), after=8, limit=40, width=200)    # (the errors again: the 60 lines above may be all warnings)
            say("DID NOT COMPILE")
            return 1
        say("built: build/outputs/%s" % name)
        code = run([places.VM, program, *arguments], cwd=what, seconds=150, keyboard=True)
    else:
        program = out / what.stem
        program.unlink(missing_ok=True)
        log = str(program) + ".compile.txt"
        run([places.VM, places.COMPILER, what, "-o", program, "-j", "1", "-L", places.STDLIB, *before], log=log, seconds=300)
        if not program.exists():
            say(*without_timings(read(log)), "DID NOT COMPILE")
            return 1
        code = run([places.VM, program, *words], cwd=out, seconds=150, keyboard=True)
    say("exit %d" % code)
    return 0


# ---------------------------------------------------------------------------------------------
# hone, the package manager: its own suite (hone/tests), on either system
# ---------------------------------------------------------------------------------------------

def _hone_toolchain():
    """
    (the VM, the compiler, the library) that hone's tests are built and run with. Where the repository's own
    build exists (the Linux work folder) that one; otherwise the installed Sharp (Windows: %LOCALAPPDATA%/Sharp,
    Linux: ~/.sharp). The library is always the repository's current one.
    """
    from pathlib import Path
    if places.VM.exists() and places.COMPILER.exists():
        return places.VM, places.COMPILER, places.LIBRARY_SOURCE
    root = places.installed_version_folder()        # the version in use: <install root>/versions/<current>
    vm = places.installed_vm(root)                  # (sharp-vm; a version from before the VM had two programs: sharp)
    if not vm.exists():                             # (the flat layout of a machine not migrated yet keeps the VM in bin/)
        vm = root / "bin" / ("sharp.exe" if places.ON_WINDOWS else "sharp")
    compilers = sorted(path for path in (root / "compiler").glob("sharpc-v*")
                       if "unoptimized" not in path.name and "debug" not in path.name)
    if vm.exists() and compilers:
        return vm, compilers[-1], places.LIBRARY_SOURCE
    fail("no Sharp to build hone with: install Sharp (build-scripts/build.py install) or build the repository first")


def run_hone(groups, quiet=False):
    """
    hone's own suite (hone/tests), built with the compiler and run. `test.py hone [group ...]` shows everything;
    quiet=True (a part of a bigger run) keeps what it printed in build/test/hone.txt and shows its last lines.
    It needs no internet except the one group `hone.live`, which skips itself when GitHub cannot be reached.
    Returns True when every test passed. The last line it prints is `HONE: PASS`, `HONE: FAIL` or `HONE: DID NOT COMPILE`.
    """
    vm, compiler_file, library = _hone_toolchain()
    project = places.REPO / "hone"
    program = project / "build" / "outputs" / "hone_tests"
    if program.exists():
        program.unlink()
    LOGS.mkdir(parents=True, exist_ok=True)
    if not quiet:
        say("== hone: building its tests")
    log = LOGS / "hone_build.txt"
    # (-cacheoff: the Windows and the Linux run share this folder, and a build cache of one is not for the other)
    run([vm, compiler_file, "-P", project, "-stdlib", library, "-tests", "-cacheoff"], log=log, seconds=600)
    if not program.exists():
        show_errors(read(log), after=8, limit=40, width=200)
        say("HONE: DID NOT COMPILE")
        return False
    only = [word for group in groups for word in ("-test-only", group)]
    if quiet:
        run_log = LOGS / "hone.txt"
        code = run([vm, program, *only], cwd=project, seconds=600, log=run_log)
        text = read(run_log)
        failures = [line for line in text.splitlines() if "FAIL" in line]
        say(*(failures[:20] + last_lines(text, 3)))
    else:
        code = run([vm, program, *only], cwd=project, seconds=600)
    say("HONE: PASS" if code == 0 else "HONE: FAIL")
    return code == 0
