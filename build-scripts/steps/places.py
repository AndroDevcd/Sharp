"""
WHERE THINGS ARE, and the two version numbers. Every other file of build-scripts reads this one.

THE WORK FOLDER. Building straight out of the repository is slow when the repository is on a
Windows drive seen from WSL (/mnt/c/...): ten times slower, and long builds make WSL drop the
connection. So the Linux side first COPIES what it compiles into a folder on Linux's own disk and
builds there (sources.copy_sources). Nothing in it is precious: delete it and the next build makes
it again (the first build is then a full one).

    SHARP_WORK       the work folder                        (default ~/sharp_work)

    WORK/src         a copy of the repository's sources
    WORK/stdlib      a copy of the standard library
    WORK/suite       a copy of tests/suite
    WORK/sharp_dev   the Linux VM and its object files
    WORK/sdb_dev     the Linux debugger and its object files
    WORK/out/boot    the compiler: sharpc_boot
    WORK/out/seed    the compiler that builds the next one  (compiler.py explains)
    WORK/out/...     what the tests and the release steps write

(The folder names inside are historical - "sharp_dev", "boot" - and are kept because the test
 scripts in compiler/tests use them as their defaults.)

The Windows side has no work folder: it builds inside the repository, in folders git ignores.
"""
import os
import re
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
SCRIPTS = REPO / "build-scripts"
ON_WINDOWS = os.name == "nt"

# ---- the Linux side: the work folder
WORK = Path(os.environ.get("SHARP_WORK") or Path.home() / "sharp_work")
VM = WORK / "sharp_dev" / "sharp"               # the Linux VM the scripts build and use
SDB = WORK / "sdb_dev" / "sdb"                  # the Linux debugger
COMPILER = WORK / "out" / "boot" / "sharpc_boot"    # the compiler (a Sharp program: run as  VM COMPILER ...)
SEED = WORK / "out" / "seed" / "sharpc_boot"    # the compiler that compiles the compiler
STDLIB = WORK / "stdlib"                        # the copy of the standard library the compiles read
SUITE = WORK / "suite"                          # the copy of tests/suite the tests build and run
LINUX_GUI_LIBRARY = WORK / "out" / "gui_lib" / "sharpgui.so"

# ---- the Windows side: inside the repository
WINDOWS_VM = REPO / "cmake-build-windows-vm" / "sharp.exe"
WINDOWS_SDB = REPO / "cmake-build-windows-sdb" / "sdb.exe"
WINDOWS_GUI_LIBRARY = REPO / "build" / "gui" / "sharpgui.dll"
GUI_BRIDGE = REPO / "build" / "gui" / "glue"    # the C++ that connects Sharp to the GUI (gui_library.py)

# ---- in the repository
LIBRARY_SOURCE = REPO / "stdlib"
ZIP_CONTENTS = SCRIPTS / "zip-contents"         # the installers and texts every zip carries
RELEASES = REPO / "releases"
SNAPSHOTS = REPO / "snapshots"
DEVELOPMENT_STAGE = REPO / "build" / "install-dev"      # a development build or snapshot, laid out as a release
PLUGIN = REPO / "tools" / "clion-plugin"

CONFIGURATION = REPO / "compiler" / "configuration" / "configuration.sharp"
OPTIONS = REPO / "compiler" / "configuration" / "options.sharp"
VM_HEADER = REPO / "runtime" / "main.h"


def _found(pattern, path):
    """The first group of `pattern` in the file, or "" when the file or the line is not there."""
    try:
        match = re.search(pattern, path.read_text(encoding="utf-8", errors="replace"))
    except OSError:
        return ""
    return match.group(1) if match else ""


# The two version numbers are read from the sources and never typed anywhere else.

def language_version():
    """The language version (compiler and standard library): configuration.sharp's program_vers."""
    return _found(r'program_vers : string = "([^"]*)"', CONFIGURATION)


def vm_version():
    """The VM's version: runtime/main.h's progvers and rev, as `sharp -V` says them (4.0.22r19)."""
    return _found(r'#define progvers "([^"]*)"', VM_HEADER) + _found(r'#define rev "([^"]*)"', VM_HEADER)


def plugin_version():
    """The CLion plugin's own version: tools/clion-plugin/gradle.properties."""
    return _found(r"(?m)^pluginVersion=(\S+)", PLUGIN / "gradle.properties")


def installed_folder():
    """Where Sharp is installed for this user: %LOCALAPPDATA%\\Sharp, or ~/.sharp (SHARP_HOME)."""
    if ON_WINDOWS:
        return Path(os.environ["LOCALAPPDATA"]) / "Sharp"
    return Path(os.environ.get("SHARP_HOME") or Path.home() / ".sharp")
