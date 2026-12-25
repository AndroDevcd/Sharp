#!/usr/bin/env python3
"""
BUILD SHARP from the repository as it is now.

Linux / WSL / a Raspberry Pi:  python3 build-scripts/build.py ...
Windows (any terminal):        python build-scripts\\build.py ...     (install, install library, snapshot, toolchains)

    build.py                    the VM, then the compiler
    build.py compiler           only the compiler - 10 seconds. Enough after changing only Sharp files
                                (the compiler or the standard library).
    build.py install            the VM and the compiler, then INSTALL them on this machine (below)
    build.py install library    only the STANDARD LIBRARY of the repository, into the Sharp installed
                                here - seconds, nothing is built (below)
    build.py install release    Windows: the RELEASE in releases/ of the version the sources say, installed
                                by its own installer - what `release.py <version> install` does at its end
    build.py 0.7.1             first write this LANGUAGE VERSION into the sources, then build
    build.py install 0.7.1                                          ... then build and install
    build.py snapshot 0.7.1     a SNAPSHOT of what is in the repository now, under this new version:
                                snapshots/sharp-snapshot-0.7.1.zip (below)
    build.py toolchains         every release and snapshot on this machine unpacked, ready to run,
                                into build/toolchains/

THE VERSION NUMBERS MOVE DURING DEVELOPMENT, not only at a release: when the compiler or the
standard library changed, give the next number here (it is written into the three places that hold
it and is part of what you commit); when the VM changed, change runtime/main.h by hand.
A release then takes the number the sources already say (release.py without a number).

WHAT IT BUILDS, in the work folder ~/sharp_work (steps/places.py says why there):

    ~/sharp_work/sharp_dev/sharp           the VM
    ~/sharp_work/out/boot/sharpc_boot      the compiler
    ~/sharp_work/stdlib                    a copy of the standard library

Compile and run a program with them:

    ~/sharp_work/sharp_dev/sharp ~/sharp_work/out/boot/sharpc_boot main.sharp -o app -L ~/sharp_work/stdlib
    ~/sharp_work/sharp_dev/sharp app

The first run compiles every C++ file of the VM (several minutes). After that only what changed is
redone (seconds).    JOBS=<n>   C++ files compiled at once (default: by cores and memory)

THE COMPILER COMPILES ITSELF: every build starts from the pinned snapshot, committed with the
sources (build-scripts/seed.txt, snapshots/latest/), never from a compiler of this machine only
(steps/compiler.py).
The compiler step prints  errors: N ; built: 1  and the first errors. Exit code 1 when anything failed.

INSTALL: what is in the repository NOW, on this machine, as a DEVELOPMENT BUILD - for the time
between releases. No zip, no new version number, nothing in releases/ (a release is release.py).

  - the VM is built here: on Linux, in WSL, on a Raspberry Pi; on Windows, the Windows VM
  - the compiler is built from the sources as they are; the standard library is the repository's
  - sdb, the debugger, and the GUI library are built too where they can be (said when not)
  - it goes where a release goes - ~/.sharp, or %LOCALAPPDATA%\\Sharp - as versions/<version>-dev, SIDE BY SIDE
    with the versions already installed (none is touched; a dev build of the same number is replaced), and
    becomes the version in use (`current`): `sharp` and `sharpc` in a new terminal are then this build.
    `sharpc -V` says "<version>-dev", and VERSION.txt in its folder says the commit it was built from.
    To go back to a release:  hone sharp use <version>  (or write the version into `current`).
  - nothing is tested first: run  test.py  yourself when you want to know

INSTALL LIBRARY: for a change that touched only the standard library. The repository's stdlib takes
the place of the installed one; the installed VM and compiler stay as they are. It refuses when the
VM or the compiler changed since what is installed was built, and proves itself by building and
running the hello example (steps/development.py: install_library).

SNAPSHOT: a version between two releases, kept. A short release - the VM, the compiler, the library
and the installers; no debugger, no GUI library, no plugin - made in minutes:

  - it takes a NEW version number (written into the sources), and never replaces a zip
  - it REFUSES unless the chain holds: the pin - the published compiler build-scripts/seed.txt
    names - must build these sources (steps/chain.py)
  - it goes to snapshots/ (not in the repository; snapshots/README.md) and BECOMES THE PIN:
    seed.txt names it from then on, and is part of what you commit
  - it ALWAYS holds both systems' VMs: it is made from a Windows PC, and refused on Linux alone
  - nothing else is tested: a snapshot is not a release, and nobody is promised that it works

Take one BEFORE the compiler's own source starts using something the pinned compiler does not
know - test 20 (test.py) is what says so.

SINGLE STEPS - what a release runs one after the other (release.py); each also runs alone:

    build.py vm [flags]           only the VM       OUT=<folder>: another VM, built there, straight from the
    build.py vm-debug [flags]     only the debug VM   repository or from SOURCES=<a copy of it>, with these C++
    build.py sdb [flags]          only the debugger   flags (steps/vm.py lists the rest: CXX, JOBS, LDFLAGS ...)
                                  (the debug VM: the VM with -DSHARP_DEBUG_VM, installed as sharp-vm-debug - `sharp --debug`)
    build.py gui [installed]      the GUI's native library (steps/gui_library.py)
    build.py plugin [test]        Windows: the CLion plugin (steps/plugin.py)
    build.py chain                the chain: the pinned compiler builds these sources (steps/chain.py)
    build.py release-compilers    Linux: the three compilers a release ships (steps/release_compilers.py)
    build.py arm-vms              Linux: the VM and sdb of linux-arm64 and linux-arm32, cross compiled (build/work: places.PLATFORM_BUILDS)
    build.py pack-release         Linux: releases/<version>/sharp-<version>-<platform>.zip, one per platform whose programs are there

(`stage`, `snapshot-stage` and `pack-snapshot` are what the Windows side asks WSL for: the Linux
 half of `install` and `snapshot`.)
"""
import os
import re
import sys

from steps import chain, development, gui_library, package, places, platforms, plugin, release_compilers, sources, vm

ACTIONS = ["compiler", "install", "snapshot", "toolchains", "vm", "vm-debug", "sdb", "gui", "plugin", "chain",
           "release-compilers", "arm-vms", "pack-release", "stage", "snapshot-stage", "pack-snapshot"]
ONLY_ON_LINUX = "build.py builds on Linux or inside WSL. On Windows these work:  install, install library, snapshot <version>, toolchains, vm, vm-debug, sdb, gui, plugin"


def main(words):
    action, version, more = "", "", []
    for word in words:
        if word in ACTIONS and not action:
            action = word
        elif re.fullmatch(r"\d+\.\d+\.\d+", word):
            version = word
        elif word in ("library", "release", "installed", "test") or word.startswith("-"):
            more.append(word)
        else:
            print("build.py: unknown word '%s'   (nothing, or: compiler, install, install library, snapshot, toolchains - and a version like 0.7.1)" % word)
            return 2

    # ---- what runs on Windows as well as on Linux
    if action == "install" and "library" in more:
        if version:
            print("build.py: 'library' goes with install and nothing else:  build.py install library")
            return 2
        development.install_library()
        return 0
    if action == "install" and "release" in more:
        if not places.ON_WINDOWS:
            print("build.py install release: on Windows. On Linux: unpack the zip and run its linux/unix-install.sh")
            return 2
        development.install_release()
        return 0
    if action == "toolchains":
        chain.unpack_every_toolchain()
        return 0
    if action == "snapshot":
        development.snapshot(version)
        return 0
    if action in ("vm", "vm-debug", "sdb") and (places.ON_WINDOWS or os.environ.get("OUT")):
        build_it = {"vm": vm.build_vm, "vm-debug": vm.build_vm_debug, "sdb": vm.build_sdb}[action]
        flags = [word for word in more if word.startswith("-")]
        return 0 if build_it(sources=os.environ.get("SOURCES"), out=os.environ.get("OUT"), flags=flags) else 1
    if action == "gui":
        built = gui_library.build_for_windows() if places.ON_WINDOWS else gui_library.build_for_linux(installed="installed" in more)
        return 0 if built else 1
    if action == "plugin":
        return 0 if plugin.build(with_tests="test" in more) else 1
    if action == "install" and places.ON_WINDOWS:
        development.install(version)
        return 0

    # ---- the rest is the Linux side
    if places.ON_WINDOWS:
        print(ONLY_ON_LINUX)
        return 2
    if action == "snapshot-stage":
        development.make_snapshot_ready(version)
        return 0
    if action == "pack-snapshot":
        package.pack_snapshot()
        return 0
    if action == "arm-vms":
        return 0 if platforms.build_cross_vms() else 1
    if action == "pack-release":
        package.pack_release()
        return 0
    if action == "release-compilers":
        return 0 if release_compilers.build() else 1
    if action == "chain":
        return chain.check()
    if version:
        sources.set_language_version(version)
    if action == "vm":
        return 0 if development.build(vm_only=True) else 1
    if action == "sdb":
        return 0 if development.build_sdb() else 1
    if action == "vm-debug":
        return 0 if development.build_vm_debug() else 1
    if action == "install":
        development.install()
        return 0
    if action == "stage":
        development.make_ready("dev", for_windows=True)
        return 0
    return 0 if development.build(compiler_only=(action == "compiler")) else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
