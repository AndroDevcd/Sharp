#!/usr/bin/env python3
"""
Builds Sharp on THIS machine and installs it for the current user - for a machine the release has
no ready-made VM for (a Raspberry Pi, any ARM or 32-bit Linux).

    python3 build-scripts/install_from_source.py            (more words: flags for the C++ compiler)

What it does:
  1. builds the VM here                       (-> build/linux-vm/sharp)
  2. takes the compiler and the standard library from the release of the version the sources say
     (releases/<version>/sharp-<version>-linux-x64.tar.gz: a release is one archive per platform), or the newest release when that one is not there (they are
     Sharp programs and Sharp files: the same on every machine - only the VM is built).
     releases/ is not in the repository: after a fresh clone the newest release's zip is
     downloaded into it from the project's GitHub Releases page first (and it says so)
  3. builds sdb, the debugger, here as well (the release's is for 64-bit x86)
  4. installs into ~/.sharp (versions/<version>/, side by side with any other version; it becomes the one
     in use) exactly as the release's own installer does - with this repository's installers and starters
     - and the VM from step 1, and proves it by compiling and running the hello example
  5. builds the GUI's native library here too (the release's is for 64-bit x86) and puts it beside
     the VM - when SDL2 is installed (sudo apt install libsdl2-dev); without it everything but
     GUI programs works, and it says so

Afterwards, in a NEW terminal:   sharpc main.sharp -o app    then    sharp app

Needs: g++ (C++17), and python3 - which runs this. What is missing is said before anything is built.
"""
import os
import shutil
import sys

from steps import chain, gui_library, package, places, vm
from steps.shell import fail, has, need_tools, newest, run, say


def main(compiler_flags):
    # ---- before anything is built (the VM takes a while): the tools, and the release
    need_tools((os.environ.get("CXX") or "g++", "sudo apt install g++   (C++17: g++ 8 or newer)"))
    # the release of the version in the sources - not simply the highest number: an abandoned higher
    # number (0.7.0, when the sources went back to the 0.4 line) must not win over the current one
    release = chain.linux_release_zip(places.language_version())
    if release is None:
        # ... else the newest one here; and when there is none at all (a fresh clone), it is downloaded
        release = chain.linux_release_zip() or chain.fetch_newest_release()

    built_vm = vm.build_vm(flags=compiler_flags)
    if not built_vm:
        return 1
    unpacked = places.REPO / "build" / "install-from-source"
    shutil.rmtree(unpacked, ignore_errors=True)
    chain.extract(release, unpacked)
    folder = next(unpacked.glob("sharp-*"), None)
    if folder is None:
        fail("could not unpack %s" % release)
    say("compiler and library: from %s" % release)

    # the release's VM, GUI library and debugger are for another platform than this one's: what is built here takes their place
    # (as sharp-vm, whatever the release called it: the installer put in below is this repository's, and asks for that name)
    for old in (places.OLD_VM_PROGRAM, places.VM_PROGRAM, places.VM_DEBUG_PROGRAM, "sharpgui.so", "sdb"):
        (folder / "linux" / old).unlink(missing_ok=True)
    shutil.copy(built_vm, folder / "linux" / places.VM_PROGRAM)
    say("")
    built_debug = vm.build_vm_debug(flags=compiler_flags)   # (the VM's sources once more, with -DSHARP_DEBUG_VM: `sharp --debug`)
    if built_debug:
        shutil.copy(built_debug, folder / "linux" / places.VM_DEBUG_PROGRAM)
    else:
        say("NOTE: the debug VM did not build (above) - everything but `sharp --debug` works")
    say("")
    built_sdb = vm.build_sdb(flags=compiler_flags)      # (the VM's sources once more, with the debugger compiled in)
    if built_sdb:
        shutil.copy(built_sdb, folder / "linux" / "sdb")
    else:
        say("NOTE: sdb, the debugger, did not build (above) - everything but debugging works")
    package.refresh_linux_scripts(folder, folder.name[len("sharp-"):])
    for program in (folder / "linux").iterdir():
        program.chmod(0o755)
    if run(["bash", folder / "linux" / "unix-install.sh"]) != 0:
        return 1

    # ---- the GUI: its native library, built on this machine for the Sharp just installed
    say("")
    if not has("sdl2-config"):
        say("NOTE: no GUI: SDL2 is not installed. For GUI programs:  sudo apt install libsdl2-dev",
            "      then:  python3 build-scripts/build.py gui installed")
    elif not gui_library.build_for_linux(installed=True):
        say("NOTE: the GUI library did not build (above) - everything but GUI programs works")
    return 0


if __name__ == "__main__":
    if places.ON_WINDOWS:
        fail("install_from_source.py is for Linux. On Windows:  python build-scripts\\build.py install")
    sys.exit(main(sys.argv[1:]))
