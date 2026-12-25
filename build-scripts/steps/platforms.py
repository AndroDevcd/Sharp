"""
THE PLATFORMS of a release, and the cross builds.   (Linux / WSL)

A release is one zip for each PLATFORM, all with the same version number (places.PLATFORMS):

    windows-x64   linux-x64   linux-arm64   linux-arm32 (ARMv7 and newer, hard float: a Raspberry Pi 2 and up)
    and linux-x86 (32-bit Linux, interpreter only, optional: `g++ -m32`, no GUI library)

What a platform needs natively: the VM (`sharp`), the debugger VM (`sdb`) and the GUI library (sharpgui.dll / .so). Everything
else (compiler, library, examples, hone) is Sharp bytecode and the same everywhere.

    build_cross_vms()     the ARM VMs and debuggers, cross compiled on this x86-64 Linux into places.PLATFORM_BUILDS/<platform>/
    binary_problem(...)   does a file hold a program for the platform it is packed for? (the header of the file says: no
                          program is run, so an ARM program is checked on an x86-64 machine too)
    missing_for(platform) what a platform still lacks to be packed (the commands that build it), [] when it is complete

The GUI library of the ARM platforms is cross compiled against the SDL2 development files of the system (multiarch,
gui_library.build_for_cross) and packed when it exists; without it the zip says `gui library: not included`. linux-x86 has none.
"""
import os
import struct
import tempfile

from . import gui_library, places, vm
from .shell import has, output_of, say

# what the header of a program says it is for: (ELF class: 1 = 32 bit, 2 = 64 bit; machine number)
ELF = {"linux-x64": (2, 0x3E), "linux-arm64": (2, 0xB7), "linux-arm32": (1, 0x28), "linux-x86": (1, 0x03)}
PE_MACHINE = {"windows-x64": 0x8664}


def binary_problem(path, platform):
    """"" when the file is a program for `platform` (read from its header); else what is wrong with it."""
    try:
        with open(path, "rb") as file:
            head = file.read(4096)
    except OSError as error:
        return "%s cannot be read: %s" % (path, error)
    if platform in PE_MACHINE:
        if head[:2] != b"MZ" or len(head) < 0x40:
            return "%s is not a Windows program" % path
        offset = struct.unpack_from("<I", head, 0x3C)[0]
        if offset + 6 > len(head) or head[offset:offset + 4] != b"PE\0\0":
            return "%s is not a Windows program" % path
        machine = struct.unpack_from("<H", head, offset + 4)[0]
        return "" if machine == PE_MACHINE[platform] else "%s is for another processor (PE machine 0x%x), not %s" % (path, machine, platform)
    if platform in ELF:
        if head[:4] != b"\x7fELF" or len(head) < 20:
            return "%s is not a Linux program" % path
        bits, machine = head[4], struct.unpack_from("<H", head, 18)[0]
        if (bits, machine) == ELF[platform]:
            return ""
        return "%s is for another platform (ELF class %d, machine 0x%x), not %s" % (path, bits, machine, platform)
    return "no platform %s" % platform


def cross_tools(platform):
    """(the C++ compiler, strip) of a cross platform, or None when this machine has not got them"""
    if platform == "linux-x86":
        # (the 32-bit pieces: sudo apt install gcc-13-multilib libc6-dev-i386 lib32stdc++-13-dev - NOT the g++-multilib metapackage)
        if not has("g++"):
            return None
        with tempfile.TemporaryDirectory() as folder:
            source = os.path.join(folder, "probe.cpp")
            with open(source, "w") as file:
                file.write("#include <string>\nint main() { std::string s(\"x\"); return (int)s.size() - 1; }\n")
            probe = output_of(["g++", "-m32", "-isystem", "/usr/include/x86_64-linux-gnu", source, "-o", os.path.join(folder, "probe")])
        return (places.X86_COMPILER, "strip") if probe.ok else None
    triple = places.CROSS_TRIPLES.get(platform)
    if triple and has(triple + "-g++") and has(triple + "-strip"):
        return triple + "-g++", triple + "-strip"
    return None


def missing_for(platform):
    """
    What a platform lacks to be packed, as lines for the person who runs the release: [] when it is complete.
    Only the files are looked at; the packing checks the programs themselves.
    """
    lines = []
    vm_path, sdb_path = places.platform_vm(platform), places.platform_sdb(platform)
    if platform == "windows-x64":
        for path, step in ((vm_path, "python build-scripts\\build.py vm   (Windows)"), (sdb_path, "python build-scripts\\build.py sdb   (Windows)"),
                           (places.WINDOWS_SHIM, "python build-scripts\\build.py vm   (Windows: builds the starter too)")):
            if not path.exists():
                lines.append("%s   <- %s" % (path, step))
        return lines
    if platform == "linux-x64":
        for path, step in ((vm_path, "python3 build-scripts/build.py"), (sdb_path, "python3 build-scripts/build.py sdb")):
            if not path.exists():
                lines.append("%s   <- %s" % (path, step))
        return lines
    for path, name in ((vm_path, "vm"), (sdb_path, "sdb")):
        if not path.exists():
            lines.append("%s   <- python3 build-scripts/build.py arm-vms   (%s%s)" % (
                path, _tool_name(platform), "" if cross_tools(platform) else ": NOT INSTALLED here: " + _install_line(platform)))
    return lines


def _tool_name(platform):
    return "g++ -m32" if platform == "linux-x86" else "cross compiler %s-g++" % places.CROSS_TRIPLES.get(platform, "?")


def _install_line(platform):
    if platform == "linux-x86":
        return "sudo apt install gcc-13-multilib g++-13-multilib libc6-dev-i386 lib32stdc++-13-dev   (not the g++-multilib metapackage: it removes the ARM cross compilers)"
    return "sudo apt install g++-aarch64-linux-gnu g++-arm-linux-gnueabihf"


def _cross_build(platform, build, out, flags):
    """one cross build: the compiler is chosen by the environment variable CXX, which vm._Machine reads"""
    tools = cross_tools(platform)
    if tools is None:
        return None
    before = os.environ.get("CXX")
    os.environ["CXX"] = tools[0]
    try:
        return build(sources=places.WORK / "src", out=out, flags=flags, jobs=vm.jobs_for_a_small_machine())
    finally:
        if before is None:
            os.environ.pop("CXX", None)
        else:
            os.environ["CXX"] = before


def build_cross_vms(only=None):
    """
    Cross compiles the VM and the debugger of the ARM platforms and of linux-x86 (g++ -m32, no machine-code compiler) from the work folder's copy of the sources (the steps before
    have copied it) into places.PLATFORM_BUILDS. -O3 as the x86-64 release VM; -Wno-psabi: the 32-bit ARM ABI note g++ prints
    for every file. Returns True when every platform asked for was built; says what could not be (never silently).
    """
    from . import sources
    wanted = [platform for platform in places.CROSS_PLATFORMS if only is None or platform in only]
    if not (places.WORK / "src").exists():
        sources.copy_sources()
    done = True
    for platform in wanted:
        if cross_tools(platform) is None:
            say("", "NOT BUILT: %s - %s is not usable here:" % (platform, _tool_name(platform)), "    " + _install_line(platform),
                "    (the release then has no zip for %s)" % platform)
            done = False
            continue
        base = places.PLATFORM_BUILDS / platform
        say("", "---- %s: the VM" % platform)
        built_vm = _cross_build(platform, vm.build_vm, base / "vm", ["-O3", "-Wno-psabi"])
        say("---- %s: sdb, the debugger" % platform)
        built_sdb = _cross_build(platform, vm.build_sdb, base / "sdb", ["-O3", "-Wno-psabi"])
        # the debug VM (`sharp --debug`); not fatal: the platform is then packed without one, and its zip says so
        say("---- %s: the debug VM" % platform)
        built_debug = _cross_build(platform, vm.build_vm_debug, base / "vm-debug", ["-O3", "-Wno-psabi"])
        if not built_debug:
            say("NOTE: %s will be packed without a debug VM (the errors are above)" % platform)
        else:
            problem = binary_problem(built_debug, platform)
            if problem:
                say("WRONG PROGRAM: " + problem)
                built_debug.unlink(missing_ok=True)
        for built, what in ((built_vm, "the VM"), (built_sdb, "sdb")):
            if not built:
                say("NOT BUILT: %s of %s (the errors are above): the release will have no zip for it" % (what, platform))
                done = False
            else:
                problem = binary_problem(built, platform)
                if problem:
                    say("WRONG PROGRAM: " + problem)
                    done = False
        if platform in places.CROSS_TRIPLES:
            # the GUI library of the ARM platforms (SDL2 of the system); not fatal: the zip then says `gui library: not included`
            if gui_library.build_for_cross(platform) is None:
                say("NOTE: %s will be packed without a GUI library" % platform)
    return done
