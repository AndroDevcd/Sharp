"""
THE COMPILER COMPILES ITSELF. It is a Sharp program (compiler/), so a Sharp compiler has to compile
it: the last good build of itself, called THE SEED.

    WORK/out/seed/sharpc_boot             the compiler that compiles the next one
    WORK/out/seed/sharpc_boot.previous    the seed before it (to go back to by hand)

  - After a build with NO errors, the new compiler becomes the seed.
  - A build WITH errors changes nothing: fix the error and run again.
  - No seed yet (a fresh machine, or the work folder was deleted): the first seed is built up from
    THE PIN, the published release or snapshot build-scripts/seed.txt names (chain.py; its zip is
    downloaded from the project's GitHub Releases page when it is not on the machine, and checked
    against the pin's sha256).
    Only when that zip cannot be had: the compiler of the release in releases/ that has the
    sources' version; else the compiler of the Sharp installed on this machine (~/.sharp); else
    the compiler of the newest release in releases/, downloaded when there is none.
  - A change that USES a new language feature inside the compiler's own source needs two builds:
    first add the feature (the seed can compile that), then use it.

    build()                 the day-to-day build:  seed + sources  ->  WORK/out/boot/sharpc_boot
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
    The day-to-day build: the seed compiles the sources. Prints  errors: N ; built: 1  and the
    first errors. Returns True when the new compiler was built (it is then the seed).
    """
    if not places.SEED.exists():
        _first_seed()
    out = places.COMPILER.parent
    out.mkdir(parents=True, exist_ok=True)
    log = out / "c.txt"
    built = compile_itself(places.VM, places.SEED, places.COMPILER, log)
    said = read(log)
    say("errors: %d ; built: %d   (the compiler: %s; whole output: %s)" % (errors_in(said), places.COMPILER.exists(), places.COMPILER, log))
    show_errors(said)
    if not built:
        if errors_in(said) == 0:
            show_last_lines(said, 5, 190)       # no error line and no file: show how it ended
        say_if_out_of_memory(said)
        places.COMPILER.unlink(missing_ok=True)
        return False
    shutil.copyfile(places.SEED, str(places.SEED) + ".previous")
    shutil.copyfile(places.COMPILER, places.SEED)
    say("built: Sharp %s (VM %s)" % (places.language_version(), places.vm_version()))
    return True


def use_as_seed(compiler):
    """This compiler compiles the next one (the seed that was there is kept as .previous)."""
    places.SEED.parent.mkdir(parents=True, exist_ok=True)
    if places.SEED.exists():
        shutil.copyfile(places.SEED, str(places.SEED) + ".previous")
    shutil.copyfile(compiler, places.SEED)


def _first_seed():
    """No seed yet: build it up from the pin, or take it from what else is on the machine (the top of this file)."""
    from . import chain         # (here, not at the top: chain.py itself compiles with this file)
    result = chain.check()
    if result == chain.HOLDS:
        use_as_seed(chain.BUILT_COMPILER)
        say("first seed: built up from the pin")
        return
    if result != chain.NOT_CHECKED:
        fail("no first seed: the pin cannot build these sources (above)")
    say("... so the first seed is looked for the old way: a release in releases/, or the Sharp installed here")

    places.SEED.parent.mkdir(parents=True, exist_ok=True)
    # the release of the version the sources say - not simply the highest number: an abandoned higher
    # number (0.7.0, when the sources went back to the 0.4 line) must not win over the current one
    release = places.RELEASES / ("sharp-%s.zip" % places.language_version())
    # ... else the compiler of the Sharp installed here (a machine that pulled the repository has no
    # releases/): sharpc-v<version>, the standard one (not the -unoptimized or -debug one)
    installed = newest(places.installed_folder().glob("compiler/sharpc-v*"))
    if not release.exists() and installed:
        shutil.copyfile(installed, places.SEED)
        say("first seed: the installed compiler (%s)" % installed)
        return
    if not release.exists():
        # the newest release here - or, on a machine with nothing at all (a fresh clone), downloaded
        release = newest(places.RELEASES.glob("sharp-*.zip")) or chain.fetch_newest_release()
    with zipfile.ZipFile(release) as archive:
        standard = [name for name in archive.namelist() if "/shared/compiler/sharpc-v" in name]
        if not standard:
            fail("no compiler (shared/compiler/sharpc-v...) in %s" % release.name)
        places.SEED.write_bytes(archive.read(standard[0]))
    say("first seed: the compiler of %s" % release.name)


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
