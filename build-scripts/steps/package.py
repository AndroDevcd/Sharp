"""
LAYING OUT AND PACKING what is installed and shipped.   (Linux / WSL)

A release, a snapshot and a development build all have the same shape, so the same installers
(zip-contents/) work for the three:

    sharp-<version>/
      START-HERE.txt   VERSION.txt   LICENSE ...                                  (a release)
      windows/   win-install.cmd  win-uninstall.cmd  sharpc.cmd  sharp.exe  sdb.exe  sharpgui.dll
      linux/     unix-install.sh  unix-uninstall.sh  sharpc      sharp      sdb      sharpgui.so
      shared/    compiler/sharpc-v<version>  sharpc-unoptimized-v<version>  sharpc-debug-v<version>
                 hone/hone-v<hone's own version>      (the package manager, compiled with -O; the hone starters run it)
                 lib/  examples/hello.sharp   (the installers build it to prove themselves)
      clion-plugin/   sharp-clion-plugin-<plugin version>.zip                     (a release)

    lay_out_development_build(...)   a development build or a snapshot, in build/install-dev/
    pack_snapshot()                  ... packed as snapshots/sharp-snapshot-<version>.zip; moves the pin
    pack_release()                   releases/sharp-<version>.zip, from what the release's steps built

The version in the names is the LANGUAGE version (compiler + standard library), read from the
compiler's own source; the VM's version is written into VERSION.txt.
"""
import datetime
import json
import os
import shutil
import zipfile

from . import chain, compiler, gui_library, places, plugin, sources, vm
from .shell import fail, has, output_of, read, run, say, version_line

WINDOWS_FILES = ["win-install.cmd", "win-uninstall.cmd", "sharpc.cmd", "hone.cmd"]
LINUX_FILES = ["unix-install.sh", "unix-uninstall.sh", "sharpc", "hone"]


def _today():
    return datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%d")


def _fill(template, target, version, windows_line_endings):
    """A text of zip-contents/ with @VERSION@ filled in: Windows files get Windows line ends, Unix files Unix ones."""
    text = template.read_text(encoding="utf-8").replace("\r\n", "\n").replace("@VERSION@", version)
    with open(target, "w", encoding="utf-8", newline="\r\n" if windows_line_endings else "\n") as file:
        file.write(text)


def _starters_installers_and_example(folder, version):
    """The `sharpc` starters, the installers and the hello example every zip carries."""
    for name in WINDOWS_FILES:
        _fill(places.ZIP_CONTENTS / "windows" / name, folder / "windows" / name, version, True)
    for name in LINUX_FILES:
        _fill(places.ZIP_CONTENTS / "linux" / name, folder / "linux" / name, version, False)
        (folder / "linux" / name).chmod(0o755)
    _fill(places.ZIP_CONTENTS / "shared" / "examples" / "hello.sharp", folder / "shared" / "examples" / "hello.sharp", version, False)


def _library(folder):
    """The standard library of the repository, as shared/lib."""
    shutil.copytree(places.LIBRARY_SOURCE, folder / "shared" / "lib")
    sources.with_unix_line_endings(folder / "shared" / "lib")


def _write_version_file(folder, lines):
    with open(folder / "VERSION.txt", "w", encoding="utf-8", newline="\r\n") as file:
        file.write("\n".join(lines) + "\n")


def _zip(stage, top, target):
    """
    Packs stage/<top>/ as the zip `target`. Written on Linux, so the Unix files keep their
    "can be run" bit; sorted, so the same files give the same zip on every machine.
    """
    with zipfile.ZipFile(target, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as archive:
        for folder, folders, files in os.walk(stage / top):
            folders.sort()
            for name in sorted(files):
                path = os.path.join(folder, name)
                # (nobody but the owner may write a file that is unpacked: a copy from a Windows drive allows everyone)
                os.chmod(path, os.stat(path).st_mode & 0o755)
                archive.write(path, os.path.relpath(path, stage))
    return len(zipfile.ZipFile(target).namelist())


# ---------------------------------------------------------------------------------------------
# a development build, or a snapshot
# ---------------------------------------------------------------------------------------------

def _licences(folder, version):
    """The licence of Sharp and the licences of everything built into it: a copy goes with every release and every snapshot."""
    for text in ("LICENSE", "doc/THIRD_PARTY_LICENSES.txt"):
        _fill(places.REPO / text, folder / text.rsplit("/", 1)[-1], version, True)


def development_folder():
    return places.DEVELOPMENT_STAGE / ("sharp-%s" % places.language_version())


def hone_version():
    """hone's own version number: the `version` of hone/settings.json (it has nothing to do with the language's)."""
    return json.loads((places.REPO / "hone" / "settings.json").read_text(encoding="utf-8"))["version"]


def _add_hone(folder, compiler_program):
    """
    hone, the package manager (hone/, written in Sharp): compiled with -O by `compiler_program` (a compiler of THIS build,
    run on the VM of this build) and put in shared/hone/hone-v<its version>, where the `hone` starters look for it.
    """
    project = places.REPO / "hone"
    program, log = project / "build" / "outputs" / "hone", places.WORK / "out" / "hone_build.txt"
    program.unlink(missing_ok=True)
    run([places.VM, *compiler.memory_options(), compiler_program, "-P", project.as_posix(), "-O", "-L", places.STDLIB], log=log)
    if not program.exists():
        compiler.show_errors(read(log), limit=30)
        fail("hone did not build (whole output: %s)" % log)
    target = folder / "shared" / "hone"
    target.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(program, target / ("hone-v" + hone_version()))


def lay_out_development_build(kind, with_sdb, with_gui):
    """
    What build.py just built, laid out as a release is, in build/install-dev/sharp-<version>/.
    kind: "dev" or "snapshot" - the compiler then says "<version>-dev" or "<version>-snapshot".
    The Windows programs are not here yet: the Windows side copies them in. Returns the folder.
    """
    version = places.language_version()
    said = "%s-%s" % (version, kind)
    folder = development_folder()
    shutil.rmtree(places.DEVELOPMENT_STAGE, ignore_errors=True)
    for part in ("linux", "windows", "shared/compiler", "shared/examples"):
        (folder / part).mkdir(parents=True)

    # the three names a release has, so its `sharpc` starter works as it is: there is one compiler
    # here, and the debug one is the compiler build.py built first
    standard = compiler.build_for_install(said)
    shutil.copyfile(standard, folder / "shared" / "compiler" / ("sharpc-v" + version))
    shutil.copyfile(standard, folder / "shared" / "compiler" / ("sharpc-unoptimized-v" + version))
    shutil.copyfile(places.COMPILER, folder / "shared" / "compiler" / ("sharpc-debug-v" + version))
    _library(folder)
    shutil.copy(places.VM, folder / "linux" / "sharp")
    _add_hone(folder, standard)

    # the debugger and the GUI library: everything else works without them, so a failure is said and not fatal
    if with_sdb:
        if vm.build_sdb(sources=places.WORK / "src", out=places.SDB.parent, jobs=vm.jobs_for_a_small_machine()):
            shutil.copy(places.SDB, folder / "linux" / "sdb")
        else:
            say("NOTE: sdb, the debugger, did not build - everything but debugging works")
    if with_gui:
        # (also when only the Windows side installs: this writes the bridge the Windows library is built from)
        if not has("sdl2-config"):
            say("NOTE: no GUI: SDL2 is not installed here. For GUI programs:  sudo apt install libsdl2-dev   and install again")
        elif gui_library.build_for_linux():
            shutil.copy(places.LINUX_GUI_LIBRARY, folder / "linux" / "sharpgui.so")
        else:
            say("NOTE: the GUI library did not build - everything but GUI programs works")

    _licences(folder, version)
    _starters_installers_and_example(folder, version)
    what = ("A SNAPSHOT (build-scripts/build.py snapshot): not a release, and not promised to work." if kind == "snapshot"
            else "A DEVELOPMENT BUILD (build-scripts/build.py install): not a release.")
    _write_version_file(folder, [
        "Sharp " + said,
        "",
        what,
        "language (compiler and standard library): " + said,
        "virtual machine:                          " + places.vm_version(),
        "built: %s, branch %s, commit %s" % (_today(), sources.branch(), sources.commit()),
    ])
    say("made ready: %s" % folder)
    return folder


def pack_snapshot():
    """
    Packs the snapshot laid out in build/install-dev/: what it takes to compile and run Sharp, and
    no more - no debugger, no GUI library, no plugin. Then the pin moves to it.
    """
    version = places.language_version()
    folder = development_folder()
    if not (folder / "linux" / "sharp").exists() or not (folder / "shared" / "compiler" / ("sharpc-v" + version)).exists():
        fail("nothing to pack in %s: run  build.py snapshot <version>" % folder)
    target = chain.zip_of("snapshot", version)
    if target.exists():
        fail("%s already exists: a snapshot is never replaced - take the next version number" % target.name)
    for extra in ("linux/sdb", "windows/sdb.exe", "linux/sharpgui.so", "windows/sharpgui.dll"):
        (folder / extra).unlink(missing_ok=True)
    if not (folder / "windows" / "sharp.exe").exists():
        fail("NO SNAPSHOT WAS PACKED: %s has no Windows VM (windows/sharp.exe)." % folder,
             "A snapshot holds both VMs. Run  python build-scripts\\build.py snapshot <version>  from the Windows PC.",
             "The pin was not moved.")
    target.parent.mkdir(parents=True, exist_ok=True)
    _zip(folder.parent, folder.name, target)
    # ... and the one copy the repository keeps: the latest, replaced (git LFS: chain.LATEST_SNAPSHOT)
    chain.LATEST_SNAPSHOT.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(target, chain.LATEST_SNAPSHOT)
    chain.write_pin("snapshot", version)
    say("snapshot: %s   (%d KB; language %s, VM %s)" % (target, target.stat().st_size // 1024, version, places.vm_version()))
    say("... and %s, which you commit with the pin (git LFS)" % chain.LATEST_SNAPSHOT)


# ---------------------------------------------------------------------------------------------
# a release
# ---------------------------------------------------------------------------------------------

def _link_for_any_linux(objects_folder, target):
    """
    A Linux program linked again from its objects with the C++ library inside it, so that it runs
    where another g++ is installed, or none.
    """
    objects = sorted(objects_folder.glob("*.o"))
    linked = output_of(["g++", "-static-libstdc++", "-static-libgcc", "-o", target, *objects, "-pthread", "-ldl", "-lrt", "-lm"])
    say(*[line for line in linked.text.splitlines() if "warning" not in line][:5])
    if not target.exists():
        fail("%s did not link" % target.name)
    output_of(["strip", target])


def pack_release():
    """
    Packs releases/sharp-<version>.zip from what the steps of a release before it built, and says
    which one is missing (release.py lists the steps).
    """
    version, vm_version = places.language_version(), places.vm_version()
    release_compilers = places.WORK / "out" / "release_build"
    needed = [places.VM, places.SDB, places.WINDOWS_VM, places.WINDOWS_SDB, release_compilers / "O" / "sharpc",
              release_compilers / "plain" / "sharpc", release_compilers / "debug" / "sharpc", places.LIBRARY_SOURCE]
    for path in needed:
        if not path.exists():
            fail("missing: %s   (run  python build-scripts/release.py  - it builds everything in order)" % path)
    stage = places.WORK / "out" / "release"
    folder = stage / ("sharp-" + version)
    shutil.rmtree(stage, ignore_errors=True)
    for part in ("windows", "linux", "shared/compiler", "shared/examples"):
        (folder / part).mkdir(parents=True)

    # ---- the VM and sdb, the debugger (the same VM with debugger/ compiled in), for both systems
    _link_for_any_linux(places.VM.parent, folder / "linux" / "sharp")
    _link_for_any_linux(places.SDB.parent, folder / "linux" / "sdb")
    shutil.copy(places.WINDOWS_VM, folder / "windows" / "sharp.exe")
    shutil.copy(places.WINDOWS_SDB, folder / "windows" / "sdb.exe")
    said_by_vm = version_line(folder / "linux" / "sharp").split()
    if len(said_by_vm) < 2 or said_by_vm[1] != vm_version:
        fail("the Linux VM is not version %s: rebuild it" % vm_version)
    # (sdb says the VM it is built from: it must be THIS release's, or it could not load this release's programs)
    said_by_sdb = version_line(folder / "linux" / "sdb")
    if "(sharp %s)" % vm_version not in said_by_sdb:
        fail("the Linux sdb is not built from VM %s: rebuild it (python3 build-scripts/build.py sdb)" % vm_version)

    # ---- the GUI's native library, beside each VM (std.guikit loads it from the VM's own folder).
    # A release without one still works for everything but GUI programs - so a missing library is
    # said loudly, not fatal.
    without_gui = []
    for system, library, name in (("linux", places.LINUX_GUI_LIBRARY, "sharpgui.so"), ("windows", places.WINDOWS_GUI_LIBRARY, "sharpgui.dll")):
        if library.exists():
            shutil.copy(library, folder / system / name)
        else:
            without_gui.append(system)
            say("WARNING: no %s - GUI programs will not run from the %s install" % (library, system.capitalize()))

    # ---- the CLion / IntelliJ plugin, as the zip the IDE installs from disk. A release without it
    # is complete for the command line - so a missing plugin is said loudly, not fatal.
    plugin_version = places.plugin_version()
    if plugin.zip_path().exists():
        (folder / "clion-plugin").mkdir()
        shutil.copy(plugin.zip_path(), folder / "clion-plugin")
    else:
        say("WARNING: no %s - this release has no CLion plugin" % plugin.zip_path())
        plugin_version = ""

    # ---- the compilers and the library
    shipped = folder / "shared" / "compiler"
    shutil.copyfile(release_compilers / "O" / "sharpc", shipped / ("sharpc-v" + version))
    shutil.copyfile(release_compilers / "plain" / "sharpc", shipped / ("sharpc-unoptimized-v" + version))
    shutil.copyfile(release_compilers / "debug" / "sharpc", shipped / ("sharpc-debug-v" + version))
    packed_vm = folder / "linux" / "sharp"
    if version_line(packed_vm, shipped / ("sharpc-debug-v" + version)) != "sharpc %s (debug)" % version:
        fail("the packed debug compiler is not 'sharpc %s (debug)': rebuild the release compilers" % version)
    said = version_line(packed_vm, shipped / ("sharpc-v" + version))
    if said != "sharpc " + version:
        fail("the packed compiler says '%s', not 'sharpc %s': rebuild the release compilers" % (said, version))
    _library(folder)
    _add_hone(folder, release_compilers / "O" / "sharpc")

    # ---- the scripts and texts
    _fill(places.ZIP_CONTENTS / "START-HERE.txt", folder / "START-HERE.txt", version, True)
    _licences(folder, version)
    _starters_installers_and_example(folder, version)

    glibc = output_of(["ldd", "--version"]).first_line().split()[-1]
    lines = [
        "Sharp " + version,
        "",
        "language (compiler and standard library): " + version,
        "virtual machine:                          " + vm_version,
        "built:                                    " + _today(),
        "source:                                   commit " + sources.commit(),
        "",
        "shared/compiler/sharpc-v%s                 the compiler, compiled by itself with -O" % version,
        "shared/compiler/sharpc-unoptimized-v%s     the same compiler, compiled by itself without -O" % version,
        "linux/sharp                               x86-64 Linux, needs glibc %s or newer" % glibc,
        "windows/sharp.exe                         x86-64 Windows, needs nothing else",
        "linux/sdb, windows/sdb.exe                the debugger: %s   (sdb -h; build programs with -dbg)" % said_by_sdb,
    ]
    if "linux" not in without_gui:
        lines.append("linux/sharpgui.so                         the GUI (std.guikit); needs SDL2 on the machine:  sudo apt install libsdl2-2.0-0")
    if "windows" not in without_gui:
        lines.append("windows/sharpgui.dll                      the GUI (std.guikit); needs nothing else")
    if without_gui:
        lines.append("(no GUI library in this release for: %s)" % " ".join(without_gui))
    if plugin_version:
        lines.append("clion-plugin/                             the CLion / IntelliJ plugin %s (Settings > Plugins > Install Plugin from Disk)" % plugin_version)
    _write_version_file(folder, lines)

    # ---- the zip
    places.RELEASES.mkdir(exist_ok=True)
    target = chain.zip_of("release", version)
    target.unlink(missing_ok=True)
    count = _zip(stage, folder.name, target)
    say("files: %d, %d bytes" % (count, target.stat().st_size),
        "release: %s   (language %s, VM %s)" % (target, version, vm_version))
