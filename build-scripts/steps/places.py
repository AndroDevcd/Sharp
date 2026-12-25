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
VM_DEBUG = WORK / "sharp_debug_dev" / "sharp"   # the Linux debug VM (the same sources with -DSHARP_DEBUG_VM: vm.build_vm_debug)
SDB = WORK / "sdb_dev" / "sdb"                  # the Linux debugger
# WHAT THE VM IS CALLED WHERE IT IS SHIPPED AND INSTALLED (an archive's linux/ or windows/, a version's folder): two programs,
# and the command `sharp` is the starter that picks one (zip-contents: linux/starter, windows/shim/sharp_shim.c). A build
# folder still calls what it builds `sharp` - the build and the tests run it from there, under that name.
VM_PROGRAM = "sharp-vm"                         # (+ .exe on Windows)
VM_DEBUG_PROGRAM = "sharp-vm-debug"             # what `sharp --debug` starts
OLD_VM_PROGRAM = "sharp"                        # an archive or a version from before the VM had two programs
COMPILER = WORK / "out" / "boot" / "sharpc_boot"    # the compiler (a Sharp program: run as  VM COMPILER ...)
STDLIB = WORK / "stdlib"                        # the copy of the standard library the compiles read
SUITE = WORK / "suite"                          # the copy of tests/suite the tests build and run
LINUX_GUI_LIBRARY = WORK / "out" / "gui_lib" / "sharpgui.so"

# ---- the Windows side: inside the repository
WINDOWS_VM = REPO / "cmake-build-windows-vm" / "sharp.exe"
WINDOWS_VM_DEBUG = REPO / "cmake-build-windows-vm-debug" / "sharp.exe"   # the debug VM (vm.build_vm_debug)
WINDOWS_SDB = REPO / "cmake-build-windows-sdb" / "sdb.exe"
WINDOWS_SHIM = REPO / "cmake-build-windows-vm" / "starter.exe"   # bin\sharp.exe / bin\sdb.exe of an install (vm.build_shim)
WINDOWS_GUI_LIBRARY = REPO / "build" / "gui" / "sharpgui.dll"
GUI_BRIDGE = REPO / "build" / "gui" / "glue"    # the C++ that connects Sharp to the GUI (gui_library.py)

# ---- the PLATFORMS a release is built for: one zip each, sharp-<version>-<platform>.zip (the same words the running VM says:
#      platform_info.platform_id(), runtime/interrupts/process.cpp)
REQUIRED_PLATFORMS = ["windows-x64", "linux-x64", "linux-arm64", "linux-arm32"]     # a release without all four says so
LATER_PLATFORMS = ["linux-x86"]                                                     # packed when its binaries exist, never required yet
PLATFORMS = REQUIRED_PLATFORMS + LATER_PLATFORMS
# The cross compilers of the platforms that are built from Linux x64 (apt: g++-aarch64-linux-gnu g++-arm-linux-gnueabihf):
CROSS_TRIPLES = {"linux-arm64": "aarch64-linux-gnu", "linux-arm32": "arm-linux-gnueabihf"}
# the platforms the cross step (build.py arm-vms) builds: the ARM ones with their cross compilers and linux-x86 with `g++ -m32`
# (32-bit Linux, interpreter only: no machine-code compiler; runs natively on this x86-64 machine, so no emulator)
CROSS_PLATFORMS = list(CROSS_TRIPLES) + ["linux-x86"]
# (-isystem: Debian and Ubuntu keep the kernel headers (asm/errno.h) in /usr/include/x86_64-linux-gnu, which g++ -m32 does not search
#  without gcc-multilib; listing it is harmless where it is searched anyway)
X86_COMPILER = "g++ -m32 -isystem /usr/include/x86_64-linux-gnu"
QEMU = {"linux-arm64": "qemu-aarch64", "linux-arm32": "qemu-arm"}
GLIBC_BASELINE = "2.35"                                     # the Linux programs run on this glibc (Ubuntu 22.04) and newer
# the cross builds: WORK/out/platforms/<platform>/vm/sharp, .../sdb/sdb, .../gui/sharpgui.so (ARM: SDL2 of the system's multiarch; linux-x86: none)
PLATFORM_BUILDS = WORK / "out" / "platforms"


def platform_vm(platform):
    if platform == "windows-x64":
        return WINDOWS_VM
    return VM if platform == "linux-x64" else PLATFORM_BUILDS / platform / "vm" / "sharp"


def platform_vm_debug(platform):
    """the debug VM of a platform (it may not be there: a platform it was not built for is packed without one)"""
    if platform == "windows-x64":
        return WINDOWS_VM_DEBUG
    return VM_DEBUG if platform == "linux-x64" else PLATFORM_BUILDS / platform / "vm-debug" / "sharp"


def installed_vm(folder):
    """the VM in a version's folder or an archive's system folder: sharp-vm(.exe), or sharp(.exe) in one from before the VM had two programs"""
    ending = ".exe" if (Path(folder) / (VM_PROGRAM + ".exe")).exists() or (Path(folder) / (OLD_VM_PROGRAM + ".exe")).exists() else ""
    new = Path(folder) / (VM_PROGRAM + ending)
    return new if new.exists() else Path(folder) / (OLD_VM_PROGRAM + ending)


def platform_sdb(platform):
    if platform == "windows-x64":
        return WINDOWS_SDB
    return SDB if platform == "linux-x64" else PLATFORM_BUILDS / platform / "sdb" / "sdb"


def platform_gui_library(platform):
    if platform == "windows-x64":
        return WINDOWS_GUI_LIBRARY
    return LINUX_GUI_LIBRARY if platform == "linux-x64" else PLATFORM_BUILDS / platform / "gui" / "sharpgui.so"


def platform_system(platform):
    """the folder of the zip a platform's programs go in: windows or linux"""
    return platform.split("-")[0]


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
    """
    The ROOT of the Sharp installed for this user: %LOCALAPPDATA%\\Sharp, or ~/.sharp (SHARP_HOME);
    SHARP_INSTALL_ROOT names another (what the installers' tests use). It holds bin/ (the starters),
    versions/<version>/ (every installed version side by side), `current` and packages/.
    """
    if os.environ.get("SHARP_INSTALL_ROOT"):
        return Path(os.environ["SHARP_INSTALL_ROOT"])
    if ON_WINDOWS:
        return Path(os.environ["LOCALAPPDATA"]) / "Sharp"
    return Path(os.environ.get("SHARP_HOME") or Path.home() / ".sharp")


def current_version(root=None):
    """The version `current` names in the install root ("" when none is selected)."""
    try:
        text = ((root or installed_folder()) / "current").read_text(encoding="utf-8")
    except OSError:
        return ""
    return text.strip().splitlines()[0].strip() if text.strip() else ""


def installed_version_folder(root=None):
    """
    The folder of the version in use: <root>/versions/<current>, which holds sharp(.exe), compiler/, lib/,
    VERSION.txt. (A machine not migrated yet has the old flat layout: the root itself is returned.)
    """
    root = root or installed_folder()
    version = current_version(root)
    return root / "versions" / version if version else root
