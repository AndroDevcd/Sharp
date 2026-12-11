"""
WINDOWS: finds the MinGW g++ that builds sharp.exe, sdb.exe and sharpgui.dll.

    MINGW=<folder>   the folder with g++.exe. Given by you, or found here: the MinGW that ships with
                     CLion, in a Toolbox install or in the newest CLion under Program Files.

THE C LIBRARY. A MinGW is built for one of Windows' two C libraries (the old msvcrt or the newer
UCRT). The one in CLion 2026 has libraries built for UCRT, but g++ links against msvcrt unless told
otherwise, and then -static ends in `undefined reference to __intrinsic_setjmpex`. So a small
threaded program is linked here: when it works as it is nothing is added, and when it needs
-mcrtdll=ucrt that is the flag every compile and link then gets. (UCRT is part of Windows 10 and later.)

(The bash tests of tests/cffi find the same compiler with tests/cffi/mingw.sh.)
"""
import os
import shutil
import tempfile
from pathlib import Path

from .shell import fail, output_of

PROBE = """#include <thread>
#include <cstdio>
int main() { std::thread t([] { char b[8]; snprintf(b, 8, "%d", 1); }); t.join(); }
"""

_found = None       # (folder, flags) once found: looking takes two links


def _folder():
    """The folder with g++.exe, or None."""
    if os.environ.get("MINGW"):
        given = Path(os.environ["MINGW"])
        return given if (given / "g++.exe").exists() else None
    toolbox = Path(os.environ.get("LOCALAPPDATA", "")) / "Programs" / "CLion" / "bin" / "mingw" / "bin"
    if (toolbox / "g++.exe").exists():
        return toolbox
    installed = sorted(Path("C:/Program Files/JetBrains").glob("CLion*/bin/mingw/bin"), key=_version_of)
    return installed[-1] if installed and (installed[-1] / "g++.exe").exists() else None


def _version_of(path):
    """ "CLion 2026.1.2" -> [2026, 1, 2]: so that the newest sorts last."""
    return [int(number) for number in "".join(c if c.isdigit() else " " for c in str(path)).split()]


def _links(extra):
    """Does a small threaded program link statically with these extra flags?"""
    with tempfile.TemporaryDirectory() as probe:
        source = Path(probe) / "probe.cpp"
        source.write_text(PROBE)
        return output_of(["g++", "-std=c++17", "-static", "-pthread", *extra, source, "-o", Path(probe) / "probe.exe"]).ok


def problem():
    """ "" when a MinGW is here; else what is missing, in words (for the lists of missing tools)."""
    if _folder() is None:
        return "no g++.exe was found: CLion ships a MinGW, or install any MinGW-w64 and set MINGW=<the folder with g++.exe>"
    return ""


def use():
    """
    Puts the MinGW on the PATH (so `g++` and `windres` are its) and returns the flags every
    compile and link needs for the C library: [] or ["-mcrtdll=ucrt"]. Stops when there is none.
    """
    global _found
    if _found is None:
        folder = _folder()
        if folder is None:
            fail(problem())
        os.environ["PATH"] = str(folder) + os.pathsep + os.environ["PATH"]
        if shutil.which("g++") is None:
            fail("g++.exe in %s cannot be started" % folder)
        if _links([]):
            _found = (folder, [])
        elif _links(["-mcrtdll=ucrt"]):
            _found = (folder, ["-mcrtdll=ucrt"])
        else:
            fail("this MinGW cannot link a static program (%s)" % folder)
    return list(_found[1])
