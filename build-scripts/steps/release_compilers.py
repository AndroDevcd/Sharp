"""
BUILDS THE THREE COMPILERS A RELEASE SHIPS, by letting the compiler compile itself, and checks that
they behave the same.   (Linux / WSL; step 3 of a release:  python3 build-scripts/build.py release-compilers)

It starts from the compiler build.py made, and must end "release compilers: OK".

    OUT/plain/sharpc     the compiler compiled by itself WITHOUT the optimizer   (sharpc-unoptimized-v<version>)
    OUT/O/sharpc         the compiler compiled by itself WITH -O                 (sharpc-v<version>)
    OUT/debug/sharpc     the DEBUG compiler, with -O: prints how the compile went and has the options
                         that look inside the compiler                           (sharpc-debug-v<version>)

    OUT = WORK/out/release_build

THE CHECKS, a few minutes:
  1. every program of compiler/tests/backend/fail gets the same messages from the plain and the -O compiler
  2. the suite (tests/suite, one program) is built to the same bytes by both, plain and with -O, and passes
  3. the standard compilers are quiet and the debug one talks (compiler/configuration/build_kind.sharp)
(The full proof is the self-hosting test, 13; this is the quick form.)
"""
import shutil
from concurrent.futures import ThreadPoolExecutor

from . import compiler, places, suite
from .shell import errors_in, output_of, read, run, say

OUT = places.WORK / "out" / "release_build"
KINDS = ["plain", "O", "debug"]

QUIET_PROGRAM = """mod main;
def main(args: string[]) { println("hi"); }
"""


def build():
    """Builds the three and checks them. Returns True when everything is as it must be."""
    shutil.rmtree(OUT, ignore_errors=True)
    for folder in ("plain", "O", "debug", "s1", "s2"):
        (OUT / folder).mkdir(parents=True)
    # the VM, with room: compiling the compiler with -O takes more than its usual ceiling on a small machine
    vm = [places.VM, "-mem", "4gb"]

    standard = OUT / "standard_sources"
    compiler.copy_as_standard_compiler(standard)
    standard_files = compiler.source_files(standard, tests_too=True)
    debug_files = compiler.source_files(places.WORK / "src" / "compiler")

    def compile_kind(kind, files, options):
        # every one writes a file of the same name from inside its own folder: the name given to -o is written into the file
        run([*vm, places.COMPILER, *files, "-o", "sharpc", "-L", places.STDLIB, "-j", "1", *options, "-timings"],
            cwd=OUT / kind, log=OUT / kind / "compile.txt", seconds=1500)

    with ThreadPoolExecutor(max_workers=2) as both:
        both.submit(compile_kind, "plain", standard_files, [])
        both.submit(compile_kind, "O", standard_files, ["-O"])
    # the debug compiler: the sources as they are, with -O. After the other two: three of these at
    # once need more memory than WSL has.
    compile_kind("debug", debug_files, ["-O"])

    for kind in KINDS:
        program, said = OUT / kind / "sharpc", read(OUT / kind / "compile.txt")
        say("%s: %d error(s), %s bytes" % (kind, errors_in(said), program.stat().st_size if program.exists() else "NOT WRITTEN"))
        if not program.exists():
            telling = [line for line in said.splitlines() if line.startswith("error") or "internal" in line]
            say(*telling[:12])
            return False

    problems = _same_messages(vm) + _same_suite(vm) + _quiet_and_talking(vm)
    say("release compilers: OK" if problems == 0 else "release compilers: NOT OK")
    return problems == 0


def _steady(text):
    """A compile's output without what differs from run to run: the timings and the empty lines."""
    return [line for line in text.splitlines()
            if line and not line.startswith(("Executed in", "vm exiting", "time:"))]


def _same_messages(vm):
    """1. Every program that must be refused gets the same messages from both compilers."""
    library = compiler.source_files(places.STDLIB, tests_too=True)
    refused = sorted((places.REPO / "compiler" / "tests" / "backend" / "fail").glob("*.sharp"))
    different = 0
    for program in refused:
        by_plain = _steady(output_of([*vm, OUT / "plain" / "sharpc", "-c", *library, program]).text)
        by_optimized = _steady(output_of([*vm, OUT / "O" / "sharpc", "-c", *library, program]).text)
        if by_plain != by_optimized:
            different += 1
            say("DIFFERENT messages: %s" % program.name)
    say("refused programs: %d compared, %d different" % (len(refused), different))
    return different


def _same_suite(vm):
    """
    2. The suite, built by both compilers in one folder (a copy of the suite's), one after the
    other - so nothing but the compiler differs - and the first one's program run.
    """
    project = OUT / "suite_project"
    project.mkdir()
    run(["rsync", "-a", "--delete", "--exclude", "/build", "%s/" % places.SUITE, "%s/" % project])
    first, second = OUT / "s1" / "suite", OUT / "s2" / "suite"
    different = 0
    for option in ("", "-O"):
        name = "the suite " + (option or "plain")
        way = ["-P", project, "-j", "1", "-stdlib", places.STDLIB] + ([option] if option else [])
        suite.build(project, first, OUT / "s1" / "out.txt", [*vm, OUT / "plain" / "sharpc", *way])
        suite.build(project, second, OUT / "s2" / "out.txt", [*vm, OUT / "O" / "sharpc", *way])
        same_bytes = first.exists() and second.exists() and first.read_bytes() == second.read_bytes()
        verdict = suite.run_way(name, project, OUT / "s1" / ("run%s.txt" % option), 900, [places.VM, first]) if same_bytes else None
        if verdict is None or not verdict.ok:
            different += 1
            how_it_ended = (read(OUT / "s2" / "out.txt").splitlines() or [""])[-1][:120]
            say("DIFFERENT or failing: %s (%s)" % (name, how_it_ended), *(verdict.text.splitlines()[:4] if verdict else []))
        first.unlink(missing_ok=True)
        second.unlink(missing_ok=True)
    say("suite builds: 2 compared (same bytes from both compilers, and the program passes), %d different" % different)
    return different


def _quiet_and_talking(vm):
    """
    3. THE STANDARD COMPILERS ARE QUIET, THE DEBUG ONE TALKS: a good compile prints nothing from the
    standard ones, and they refuse the options that look inside the compiler; the debug compiler
    prints how the compile went and takes them.
    """
    folder = OUT / "s1"
    (folder / "quiet.sharp").write_text(QUIET_PROGRAM)
    library = compiler.source_files(places.STDLIB, tests_too=True)
    program = folder / "quiet"
    problems = 0
    for kind in ("plain", "O"):
        compile_it = [*vm, OUT / kind / "sharpc", *library, "quiet.sharp", "-j", "1"]
        said = _steady(output_of([*compile_it, "-o", "quiet"], cwd=folder).text)
        if said or not program.exists():
            problems += 1
            say("the standard compiler (%s) is not quiet on a good compile: %s" % (kind, " | ".join(said[:3])))
        program.unlink(missing_ok=True)
        if "only in the debug compiler" not in output_of([*compile_it, "-Oreport", "-o", "quiet"], cwd=folder).text:
            problems += 1
            say("the standard compiler (%s) did not refuse -Oreport" % kind)
    talked = output_of([*vm, OUT / "debug" / "sharpc", *library, "quiet.sharp", "-j", "1", "-O", "-Oreport", "-o", "quiet"], cwd=folder).text
    (folder / "debug.txt").write_text(talked)
    if "analysis complete: no errors" not in talked or not any(line.startswith("code generation: ") for line in talked.splitlines()):
        problems += 1
        say("the debug compiler did not print how the compile went: %s" % " | ".join(talked.splitlines()[:3]))
    say("standard / debug: %d problem(s)" % problems)
    return problems
