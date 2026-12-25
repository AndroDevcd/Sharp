"""
LAYING OUT AND PACKING what is installed and shipped.   (Linux / WSL)

A release, a snapshot and a development build all have the same shape, so the same installers
(zip-contents/) work for the three:

    sharp-<version>/            (a release: sharp-<version>-<platform>/, one zip per platform, and then only ONE of
                                 windows/ and linux/, with only that platform's programs: VERSION.txt says `platform: <id>`)
      START-HERE.txt   VERSION.txt   LICENSE ...                                  (a release)
      windows/   win-install.cmd  win-uninstall.cmd  sharpc.cmd  hone.cmd  sharp-vm.exe  sharp-vm-debug.exe  sdb.exe  sharpgui.dll
                 starter.exe      the starter, built from zip-contents/windows/shim/sharp_shim.c (vm.build_shim)
      linux/     unix-install.sh  unix-uninstall.sh  sharpc      hone      sharp-vm      sharp-vm-debug      sdb      sharpgui.so
                 starter          the starter script
                 (sharp-vm: the VM. sharp-vm-debug: the same VM built with -DSHARP_DEBUG_VM, what `sharp --debug` runs - the
                  collector's log and stress, the VM's counters, what its compiled code does. THE COMMAND `sharp` IS THE STARTER:
                  it picks one of the two. An archive from before the VM had two programs holds one, sharp / sharp.exe.)
      shared/    compiler/sharpc-v<version>  sharpc-unoptimized-v<version>  sharpc-debug-v<version>
                 hone/hone-v<hone's own version>      (the package manager, compiled with -O; the hone starters run it)
                 lib/  examples/hello.sharp   (the installers build it to prove themselves)
      clion-plugin/   sharp-clion-plugin-<plugin version>.zip                     (a release)

    lay_out_development_build(...)   a development build or a snapshot, in build/install-dev/
    pack_snapshot()                  ... packed as snapshots/sharp-snapshot-<version>.zip; moves the pin
    pack_release()                   releases/<version>/sharp-<version>-<platform>.zip (Windows) or .tar.gz (the others), one per platform (platforms.py)

THE INSTALLERS put what is in a zip on a machine SIDE BY SIDE with the other versions of Sharp:

    <root>/bin/                the starters on the PATH (they never change): sharp(.exe) sdb(.exe) sharpc(.cmd) hone(.cmd)
                               = windows/starter.exe twice, windows/sharpc.cmd, hone.cmd;  linux/starter twice, sharpc, hone
    <root>/versions/<v>/       the whole version: sharp-vm(.exe) sharp-vm-debug(.exe) sdb(.exe) sharpgui.dll|so, compiler/ lib/ examples/ hone/ VERSION.txt
                               (<v> = the second word of VERSION.txt's first line: 0.7.0, 0.7.1-dev, 0.7.1-snapshot)
    <root>/current             a text file: the version in use          <root> = %LOCALAPPDATA%\\Sharp, ~/.sharp
    <root>/packages, github.token   hone's, kept by every install and uninstall

The version in the names is the LANGUAGE version (compiler + standard library), read from the
compiler's own source; the VM's version is written into VERSION.txt.
"""
import datetime
import json
import os
import shlex
import shutil
import gzip
import tarfile
import zipfile

from . import chain, compiler, gui_library, places, platforms, plugin, sources, vm
from .shell import fail, has, output_of, read, run, say, version_line

WINDOWS_FILES = ["win-install.cmd", "win-uninstall.cmd", "sharpc.cmd", "hone.cmd"]
LINUX_FILES = ["unix-install.sh", "unix-uninstall.sh", "sharpc", "hone", "starter"]
# (windows/starter.exe, the compiled starter, is added by the Windows side: development.py, pack_release below)


def _today():
    return datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%d")


def _fill(template, target, version, windows_line_endings):
    """A text of zip-contents/ with @VERSION@ filled in: Windows files get Windows line ends, Unix files Unix ones."""
    text = template.read_text(encoding="utf-8").replace("\r\n", "\n").replace("@VERSION@", version)
    with open(target, "w", encoding="utf-8", newline="\r\n" if windows_line_endings else "\n") as file:
        file.write(text)


def _starters_installers_and_example(folder, version, systems=("windows", "linux")):
    """The `sharpc` starters, the installers and the hello example every zip carries (a per-platform zip: only its system's)."""
    if "windows" in systems:
        for name in WINDOWS_FILES:
            _fill(places.ZIP_CONTENTS / "windows" / name, folder / "windows" / name, version, True)
    if "linux" in systems:
        for name in LINUX_FILES:
            _fill(places.ZIP_CONTENTS / "linux" / name, folder / "linux" / name, version, False)
            (folder / "linux" / name).chmod(0o755)
    _fill(places.ZIP_CONTENTS / "shared" / "examples" / "hello.sharp", folder / "shared" / "examples" / "hello.sharp", version, False)


def refresh_linux_scripts(folder, version):
    """
    The Linux installers and starters of THIS repository put into an unpacked zip (a release made before the
    side-by-side layout has the old ones): install_from_source.py does it before it runs the installer.
    """
    for name in LINUX_FILES:
        _fill(places.ZIP_CONTENTS / "linux" / name, folder / "linux" / name, version, False)
        (folder / "linux" / name).chmod(0o755)


def _library(folder):
    """The standard library of the repository, as shared/lib."""
    shutil.copytree(places.LIBRARY_SOURCE, folder / "shared" / "lib")
    sources.with_unix_line_endings(folder / "shared" / "lib")


def _write_version_file(folder, lines):
    with open(folder / "VERSION.txt", "w", encoding="utf-8", newline="\r\n") as file:
        file.write("\n".join(lines) + "\n")


def _tar_gz(stage, top, target):
    """
    Packs stage/<top>/ as the .tar.gz `target`: the archive of every platform but Windows. Written on Linux, so the files
    keep their "can be run" bit; sorted, owner "root", and no time in the gzip header, so the same files give the same archive
    on every machine. Returns the number of files.
    """
    count = 0
    with open(target, "wb") as raw, gzip.GzipFile(filename="", mode="wb", fileobj=raw, compresslevel=9, mtime=0) as zipped:
        with tarfile.open(fileobj=zipped, mode="w", format=tarfile.PAX_FORMAT) as archive:
            for folder, folders, files in os.walk(stage / top):
                folders.sort()
                for name in sorted(files):
                    path = os.path.join(folder, name)
                    os.chmod(path, os.stat(path).st_mode & 0o755)
                    item = archive.gettarinfo(path, os.path.relpath(path, stage).replace(os.sep, "/"))
                    item.uid = item.gid = 0
                    item.uname = item.gname = "root"
                    with open(path, "rb") as content:
                        archive.addfile(item, content)
                    count += 1
    return count


def _zip(stage, top, target):
    """
    Packs stage/<top>/ as the zip `target` (the archive of Windows). Written on Linux, so the Unix files keep their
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
    shutil.copy(places.VM, folder / "linux" / places.VM_PROGRAM)
    # the debug VM (`sharp --debug`): a development build has it when it builds; a snapshot does not carry one
    if kind != "snapshot":
        if vm.build_vm_debug(sources=places.WORK / "src", out=places.VM_DEBUG.parent, flags=["-O3"], jobs=vm.jobs_for_a_small_machine()):
            shutil.copy(places.VM_DEBUG, folder / "linux" / places.VM_DEBUG_PROGRAM)
        else:
            say("NOTE: the debug VM did not build - everything but `sharp --debug` works")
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
    if not (folder / "linux" / places.VM_PROGRAM).exists() or not (folder / "shared" / "compiler" / ("sharpc-v" + version)).exists():
        fail("nothing to pack in %s: run  build.py snapshot <version>" % folder)
    target = chain.zip_of("snapshot", version)
    if target.exists():
        fail("%s already exists: a snapshot is never replaced - take the next version number" % target.name)
    for extra in ("linux/sdb", "windows/sdb.exe", "linux/sharpgui.so", "windows/sharpgui.dll",
                  "linux/" + places.VM_DEBUG_PROGRAM, "windows/" + places.VM_DEBUG_PROGRAM + ".exe"):
        (folder / extra).unlink(missing_ok=True)
    if not (folder / "windows" / (places.VM_PROGRAM + ".exe")).exists() or not (folder / "windows" / "starter.exe").exists():
        fail("NO SNAPSHOT WAS PACKED: %s has no Windows VM (windows/%s.exe)." % (folder, places.VM_PROGRAM),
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

def _link_for_any_linux(objects_folder, target, compiler="g++", strip="strip", more=()):
    """
    A Linux program linked again from its objects with the C++ library inside it, so that it runs
    where another g++ is installed, or none. (A cross platform: its own g++ and strip.)
    """
    objects = sorted(objects_folder.glob("*.o"))
    linked = output_of([*shlex.split(compiler), "-static-libstdc++", "-static-libgcc", "-o", target, *objects, "-pthread", "-ldl", "-lrt", "-lm", *more])
    say(*[line for line in linked.text.splitlines() if "warning" not in line][:5])
    if not target.exists():
        fail("%s did not link" % target.name)
    output_of([strip, target])


def _says_for_platform(platform, program, *arguments):
    """
    What `program -V` says, for a program of any platform that can be run here: x86-64 Linux directly, an ARM one under
    qemu-user when that is installed. "" when it cannot be run here (said by the caller).
    """
    if platform in ("linux-x64", "linux-x86"):      # (a 32-bit program runs natively on a 64-bit Linux)
        return version_line(program, *arguments)
    qemu = places.QEMU.get(platform)
    if qemu and has(qemu):
        return output_of([qemu, "-L", "/usr/" + places.CROSS_TRIPLES[platform], program, *arguments, "-V"]).first_line()
    return ""


def _release_checks(release_compilers, version):
    """what every platform shares must be there and right: the three compilers and the library (stops, said, when not)"""
    for path in (release_compilers / "O" / "sharpc", release_compilers / "plain" / "sharpc", release_compilers / "debug" / "sharpc",
                 places.LIBRARY_SOURCE):
        if not path.exists():
            fail("missing: %s   (run  python build-scripts/release.py  - it builds everything in order)" % path)
    if not places.VM.exists():
        fail("missing: %s   (the Linux x86-64 VM runs the compilers: python3 build-scripts/build.py)" % places.VM)
    if version_line(places.VM, release_compilers / "debug" / "sharpc") != "sharpc %s (debug)" % version:
        fail("the debug compiler is not 'sharpc %s (debug)': rebuild the release compilers" % version)
    said = version_line(places.VM, release_compilers / "O" / "sharpc")
    if said != "sharpc " + version:
        fail("the compiler says '%s', not 'sharpc %s': rebuild the release compilers" % (said, version))


def _common_part(common, version, release_compilers):
    """What every platform's zip holds alike: the compilers, the library, hone, the example, the texts, the plugin. Returns the plugin version."""
    for part in ("shared/compiler", "shared/examples"):
        (common / part).mkdir(parents=True)
    shipped = common / "shared" / "compiler"
    shutil.copyfile(release_compilers / "O" / "sharpc", shipped / ("sharpc-v" + version))
    shutil.copyfile(release_compilers / "plain" / "sharpc", shipped / ("sharpc-unoptimized-v" + version))
    shutil.copyfile(release_compilers / "debug" / "sharpc", shipped / ("sharpc-debug-v" + version))
    _library(common)
    _add_hone(common, release_compilers / "O" / "sharpc")
    _fill(places.ZIP_CONTENTS / "START-HERE.txt", common / "START-HERE.txt", version, True)
    _licences(common, version)
    # ---- the CLion / IntelliJ plugin, as the zip the IDE installs from disk. A release without it
    # is complete for the command line - so a missing plugin is said loudly, not fatal.
    if plugin.zip_path().exists():
        (common / "clion-plugin").mkdir()
        shutil.copy(plugin.zip_path(), common / "clion-plugin")
        return places.plugin_version()
    say("WARNING: no %s - this release has no CLion plugin" % plugin.zip_path())
    return ""


def _pack_platform(platform, common, stage, version, vm_version, plugin_version):
    """
    The zip of ONE platform: releases/<version>/sharp-<version>-<platform>.zip. Its folder holds the system's folder of that platform
    (windows/ or linux/) with ONLY that platform's VM, sdb, GUI library (when there is one), starters and installers,
    shared/ (the same in every zip) and VERSION.txt, whose `platform:` line is what hone and the installers check.
    """
    system = places.platform_system(platform)
    folder = stage / ("sharp-%s-%s" % (version, platform))
    shutil.copytree(common, folder)
    (folder / system).mkdir()
    vm_path, sdb_path = places.platform_vm(platform), places.platform_sdb(platform)
    gui_name = "sharpgui.dll" if system == "windows" else "sharpgui.so"
    ending = ".exe" if system == "windows" else ""
    program_vm, program_sdb, program_debug = places.VM_PROGRAM + ending, "sdb" + ending, places.VM_DEBUG_PROGRAM + ending
    # the debug VM (`sharp --debug`): packed when it was built for the platform. A release without one still works for
    # everything but `sharp --debug` - so a missing one is said loudly, not fatal (as the GUI library, below)
    debug_path = places.platform_vm_debug(platform)
    has_debug = debug_path.exists()
    if not has_debug:
        say("WARNING: no %s - `sharp --debug` will not work from the %s install" % (debug_path, platform))

    # ---- the VM and sdb, the debugger (the same VM with debugger/ compiled in)
    said_by_vm = said_by_sdb = ""
    if system == "windows":
        shutil.copy(vm_path, folder / system / program_vm)
        shutil.copy(sdb_path, folder / system / program_sdb)
        if has_debug:
            shutil.copy(debug_path, folder / system / program_debug)
        shutil.copy(places.WINDOWS_SHIM, folder / system / "starter.exe")
    else:
        if platform == "linux-x64":
            compiler_name, strip, more = "g++", "strip", ()
        else:
            tools = platforms.cross_tools(platform)
            if tools is None:
                fail("%s cannot be packed: %s is not usable here" % (platform, platforms._tool_name(platform)))
            compiler_name, strip = tools
            # (32-bit CPUs: 64-bit numbers shared between threads need libatomic; linked in, so the program needs nothing beside it)
            more = ("-Wl,-Bstatic", "-latomic", "-Wl,-Bdynamic") if platform in ("linux-arm32", "linux-x86") else ()
        _link_for_any_linux(vm_path.parent, folder / system / program_vm, compiler_name, strip, more)
        _link_for_any_linux(sdb_path.parent, folder / system / program_sdb, compiler_name, strip, more)
        if has_debug:
            _link_for_any_linux(debug_path.parent, folder / system / program_debug, compiler_name, strip, more)
        said_by_vm = _says_for_platform(platform, folder / system / program_vm).split()
        said_by_sdb = _says_for_platform(platform, folder / system / program_sdb)
        if said_by_vm:
            if len(said_by_vm) < 2 or said_by_vm[1] != vm_version:
                fail("the %s VM is not version %s: rebuild it" % (platform, vm_version))
            # (sdb says the VM it is built from: it must be THIS release's, or it could not load this release's programs)
            if "(sharp %s)" % vm_version not in said_by_sdb:
                fail("the %s sdb is not built from VM %s: rebuild it" % (platform, vm_version))
        else:
            say("NOTE: the %s programs were not run here (no %s): their platform was checked from their headers only"
                % (platform, places.QEMU.get(platform, "emulator")))
    for program in (program_vm, program_sdb) + ((program_debug,) if has_debug else ()):
        problem = platforms.binary_problem(folder / system / program, platform)
        if problem:
            fail("NOT PACKED: " + problem)

    # ---- the GUI's native library, beside the VM (std.guikit loads it from the VM's own folder). A release without one
    # still works for everything but GUI programs - so a missing library is said loudly, not fatal. (linux-x86 has none:
    # no SDL2 for i386; an ARM platform has one when its cross build found SDL2; the zip says so in VERSION.txt.)
    library = places.platform_gui_library(platform)
    has_gui = library.exists()
    if has_gui:
        shutil.copy(library, folder / system / gui_name)
    elif platform in ("windows-x64", "linux-x64"):
        say("WARNING: no %s - GUI programs will not run from the %s install" % (library, platform))
    else:
        say("NOTE: %s has no GUI library (not built: linux-x86 never has one, ARM needs SDL2 for that CPU): VERSION.txt says so" % platform)

    # ---- the glibc baseline (2.35): a Linux program that needs a newer glibc is not packed (build-scripts/tests/glibc_baseline.sh)
    if system == "linux":
        packed_programs = ([folder / system / program_vm, folder / system / program_sdb]
                           + ([folder / system / program_debug] if has_debug else []) + ([folder / system / gui_name] if has_gui else []))
        checked = output_of(["bash", places.SCRIPTS / "tests" / "glibc_baseline.sh", *packed_programs])
        say(*[line for line in checked.text.splitlines() if line.strip()][-6:])
        if not checked.ok:
            fail("NOT PACKED: %s has a program that needs a glibc newer than %s (above): rebuild it with runtime/glibc_compat.h"
                 % (platform, places.GLIBC_BASELINE))

    # ---- the scripts and texts of this system only
    _starters_installers_and_example(folder, version, (system,))

    if system == "linux":
        glibc = "the Linux baseline: glibc %s or newer (Ubuntu 22.04)" % places.GLIBC_BASELINE
        cpu = {"linux-x64": "x86-64", "linux-arm64": "64-bit ARM", "linux-arm32": "32-bit ARM (ARMv7 and newer, hard float)",
               "linux-x86": "32-bit x86"}[platform]
        what_vm = "%s/%s   %s Linux, %s" % (system, program_vm, cpu, glibc)
    else:
        what_vm = "%s/%s   x86-64 Windows, needs nothing else" % (system, program_vm)
    lines = [
        "Sharp " + version,
        "",
        "platform: " + platform,
    ]
    if not has_gui:
        lines.append("gui library: not included")
    lines += [
        "language (compiler and standard library): " + version,
        "virtual machine:                          " + vm_version,
        "built:                                    " + _today(),
        "source:                                   commit " + sources.commit(),
        "",
        "shared/compiler/sharpc-v%s                 the compiler, compiled by itself with -O" % version,
        "shared/compiler/sharpc-unoptimized-v%s     the same compiler, compiled by itself without -O" % version,
        what_vm + "   (the command `sharp` starts it)",
        ("%s/%s   the debug VM: `sharp --debug program` - the collector's log and stress, the VM's own counters" % (system, program_debug))
        if has_debug else "debug vm: not included (`sharp --debug` does not work from this archive)",
        "%s/%s   the debugger%s   (sdb -h; build programs with -dbg)" % (system, program_sdb, (": " + said_by_sdb) if said_by_sdb else ""),
    ]
    if has_gui:
        lines.append("%s/%s   the GUI (std.guikit); %s" % (system, gui_name, "needs nothing else" if system == "windows" else "needs SDL2 on the machine:  sudo apt install libsdl2-2.0-0"))
    if plugin_version:
        lines.append("clion-plugin/   the CLion / IntelliJ plugin %s (Settings > Plugins > Install Plugin from Disk)" % plugin_version)
    _write_version_file(folder, lines)

    # ---- the zip
    target = chain.zip_of("release", version, platform)
    target.parent.mkdir(parents=True, exist_ok=True)
    target.unlink(missing_ok=True)
    count = _zip(stage, folder.name, target) if target.name.endswith(".zip") else _tar_gz(stage, folder.name, target)
    say("%s: %s   (%d files, %d bytes; language %s, VM %s%s)" % (platform, target, count, target.stat().st_size, version, vm_version,
                                                                  "" if has_gui else "; no GUI library"))
    return target


def pack_release():
    """
    Packs ONE ARCHIVE FOR EACH PLATFORM (places.PLATFORMS): releases/<version>/sharp-<version>-<platform>.zip (Windows) or .tar.gz, from what the steps of a
    release before it built. A platform whose programs are not there is SKIPPED, loudly, with the commands that build what
    is missing; the last lines say which of the four required platforms (places.REQUIRED_PLATFORMS) have no zip.
    Returns the zips packed.
    """
    version, vm_version = places.language_version(), places.vm_version()
    release_compilers = places.WORK / "out" / "release_build"
    _release_checks(release_compilers, version)
    stage = places.WORK / "out" / "release"
    shutil.rmtree(stage, ignore_errors=True)
    stage.mkdir(parents=True)

    packable, skipped = [], {}
    for platform in places.PLATFORMS:
        lacking = platforms.missing_for(platform)
        if lacking:
            skipped[platform] = lacking
        else:
            packable.append(platform)
    for platform, lacking in skipped.items():
        if platform in places.REQUIRED_PLATFORMS:
            say("", "SKIPPED: %s has no zip in this release - what is missing:" % platform, *["    " + line for line in lacking])
        else:
            say("(%s: not built - it is not required yet)" % platform)

    packed = []
    if packable:
        common = stage / "_common"
        plugin_version = _common_part(common, version, release_compilers)
        for platform in packable:
            packed.append(_pack_platform(platform, common, stage, version, vm_version, plugin_version))
    missing_required = [platform for platform in places.REQUIRED_PLATFORMS if platform in skipped]
    say("")
    if missing_required:
        say("INCOMPLETE RELEASE: %d of the %d required platforms were packed. NO ZIP FOR: %s" % (
            len(places.REQUIRED_PLATFORMS) - len(missing_required), len(places.REQUIRED_PLATFORMS), ", ".join(missing_required)),
            "A release is the four zips: build what is listed above, then  python3 build-scripts/build.py pack-release  again.")
    else:
        say("all %d required platforms packed: %s" % (len(places.REQUIRED_PLATFORMS), ", ".join(places.REQUIRED_PLATFORMS)))
    return packed
