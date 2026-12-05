"""
BUILDS THE GUI'S NATIVE LIBRARY: sharpgui.so (Linux) or sharpgui.dll (Windows) - the one file that
goes beside the `sharp` program so that `import ( std.guikit.* )` works.

TWO STEPS
  1. THE BRIDGE. every_native.sharp (beside this file) names every native function of the GUI.
     Compiling it with -sni makes the compiler write the C++ that connects Sharp to those functions
     (sharpgui_sni.cpp / .h, in build/gui/glue). It is plain C++, the same for every system - so the
     Linux build writes it, and the Windows build uses what the Linux build wrote.
  2. THE LIBRARY. The bridge and the C++ of std/guikit/platform/native, compiled into one file.

LINUX needs:  sudo apt install g++ libsdl2-dev
WHICH SHARP IT IS FOR - build_for_linux finds that out by itself:

  THE SHARP BEING WORKED ON (build.py has built a VM and a compiler in the work folder):
      the bridge is written by that compiler from the repository's library
      -> WORK/out/gui_lib/sharpgui.so      (a release packs it from there)

  AN INSTALLED SHARP (~/.sharp, or SHARP_HOME, or `sharpc` on the PATH) - a Raspberry Pi:
      the bridge is written by the installed compiler from the INSTALLED library, and the library
      is built from the installed library's C++, so all three are the same version
      -> build/gui/sharpgui.so, and COPIED INTO THE INSTALLATION'S bin/ - nothing else to do.

WINDOWS needs
  - a MinGW g++ (mingw.py finds the one that ships with CLion)
  - SDL2's MinGW development files: download SDL2-devel-<version>-mingw.zip from
    https://github.com/libsdl-org/SDL/releases (an SDL 2.x release) and unpack it into build/deps/,
    so that build/deps/SDL2-<version>/x86_64-w64-mingw32/ exists.     SDL2=<that folder> names another.
    SDL2 is linked INTO sharpgui.dll: no SDL2.dll has to be shipped beside it.

Both return the library's path, or None after saying what went wrong.
"""
import os
import shutil
from pathlib import Path

from . import mingw, places
from .shell import has, newest, output_of, read, run, say, version_line

EVERY_NATIVE = Path(__file__).with_name("every_native.sharp")


def build_for_linux(installed=False):
    """installed=True: for the installed Sharp, always (also when the work folder has a build)."""
    cxx = os.environ.get("CXX") or "g++"
    if not has("sdl2-config"):
        say("SDL2's development files are missing:  sudo apt install libsdl2-dev")
        return None

    # ---- which Sharp: the one being worked on, or an installed one
    # (the installed `sharpc` adds its own library itself - giving it another -L would load the
    #  whole library twice, and every function would be there two times)
    install = None
    if not installed and places.VM.exists() and places.COMPILER.exists():
        write_bridge = [places.VM, places.COMPILER, "-L", places.LIBRARY_SOURCE]
        native = places.LIBRARY_SOURCE / "std" / "guikit" / "platform" / "native"
        out = places.LINUX_GUI_LIBRARY.parent
        say("for the Sharp being worked on (the compiler in %s)" % places.WORK)
    else:
        install = places.installed_folder()
        if not (install / "bin" / "sharpc").exists():
            found = shutil.which("sharpc")
            if not found:
                say("no Sharp to build it for: install Sharp first (python3 build-scripts/install_from_source.py)")
                return None
            install = Path(found).resolve().parent.parent
        write_bridge = [install / "bin" / "sharpc"]
        native = install / "lib" / "std" / "guikit" / "platform" / "native"
        out = places.REPO / "build" / "gui"
        say("for the Sharp installed in %s (%s)" % (install, version_line(install / "bin" / "sharp")))
    if not native.is_dir():
        say("no GUI sources at %s" % native)
        return None
    out.mkdir(parents=True, exist_ok=True)

    # ---- 1. the bridge
    shutil.rmtree(places.GUI_BRIDGE, ignore_errors=True)
    places.GUI_BRIDGE.parent.mkdir(parents=True, exist_ok=True)
    if not _write_bridge(write_bridge, out):
        return None

    # ---- 2. the library
    sdl_compile = output_of(["sdl2-config", "--cflags"]).text.split()
    sdl_link = output_of(["sdl2-config", "--libs"]).text.split()
    target = out / "sharpgui.so"
    target.unlink(missing_ok=True)
    run([cxx, "-shared", "-fPIC", "-std=c++17", "-O2", "-w", "-I", places.GUI_BRIDGE, "-I", native, *sdl_compile,
         places.GUI_BRIDGE / "sharpgui_sni.cpp", *sorted(native.glob("*.cpp")), "-o", target, *sdl_link],
        log=out / "native_build.txt")
    if not _built(target, out):
        return None

    # ---- an installed Sharp: put it where std.guikit looks for it, beside the VM
    if install:
        shutil.copyfile(target, install / "bin" / "sharpgui.so")
        say("installed: %s - GUI programs run now" % (install / "bin" / "sharpgui.so"))
    else:
        say("it goes beside the sharp program (the installers put it in bin/)")
    return target


def build_for_windows():
    out = places.WINDOWS_GUI_LIBRARY.parent
    out.mkdir(parents=True, exist_ok=True)
    native = places.LIBRARY_SOURCE / "std" / "guikit" / "platform" / "native"
    sdl = Path(os.environ["SDL2"]) if os.environ.get("SDL2") else newest((places.REPO / "build" / "deps").glob("SDL2-*/x86_64-w64-mingw32"))
    crt = mingw.use()
    if sdl is None or not (sdl / "lib" / "libSDL2.a").exists():
        say("SDL2's MinGW development files were not found in build/deps/ (the top of build-scripts/steps/gui_library.py says where to get them)")
        return None

    # ---- the bridge: what the Linux build wrote. When it is not there and Sharp is installed on
    # this PC, the installed compiler writes it instead (started directly, not through sharpc.cmd).
    if not (places.GUI_BRIDGE / "sharpgui_sni.cpp").exists():
        installed = places.installed_folder()
        installed_compiler = newest((installed / "compiler").glob("sharpc-v*"))
        if installed_compiler is None:
            say("no bridge in %s: build the Linux GUI library first, inside WSL (python3 build-scripts/build.py gui)" % places.GUI_BRIDGE)
            return None
        if not _write_bridge([installed / "bin" / "sharp.exe", installed_compiler, "-L", places.LIBRARY_SOURCE], out):
            return None
    else:
        _say_bridge()

    # ---- the library.  -static: SDL2 and the C++ runtime go INTO the dll; what follows -lSDL2 is
    # what SDL2 itself needs from Windows
    from_windows = ["-lm", "-ldinput8", "-ldxguid", "-ldxerr8", "-luser32", "-lgdi32", "-lwinmm", "-limm32", "-lole32",
                    "-loleaut32", "-lshell32", "-lsetupapi", "-lversion", "-luuid"]
    target = places.WINDOWS_GUI_LIBRARY
    target.unlink(missing_ok=True)
    run(["g++", "-shared", "-std=c++17", "-O2", "-w", *crt, "-I", places.GUI_BRIDGE, "-I", native,
         "-I", sdl / "include", "-I", sdl / "include" / "SDL2",
         places.GUI_BRIDGE / "sharpgui_sni.cpp", *sorted(native.glob("*.cpp")), "-o", target,
         "-static", "-L", sdl / "lib", "-lSDL2", *from_windows],
        log=out / "native_build.txt")
    if not _built(target, out):
        return None
    say("it goes beside sharp.exe (the installer puts it in bin\\)")
    return target


def _write_bridge(compile_command, out):
    """Step 1: the compiler writes sharpgui_sni.cpp / .h into build/gui/glue. True when it did."""
    log = out / "bridge_compile.txt"
    run([*compile_command, EVERY_NATIVE, "-j", "1", "-sni", places.GUI_BRIDGE, "-o", out / "every_native"], log=log)
    if not (places.GUI_BRIDGE / "sharpgui_sni.cpp").exists():
        say("the bridge was not written:", *[line for line in read(log).splitlines() if line][:20])
        return False
    _say_bridge()
    return True


def _say_bridge():
    functions = sum(1 for line in read(places.GUI_BRIDGE / "sharpgui_sni.h").splitlines() if "sharpgui_" in line)
    say("bridge: %d native functions in %s" % (functions, places.GUI_BRIDGE))


def _built(target, out):
    if not target.exists():
        say("the library did not build:", *[line for line in read(out / "native_build.txt").splitlines() if "error" in line][:20])
        return False
    say("built: %s   (%d bytes)" % (target, target.stat().st_size))
    return True
