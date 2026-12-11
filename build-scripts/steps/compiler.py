"""
THE COMPILER COMPILES ITSELF. It is a Sharp program (compiler/), so a Sharp compiler has to compile
it - and that is ALWAYS THE PIN: the latest snapshot (or release) build-scripts/seed.txt names,
committed with the sources (snapshots/latest/, git LFS; chain.py). Never a compiler that exists on
one machine only: every commit builds from the compiler it carries, so it can always be built again.

    1  the pinned compiler compiles the sources         WORK/out/boot/from_pin/sharpc_boot
                                                        (the new compiler, in the pinned one's code)
    2  that compiles the sources again                  WORK/out/boot/sharpc_boot
                                                        (the new compiler in its own code: what is used)

About 2 seconds each. Generation 2 is what the tests run and what is installed.

  - A build WITH errors changes nothing: fix the error and run again.
  - The pin's zip not on the machine: chain.py takes it from snapshots/latest/ of this commit (or
    downloads a release). Without it nothing is built: `git lfs pull`.
  - USING A NEW LANGUAGE FEATURE in the compiler's own source - or in the standard library, which
    the pinned compiler reads with it - takes two steps, and this build enforces them: first add the
    feature without using it there, take a snapshot (`build.py snapshot <next>`: the pin moves to
    it), then use it. Until then generation 1 says what the pinned compiler cannot read.

    build()                 the day-to-day build:  pin + sources  ->  1  ->  2  =  WORK/out/boot/sharpc_boot
    build_for_install()     the compiler a development build or a snapshot installs
    (the three compilers of a release: release_compilers.py)
"""
import re
import shutil
import zipfile

from . import places
from .shell import (errors_in, fail, machine_memory_mb, newest, read, run, say, show_errors, show_last_lines,
                    version_line)


def memory_options():
    """
    THE MEMORY THE COMPILER GETS. Compiling itself, it takes about 450 MB of the VM's memory
    (measured on x64 and on 32-bit ARM). The VM's own ceiling is a quarter of the machine's memory:
    too little on a small machine - a Pi with 1 GB stopped at 235 MB. Below 2.4 GB the VM is told
    its ceiling here: three quarters of what the machine has.
    """
    machine = machine_memory_mb()
    return ["-mem", "%dmb" % (machine * 3 // 4)] if machine < 2400 else []


def say_if_out_of_memory(compile_output):
    """A compile that ran out of memory says so in the VM's words only ("managed memory: ... kb of ... kb")."""
    lines = [line for line in compile_output.splitlines() if line.startswith("managed memory:")]
    if lines:
        say("THE COMPILER RAN OUT OF MEMORY: %s" % lines[0],
            "    this machine has %d MB; compiling the compiler takes about 450 MB of it." % machine_memory_mb(),
            "    Close other programs or add swap, and run this again.")


def source_files(folder, tests_too=False):
    """Every .sharp file under `folder`, sorted - without the compiler's tests/ unless asked for."""
    files = sorted(folder.rglob("*.sharp"), key=lambda path: path.as_posix())
    if not tests_too:
        files = [path for path in files if "tests" not in path.relative_to(folder).parts[:1]]
    return files


def compile_itself(vm, compiler, output, log, vm_options=None):
    """
    The compiler's sources in the work folder, compiled by `compiler` running on `vm`, into `output`.
    Returns True when the file was written and no line says `error`.

    (From inside the sources' folder, with the files named from there: the names are written into
     the program. And `output` is the name the program carries inside, so each caller writes under
     the same name and moves the file afterwards.)
    """
    folder = places.WORK / "src" / "compiler"
    files = ["./" + path.relative_to(folder).as_posix() for path in source_files(folder)]
    options = memory_options() if vm_options is None else vm_options
    output.unlink(missing_ok=True)
    run([vm, *options, compiler, *files, "-j", "1", "-o", output, "-L", places.STDLIB], cwd=folder, log=log)
    return output.exists() and errors_in(read(log)) == 0


def build():
    """
    The day-to-day build: the pinned compiler compiles the sources, and the compiler that makes
    compiles them again (the top of this file). Prints  errors: N ; built: 1  and the first errors.
    Returns True when the new compiler was built.
    """
    from . import chain         # (here, not at the top: chain.py itself compiles with this file)
    found = chain.pinned()
    if not isinstance(found, chain.Pinned):
        fail("NOTHING WAS BUILT: every build starts from the pinned snapshot (build-scripts/seed.txt), and it cannot be had (above)")
    out = places.COMPILER.parent
    first_folder = out / "from_pin"
    first_folder.mkdir(parents=True, exist_ok=True)
    first = first_folder / "sharpc_boot"
    first.unlink(missing_ok=True)

    # 1. the pinned compiler (on its own VM) - written under the name every generation has, then moved
    first_log = first_folder / "c.txt"
    if not compile_itself(found.vm, found.compiler, places.COMPILER, first_log):
        said = read(first_log)
        say("NOT BUILT: the pinned compiler (%s) cannot compile these sources   (whole output: %s)" % (found.pin.name, first_log))
        show_errors(said)
        if errors_in(said) == 0:
            show_last_lines(said, 5, 190)
        else:
            say("    a mistake in the sources - or they USE something newer than %s: add it first, take a snapshot" % found.pin.name,
                "    (build.py snapshot <next>), then use it (build-scripts/steps/compiler.py says why)")
        say_if_out_of_memory(said)
        places.COMPILER.unlink(missing_ok=True)
        return False
    places.COMPILER.rename(first)

    # 2. the new compiler, compiled by itself: what is used from here on (on the VM of the sources; the
    #    pin's when that one cannot run what the pinned compiler wrote)
    log = out / "c.txt"
    built = compile_itself(places.VM, first, places.COMPILER, log)
    if not built and errors_in(read(log)) == 0:
        built = compile_itself(found.vm, first, places.COMPILER, log)
    said = read(log)
    say("errors: %d ; built: %d   (from %s; the compiler: %s; whole output: %s)"
        % (errors_in(said), places.COMPILER.exists(), found.pin.name, places.COMPILER, log))
    show_errors(said)
    if not built:
        if errors_in(said) == 0:
            show_last_lines(said, 5, 190)       # no error line and no file: show how it ended
        say_if_out_of_memory(said)
        places.COMPILER.unlink(missing_ok=True)
        return False
    say("built: Sharp %s (VM %s)" % (places.language_version(), places.vm_version()))
    return True


# ---------------------------------------------------------------------------------------------
# the compilers that are installed and shipped
# ---------------------------------------------------------------------------------------------

def copy_as_standard_compiler(target, version_said=None):
    """
    THE STANDARD COMPILER is the sources with one line changed: `debug_compiler` false
    (compiler/configuration/build_kind.sharp says what that leaves out). The change is made in a
    copy of the sources: `target`.    version_said: the version that copy's compiler says for itself.
    """
    target.mkdir(parents=True, exist_ok=True)
    run(["rsync", "-a", "--delete", "--exclude", "tests", "%s/" % (places.WORK / "src" / "compiler"), "%s/" % target])
    _change_line(target / "configuration" / "build_kind.sharp",
                 r"(?m)^debug_compiler : decimal = true;", "debug_compiler : decimal = false;")
    if version_said:
        _change_line(target / "configuration" / "configuration.sharp",
                     r'(?m)^program_vers : string = "[^"]*";', 'program_vers : string = "%s";' % version_said)


def _change_line(path, pattern, line):
    text = open(path, encoding="utf-8", newline="").read()
    changed = re.sub(pattern, lambda found: line, text)
    if line not in changed:
        fail("%s: the line to change was not found (%s)" % (path.name, line))
    with open(path, "w", encoding="utf-8", newline="") as file:
        file.write(changed)


def build_for_install(version_said):
    """
    The compiler a development build or a snapshot installs: the standard compiler, saying
    `version_said` ("0.7.1-dev", "0.7.1-snapshot"). Compiled WITHOUT -O: seconds instead of
    minutes - a release's compiler is the faster one. Returns its path.
    """
    made = places.WORK / "out" / "install_dev"
    standard = made / "sources"
    copy_as_standard_compiler(standard, version_said)
    program, log = made / "sharpc", made / "compile.txt"
    program.unlink(missing_ok=True)
    # (from inside its own folder: the name given to -o is written into the file)
    run([places.VM, *memory_options(), places.COMPILER, *source_files(standard, tests_too=True),
         "-o", "sharpc", "-L", places.STDLIB, "-j", "1"], cwd=made, log=log)
    if not program.exists():
        show_errors(read(log), limit=30)
        say_if_out_of_memory(read(log))
        fail("the compiler to install did not build (whole output: %s)" % log)
    said = version_line(places.VM, program)
    if said != "sharpc " + version_said:
        fail("the compiler to install says '%s', not 'sharpc %s'" % (said, version_said))
    return program
