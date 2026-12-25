"""
THE DAY-TO-DAY WORK between two releases: build, install a development build, install only the
library, take a snapshot. build.py (its top explains each to the person who runs it) calls these.

    build()                     the VM, then the compiler, in the work folder        (Linux / WSL)
    install()                   ... then installed on this machine as "<version>-dev" (Linux, or Windows)
    install_release()           Windows: the release in releases/, installed by its own installer
    install_library()           only the standard library, into the Sharp installed here (anywhere)
    snapshot(version)           snapshots/sharp-snapshot-<version>.zip, and the pin moves to it

On Windows the Linux half of install and snapshot runs inside WSL (make_ready, pack_snapshot: the
words `stage`, `snapshot-stage` and `pack-snapshot` of build.py), and the Windows VM is built here.
"""
import os
import re
import shutil
import tempfile
import zipfile

from . import chain, compiler, gui_library, mingw, package, places, sources, vm
from .shell import (fail, has, in_wsl, need_tools, newest, output_of, read, say, show_errors, show_last_lines,
                    version_line, wsl_path)

BUILD_SCRIPT = places.SCRIPTS / "build.py"


def build(compiler_only=False, vm_only=False):
    """
    Builds the VM and the compiler from the repository as it is now (compiler_only, vm_only: one of them).
    The first run compiles every C++ file of the VM (several minutes); after that only what changed
    is redone (seconds). Ends "built: Sharp <version> (VM <version>)". Returns True when it worked.
    """
    tools = [("rsync", "sudo apt install rsync")]
    if not compiler_only:
        tools.append((os.environ.get("CXX") or "g++", "sudo apt install g++   (C++17: g++ 8 or newer)"))
    need_tools(*tools)
    sources.copy_sources()

    if not compiler_only:
        # -O3: what the released VM has always been built with (build.py vm alone uses -O2, for small machines)
        built = vm.build_vm(sources=places.WORK / "src", out=places.VM.parent, flags=["-O3"], jobs=vm.jobs_for_a_small_machine())
        if not built:
            return False
        said = version_line(places.VM)
        if said.split()[1:2] != [places.vm_version()]:
            fail("the VM says '%s', the sources say %s" % (said, places.vm_version()))
    if not places.VM.exists():
        fail("no VM at %s yet: run  python3 build-scripts/build.py  without 'compiler' once" % places.VM)
    return True if vm_only else compiler.build()


def build_sdb():
    """The Linux debugger from the work folder's copy of the sources, the way build() builds the VM."""
    sources.copy_sources()
    return vm.build_sdb(sources=places.WORK / "src", out=places.SDB.parent, jobs=vm.jobs_for_a_small_machine())


def build_vm_debug():
    """The Linux debug VM (`sharp --debug`) from the work folder's copy of the sources, built as build() builds the VM (-O3)."""
    sources.copy_sources()
    return vm.build_vm_debug(sources=places.WORK / "src", out=places.VM_DEBUG.parent, flags=["-O3"], jobs=vm.jobs_for_a_small_machine())


# ---------------------------------------------------------------------------------------------
# install: a development build
# ---------------------------------------------------------------------------------------------

def make_ready(kind, for_windows=False):
    """
    The Linux half of an install or a snapshot: everything built and laid out in build/install-dev/
    (package.py). kind: "dev" or "snapshot". Stops when the build fails.
    for_windows: the Windows side asked (build.py's `stage`) and installs there - no Linux debugger is needed.
    """
    if not build():
        raise SystemExit(1)
    # (a snapshot has neither a debugger nor a GUI library)
    return package.lay_out_development_build(kind, with_sdb=(kind == "dev" and not for_windows), with_gui=(kind == "dev"))


def install(new_version=""):
    """
    Builds everything and installs it on this machine as a development build.
    new_version: on Windows, the language version WSL writes into the sources first.
    """
    if places.ON_WINDOWS:
        _install_on_windows(new_version)
        return
    folder = make_ready("dev")
    installer = output_of(["sh", folder / "linux" / "unix-install.sh"])
    show_last_lines(installer.text, 8)
    if not installer.ok:
        fail("NOT INSTALLED: the installer stopped (its message is above)")
    _say_installed(version_line(places.installed_folder() / "bin" / "sharp"), version_line(places.installed_folder() / "bin" / "sharpc"))


def _say_installed(vm_said, compiler_said):
    built_from = (read(places.installed_version_folder() / "VERSION.txt").splitlines() + [""] * 6)[5]
    say("", "installed, a development build: %s, %s" % (vm_said, compiler_said),
        "(%s; open a NEW terminal to use it)" % re.sub(r"  +", " ", built_from))


def _need_windows_tools():
    """The tools of the Windows half, checked before anything is built (what WSL itself is missing, its half says)."""
    missing = []
    if not has("wsl"):
        missing.append("    WSL (the compiler is built inside it)    get it with:  wsl --install   then, inside it:  sudo apt install g++ rsync python3")
    if mingw.problem():
        missing.append("    a MinGW g++ (it builds sharp.exe)    " + mingw.problem())
    if missing:
        fail("THIS PC IS MISSING what the install needs:", *missing, "Nothing was built. Install the above and run this again.")
    if not wsl_path(places.REPO):
        fail("WSL is there but did not answer (no Linux installed in it yet?):  wsl --install   then, inside it:  sudo apt install g++ rsync python3")


def _build_windows_vm_into(folder):
    """The Windows VM, built here and copied into the laid-out folder as sharp-vm.exe. Stops when it does not build."""
    if not (folder / "shared" / "compiler").is_dir():
        fail("nothing was made ready in build/install-dev")
    if not vm.build_vm():
        fail("the Windows VM did not build")
    shutil.copy(places.WINDOWS_VM, folder / "windows" / (places.VM_PROGRAM + ".exe"))
    # (the starter is built with the VM, vm.build_vm: it becomes bin\sharp.exe and bin\sdb.exe of the install)
    if not places.WINDOWS_SHIM.exists():
        fail("the Windows starter was not built (%s)" % places.WINDOWS_SHIM)
    shutil.copy(places.WINDOWS_SHIM, folder / "windows" / "starter.exe")


def _install_on_windows(new_version):
    """
    The compiler and the library are made ready inside WSL, the Windows VM is built here, and the
    release's own Windows installer puts it in place.
    """
    _need_windows_tools()
    if in_wsl(BUILD_SCRIPT, "stage", *([new_version] if new_version else [])) != 0:
        raise SystemExit(1)
    folder = package.development_folder()
    _build_windows_vm_into(folder)
    # the debug VM, the debugger and the GUI library: everything else works without them, so a failure is said and not fatal
    if vm.build_vm_debug():
        shutil.copy(places.WINDOWS_VM_DEBUG, folder / "windows" / (places.VM_DEBUG_PROGRAM + ".exe"))
    else:
        say("NOTE: the debug VM did not build - everything but `sharp --debug` works")
    if vm.build_sdb():
        shutil.copy(places.WINDOWS_SDB, folder / "windows" / "sdb.exe")
    else:
        say("NOTE: sdb, the debugger, did not build - everything but debugging works")
    places.WINDOWS_GUI_LIBRARY.unlink(missing_ok=True)
    if gui_library.build_for_windows():
        shutil.copy(places.WINDOWS_GUI_LIBRARY, folder / "windows" / "sharpgui.dll")
    else:
        say("NOTE: the GUI library did not build - everything but GUI programs works (build-scripts/steps/gui_library.py says what it needs)")

    installer = output_of([folder / "windows" / "win-install.cmd", "/quiet"])
    show_last_lines(installer.text, 6)
    if not installer.ok:
        fail("NOT INSTALLED: the installer stopped (its message is above)")
    installed = places.installed_folder()
    _say_installed(version_line(installed / "bin" / "sharp.exe"), output_of([installed / "bin" / "sharpc.cmd", "-V"]).first_line())


def install_release():
    """
    Windows: installs the release of the version the sources say on this PC (the newest release
    when that one is not in releases/).

    It unpacks the zip into build/install-release/ and runs the release's own installer
    (windows\\win-install.cmd /quiet) - exactly what someone who downloaded the zip would run. The
    installer adds it to %LOCALAPPDATA%\\Sharp\\versions (side by side with the others), makes it the
    version in use and proves itself by compiling and running the hello example. Open a NEW terminal afterwards: `sharp` and `sharpc` are then the new version.
    """
    # the release of the version in the sources - not simply the highest number: an abandoned higher
    # number (0.7.0, when the sources went back to the 0.4 line) must not win over the current one
    # (a release is one zip per platform: this PC takes the windows-x64 one)
    release = chain.zip_of("release", places.language_version(), "windows-x64")
    if not release.exists():
        release = newest(places.RELEASES.glob("*/sharp-*-windows-x64.zip"))
    if release is None:
        fail("no windows-x64 release in releases/: run  python build-scripts\\release.py  first")
    unpacked = places.REPO / "build" / "install-release"
    shutil.rmtree(unpacked, ignore_errors=True)
    with zipfile.ZipFile(release) as archive:
        archive.extractall(unpacked)
    installer = next(unpacked.glob("sharp-*/windows/win-install.cmd"), None)
    if installer is None:
        fail("no windows/win-install.cmd in %s" % release.name)
    say("installing %s" % release.name)
    ran = output_of([installer, "/quiet"])
    show_last_lines(ran.text, 6)
    if not ran.ok:
        fail("NOT INSTALLED: the installer stopped (its message is above)")
    installed = places.installed_folder()
    here = places.installed_version_folder()
    if not (installed / "bin" / "sharp.exe").exists() or not places.installed_vm(here).exists():
        fail("the installer did not leave a version with a VM (sharp-vm.exe) in %s" % (installed / "versions"))
    say("", "installed: %s, %s" % (version_line(installed / "bin" / "sharp.exe"), (read(here / "VERSION.txt").splitlines() + [""])[0]),
        "(in %s, side by side with the other versions; it is the one in use)" % here,
        "the debug VM is installed: sharp --debug" if (here / (places.VM_DEBUG_PROGRAM + ".exe")).exists()
        else "NOTE: no debug VM was installed - `sharp --debug` will not work",
        "the GUI library is installed" if (here / "sharpgui.dll").exists()
        else "NOTE: no sharpgui.dll was installed - GUI programs will not run",
        "the debugger is installed: %s" % version_line(here / "sdb.exe") if (here / "sdb.exe").exists()
        else "NOTE: no sdb.exe was installed - there is no debugger")


# ---------------------------------------------------------------------------------------------
# install library: only the standard library
# ---------------------------------------------------------------------------------------------

def install_library():
    """
    For a change that touched only the standard library: the repository's stdlib takes the place of
    the installed one; the installed VM and compiler stay as they are. Runs anywhere, needs no WSL.

      - it REFUSES when the VM or the compiler changed since what is installed was built (different
        version numbers, or changes in runtime/ or compiler/ since the commit VERSION.txt names): a
        library may need what an older VM or compiler has not got. Then: build.py install
      - it proves itself the way an installer does - the installed compiler builds the hello example
        with the new library, and it runs - and puts the library that was there BACK when that fails
      - VERSION.txt gets a line saying which commit the library is from
    """
    root = places.installed_folder()
    installed = places.installed_version_folder()     # the version in use: <root>/versions/<current>
    install_all = "Install all of it:  build-scripts/build.py install"

    def stop(*lines):
        fail(*lines, "NOTHING WAS CHANGED.")

    # (the starters in bin/ run the version in use: the one whose library is replaced here)
    if places.ON_WINDOWS:
        sharp, sharpc = [root / "bin" / "sharp.exe"], [root / "bin" / "sharpc.cmd"]
    else:
        sharp, sharpc = [root / "bin" / "sharp"], [root / "bin" / "sharpc"]
    # only a development build is changed in place: a release or a snapshot stays as it was installed
    if places.current_version(root) and not places.current_version(root).endswith("-dev"):
        stop("the version in use here is %s, not a development build: its library is not changed in place." % places.current_version(root),
             install_all)
    if not (installed / "lib").is_dir() or not (installed / "compiler").is_dir():
        stop("no Sharp is installed in %s: there is nothing to put a library into. Install first:  build-scripts/build.py install" % installed)
    if not (places.LIBRARY_SOURCE / "std").is_dir() or not (places.LIBRARY_SOURCE / "platform").is_dir():
        stop("no standard library at %s" % places.LIBRARY_SOURCE)

    # the same VM and compiler as the sources? first by their numbers ...
    vm_here = (output_of([*sharp, "-V"]).first_line().split() + ["", ""])[1]
    compiler_here = (output_of([*sharpc, "-V"]).first_line().split() + ["", ""])[1]
    compiler_number = re.sub(r"-(dev|snapshot)$", "", compiler_here)
    if vm_here != places.vm_version() or compiler_number != places.language_version():
        stop("installed: VM %s, compiler %s - the sources: VM %s, compiler %s." % (vm_here, compiler_here, places.vm_version(), places.language_version()),
             "The library of the sources may need what the installed ones have not got. " + install_all)
    # ... then by what changed since the commit the installed build names (VERSION.txt of a development build)
    version_file = read(installed / "VERSION.txt")
    named = re.search(r"commit ([0-9a-f]+)", version_file)
    if named and sources.is_commit(named.group(1)):
        built_from = named.group(1)
        changed = sources.changed_since(built_from, "runtime", "compiler", ":!compiler/tests")
        if changed:
            say("THE VM OR THE COMPILER CHANGED since what is installed was built (commit %s):" % built_from,
                *["    " + name for name in changed[:8]])
            if len(changed) > 8:
                say("    ... and %d more" % (len(changed) - 8))
            stop("A library alone is not enough then. " + install_all)
        if "commit %s + changes not committed" % built_from in version_file:
            say("note: what is installed was built from commit %s AND changes that were not committed then; those cannot be compared." % built_from)
    else:
        say("note: the installed Sharp does not name a commit of this repository (a release?): only the version numbers were compared.")

    # the new library beside the old one, then in its place; the old one is kept until the new one has proved itself
    library, new, previous = installed / "lib", installed / "lib.new", installed / "lib.previous"
    shutil.rmtree(new, ignore_errors=True)
    shutil.rmtree(previous, ignore_errors=True)
    shutil.copytree(places.LIBRARY_SOURCE, new)
    sources.with_unix_line_endings(new)
    try:
        library.rename(previous)
        new.rename(library)
    except OSError:
        if not library.exists() and previous.exists():
            previous.rename(library)
        shutil.rmtree(new, ignore_errors=True)
        stop("could not put the library in place (is a Sharp program or an editor holding %s open?)" % library)

    # the proof: the installed compiler builds the hello example with it, and it runs
    with tempfile.TemporaryDirectory() as proof:
        compiled = output_of([*sharpc, installed / "examples" / "hello.sharp", "-o", "hello"], cwd=proof)
        ran = output_of([*sharp, "hello"], cwd=proof) if compiled.ok else None
        if ran is None or not ran.ok or "Hello from Sharp" not in ran.text:
            show_errors(compiled.text, limit=20)
            if ran is not None:
                show_last_lines(ran.text, 3, 190)
            shutil.rmtree(library)
            previous.rename(library)
            fail("THE NEW LIBRARY DOES NOT WORK with the installed compiler and VM (above): the library that was there is back.", install_all)
    shutil.rmtree(previous)

    commit = sources.commit(changes_in="stdlib")
    if (installed / "VERSION.txt").exists():
        kept = [line for line in version_file.splitlines() if not line.startswith("standard library alone:")]
        kept.append("standard library alone: %s, commit %s" % (package._today(), commit))
        with open(installed / "VERSION.txt", "w", encoding="utf-8", newline="\r\n") as file:
            file.write("\n".join(kept) + "\n")
    count = sum(1 for _ in library.rglob("*.sharp"))
    say("installed, the standard library alone: %d files from commit %s, into %s" % (count, commit, library),
        "(the VM %s and the compiler %s are as they were; no new terminal is needed)" % (vm_here, compiler_here))


# ---------------------------------------------------------------------------------------------
# snapshot
# ---------------------------------------------------------------------------------------------

def snapshot(version):
    """
    A SNAPSHOT: a version between two releases, kept. It ALWAYS holds both systems' VMs - the pin
    must build and run these sources on Windows and on Linux - so it is made from a Windows PC
    (which builds the Linux half inside WSL). Started on Linux alone it refuses, before anything is
    changed: there are no partial snapshots.
    """
    if not places.ON_WINDOWS:
        fail("NO SNAPSHOT WAS MADE: a snapshot holds the Windows VM and the Linux VM, and this is Linux alone.",
             "Run it from the Windows PC (any terminal):   python build-scripts\\build.py snapshot %s" % (version or "<version>"),
             "Nothing was changed.")
    if places.ON_WINDOWS:
        _need_windows_tools()
        if in_wsl(BUILD_SCRIPT, "snapshot-stage", version) != 0:
            raise SystemExit(1)
        _build_windows_vm_into(package.development_folder())
        raise SystemExit(in_wsl(BUILD_SCRIPT, "pack-snapshot"))
    make_snapshot_ready(version)
    package.pack_snapshot()


def make_snapshot_ready(version):
    """
    The Linux half of a snapshot, up to the laid-out folder:
      - it takes a NEW version number (written into the sources), and never replaces a zip
      - it REFUSES unless the chain holds: the pin must build these sources (chain.py). The
        snapshot's compiler is then built from the pin, as every build is (compiler.py)
    """
    if not version:
        fail("build.py snapshot: give the snapshot's version, the next one after %s:  build.py snapshot <version>" % places.language_version())
    for kind in ("snapshot", "release"):
        taken = chain.zip_of(kind, version)
        if taken.exists():
            fail("%s is taken: %s exists. A snapshot is never replaced - take the next number. Nothing was changed."
                 % (version, taken.relative_to(places.REPO).as_posix()))
    sources.set_language_version(version)
    if not build(vm_only=True):     # (and the sources are copied, with the new number in them)
        raise SystemExit(1)
    if chain.check() != chain.HOLDS:
        fail("NO SNAPSHOT WAS MADE: the chain does not hold (above). The sources say %s now." % places.language_version())
    make_ready("snapshot")
