"""
BUILDS THE VM (`sharp`) AND THE DEBUGGER (`sdb`) from their C++, on the machine this runs on:
a Linux PC, WSL, a Raspberry Pi - or Windows, with a MinGW g++ (mingw.py).

    build_vm(...)         runtime/            ->  sharp   (sharp.exe)
    build_vm_debug(...)   the same, with -DSHARP_DEBUG_VM  ->  sharp   (sharp.exe) in a folder of its own: THE DEBUG VM
    build_sdb(...)        the same sources with debugger/ compiled in  ->  sdb   (sdb.exe)

WHAT THEY ARE CALLED WHERE THEY ARE INSTALLED: sharp-vm and sharp-vm-debug (places.VM_PROGRAM, VM_DEBUG_PROGRAM). The command
`sharp` there is the starter, which runs the first - or the second when its first word is `--debug`. THE DEBUG VM is the VM
with everything that watches it at work compiled in (runtime/stdimports.h, SHARP_DEBUG_VM): the collector's log and stress,
the VM's own counters, the map of the machine code and the count of every instruction. The VM people run carries none of it.

Both take
    sources   the folder to compile: the repository, or a COPY of it (from WSL, a copy on Linux's
              own disk compiles many times faster than /mnt/c: places.py)
    out       where the object files and the program go
    flags     more flags for the C++ compiler:  ["-O3"], ["-DSHARP_TYPE_CHECK"]
and read from the environment
    CXX=<compiler>    the C++ compiler (default g++; a cross compiler builds for another CPU)
    JOBS=<n>          how many files are compiled at once
    LDFLAGS=<flags>   more flags for the link step
    SHARP_NO_JIT=1    build without the machine-code compiler even where there is one

They return the program's path, or None after saying what went wrong.

THE BUILD IS INCREMENTAL. A file is compiled again when it, or ANY header of the VM, is newer than
its object file. Change the flags and everything is compiled again. Only the third-party assembler
library (runtime/jit/asmjit) and the libraries in C (PCRE2 and yyjson, runtime/interrupts/native) are
left alone when a VM header changes: they include none of them.
(A build that mixes old and new objects is worse than a slow one: an object that kept an old
layout after a header change made the VM crash reading files.)

WHAT DEPENDS ON THE CPU: the machine-code compiler (the JIT). It exists for
    64-bit x86          runtime/jit/x64             with the AsmJit library
    64-bit ARM          runtime/jit/arm, arm64/     with the AsmJit library
    32-bit ARM          runtime/jit/arm, arm32/     (hard float, a Raspberry Pi's system; no library)
    32-bit x86          none (CXX='g++ -m32', platform linux-x86): the interpreter runs everything
On every other CPU those files are left out and the interpreter runs everything.

THE DEBUGGER is the VM's own sources with debugger/ compiled in and -DSHARP_DEBUGGER_ set
(debugger/hooks.h says how the two are one code base), built without the JIT: the interpreter runs
everything, which is where the debugger's hooks are. Its objects are its own folder's: the VM's are
compiled without the hooks.

HUNTING A MEMORY BUG (a crash in a place that makes no sense): build a second VM with the address
sanitizer, which stops at the first write outside a block and says where it was allocated -
    OUT=build/linux-vm-asan LDFLAGS=-fsanitize=address python3 build-scripts/build.py vm -fsanitize=address -fno-omit-frame-pointer -g -O1
"""
import os
import shlex
import shutil
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from . import mingw, places
from .shell import cores, has, machine_memory_mb, output_of, read, say, version_line

# the folders of the VM whose .cpp files are all compiled, on every CPU
ALWAYS = ["runtime/*.cpp", "runtime/error/*.cpp", "runtime/interrupts/*.cpp", "runtime/exe/*.cpp",
          "runtime/memory/*.cpp", "runtime/reflect/*.cpp", "runtime/sni/*.cpp", "runtime/cffi/*.cpp",
          "runtime/multitasking/*/*.cpp", "runtime/types/*.cpp", "runtime/jit/*.cpp",
          "runtime/telemetry/*.cpp", "runtime/opcode/*.cpp", "runtime/util/*.cpp",
          "runtime/interrupts/native/*.cpp", "runtime/native_library/*.cpp",
          "runtime/interrupts/native/pcre2/src/*.c", "runtime/interrupts/native/yyjson/*.c",
          # libraries of others, one folder each (their licence beside them): runtime/third_party/<name>/ - the .c and .cpp files
          # at the top of it, and one and two folders down (src/, src/lib/)
          "runtime/third_party/*/*.c", "runtime/third_party/*/*.cpp", "runtime/third_party/*/*/*.c", "runtime/third_party/*/*/*.cpp",
          "runtime/third_party/*/*/*/*.c", "runtime/third_party/*/*/*/*.cpp"]
# THE LIBRARIES IN C, each as its authors publish it: PCRE2 (regular expressions, runtime/interrupts/native/pcre2)
# and yyjson (the reading of JSON, runtime/interrupts/native/yyjson). A .c file is compiled as C by the same
# compiler, with these flags in place of the VM's own (the -D and -I are PCRE2's; yyjson needs none).
C_FLAGS = ["-x", "c", "-O2", "-w", "-DHAVE_CONFIG_H", "-DPCRE2_CODE_UNIT_WIDTH=8", "-DPCRE2_STATIC",
           "-Iruntime/interrupts/native/pcre2/src", "-Iruntime/third_party"]
# the libraries of others: none of them includes a header of the VM, so a change of one leaves them alone
THIRD_PARTY = ("runtime/jit/asmjit/", "runtime/interrupts/native/pcre2/", "runtime/interrupts/native/yyjson/", "runtime/third_party/")
ASSEMBLER_LIBRARY = ["runtime/jit/asmjit/src/asmjit/core/*.cpp", "runtime/jit/asmjit/src/asmjit/arm/*.cpp",
                     "runtime/jit/asmjit/src/asmjit/x86/*.cpp"]


def build_vm(sources=None, out=None, flags=(), jobs=None):
    """Builds `sharp`. Default: straight from the repository into build/linux-vm (Windows: cmake-build-windows-vm)."""
    by_default = out is None
    if out is None:
        out = places.WINDOWS_VM.parent if places.ON_WINDOWS else places.REPO / "build" / "linux-vm"
    built = _build("sharp", "runtime/entry/main.cpp", [], bool(os.environ.get("SHARP_NO_JIT")),
                   Path(sources or places.REPO), Path(out), list(flags), jobs)
    # the Windows starter (bin\sharp.exe of an install) is built wherever the Windows VM is: a few seconds
    if built and by_default and places.ON_WINDOWS and build_shim() is None:
        return None
    return built


def build_vm_debug(sources=None, out=None, flags=(), jobs=None):
    """
    Builds the debug VM: the VM's sources with -DSHARP_DEBUG_VM, into a folder of its own (its objects are not the VM's).
    Default: straight from the repository into build/linux-vm-debug (Windows: cmake-build-windows-vm-debug).
    """
    if out is None:
        out = places.WINDOWS_VM_DEBUG.parent if places.ON_WINDOWS else places.REPO / "build" / "linux-vm-debug"
    return _build("sharp", "runtime/entry/main.cpp", [], bool(os.environ.get("SHARP_NO_JIT")),
                  Path(sources or places.REPO), Path(out), ["-DSHARP_DEBUG_VM", *flags], jobs)


SHIM_SOURCE = places.ZIP_CONTENTS / "windows" / "shim" / "sharp_shim.c"


def build_shim(target=None):
    """
    Windows: the starter, build-scripts/zip-contents/windows/shim/sharp_shim.c, as cmake-build-windows-vm/starter.exe
    (a few KB, no C library: it only reads `current` and starts versions\\<version>\\sharp-vm.exe - sharp-vm-debug.exe when its
    first word is --debug). Installed as
    bin\\sharp.exe and as bin\\sdb.exe. Returns its path, or None after saying what went wrong.
    """
    crt = mingw.use()
    target = Path(target or places.WINDOWS_SHIM)
    target.parent.mkdir(parents=True, exist_ok=True)
    target.unlink(missing_ok=True)
    # (-nostdlib: only kernel32; the C library flags of mingw.use() matter to nothing linked here)
    said = output_of(["g++", "-x", "c", "-Os", "-s", "-Wall", "-nostdlib", "-ffreestanding", "-mconsole", "-e", "shim_start",
                      SHIM_SOURCE, "-o", target, "-lkernel32"])
    if not target.exists():
        say("the starter (sharp_shim.c) did not build:", *said.text.splitlines()[:10])
        return None
    say("built: %s   (%d bytes)" % (target, target.stat().st_size))
    return target


def build_sdb(sources=None, out=None, flags=(), jobs=None):
    """Builds `sdb`. Default: straight from the repository into build/linux-sdb (Windows: cmake-build-windows-sdb)."""
    if out is None:
        out = places.WINDOWS_SDB.parent if places.ON_WINDOWS else places.REPO / "build" / "linux-sdb"
    return _build("sdb", "debugger/main.cpp", ["debugger/*/*.cpp"], True,
                  Path(sources or places.REPO), Path(out), ["-DSHARP_DEBUGGER_", *flags], jobs)


def jobs_for_a_small_machine():
    """
    WSL's usual 3 GB is not enough for the 6 compiles at once that the memory alone would allow
    (-O3 on the VM's largest files takes over 500 MB each): 3 at a time below 4 GB.
    None = no opinion (the build chooses by cores and memory), also when JOBS says it.
    """
    if not os.environ.get("JOBS") and not places.ON_WINDOWS and machine_memory_mb() < 4000:
        return 3
    return None


# ---------------------------------------------------------------------------------------------

def _build(program, main, more_sources, without_jit, sources, out, flags, jobs):
    out.mkdir(parents=True, exist_ok=True)
    machine = _Machine(without_jit)
    if machine.problem:
        say(machine.problem)
        return None
    compile_flags = machine.compile_flags + flags
    jobs = jobs or int(os.environ.get("JOBS") or machine.jobs)
    say("building %s for %s   (machine-code compiler: %s; %d at a time)"
        % (program, machine.name, "yes" if machine.jit_folder else "no - interpreter only", jobs))

    # other flags than last time: every object is compiled again
    flags_line = " ".join([machine.cxx, *compile_flags])
    if read(out / "flags.txt").strip() != flags_line:
        for stale in out.glob("*.o"):
            stale.unlink()
        (out / "flags.txt").write_text(flags_line + "\n")

    files = _files(sources, [main, *more_sources, *ALWAYS, *machine.jit_sources])
    objects = {file: out / (file.replace("/", "_").replace(" ", "_") + ".o") for file in files}
    # an object whose source is no longer in the list (a removed file, or the JIT's after a switch) must not be linked
    for old in out.glob("*.o"):
        if old not in objects.values():
            old.unlink()

    newest_header = _newest_header(sources)

    def compile_one(file):
        source, target = sources / file, objects[file]
        third_party = file.startswith(THIRD_PARTY)
        up_to_date = (target.exists() and source.stat().st_mtime <= target.stat().st_mtime
                      and (third_party or newest_header <= target.stat().st_mtime))
        if up_to_date:
            return
        how = [*C_FLAGS, *machine.c_flags] if file.endswith(".c") else compile_flags
        said = output_of([*machine.cxx_cmd, *how, "-c", file, "-o", target], cwd=sources)
        Path(str(target) + ".err").write_text(said.text, encoding="utf-8")
        if not said.ok:
            target.unlink(missing_ok=True)
            mistakes = [line for line in said.text.splitlines() if "error" in line][:8]
            say("FAILED: %s" % file, *mistakes)

    with ThreadPoolExecutor(max_workers=jobs) as pool:
        list(pool.map(compile_one, files))

    built = [target for target in objects.values() if target.exists()]
    say("compiled: %d of %d files" % (len(built), len(files)))
    if len(built) != len(files):
        say("%s was not linked: fix the files marked FAILED above (the whole message of each is in %s/<file>.o.err)" % (program, out))
        return None

    target = out / (program + machine.program_ending)
    target.unlink(missing_ok=True)
    # (which of the three programs this is: Windows is told its name - "Sharp Runtime", "... (debug)", "Sharp Debugger")
    which = ["-DSHARP_RC_SDB"] if program == "sdb" else ["-DSHARP_RC_DEBUG_VM"] if "-DSHARP_DEBUG_VM" in flags else []
    more_to_link = machine.before_linking(sources, out, which)
    if more_to_link is None:
        return None
    # the objects go in a response file: with some hundreds of them the command line is longer than Windows allows
    response = out / "link_objects.rsp"
    response.write_text("\n".join('"%s"' % Path(obj).as_posix() for obj in sorted(built)) + "\n")
    linked = output_of([*machine.cxx_cmd, *machine.link_first, "-o", target, "@" + response.as_posix(), *more_to_link, *machine.link_last])
    for line in [line for line in linked.text.splitlines() if "warning" not in line][:20]:
        print(line)
    if not target.exists():
        say("%s did not link" % program)
        return None
    say("built: %s   (%s)" % (target, version_line(target)))
    return target


def _files(sources, patterns):
    """The .cpp (and .c) files the patterns name, as paths from the sources' top with / in them."""
    files = []
    for pattern in patterns:
        files += sorted(path.relative_to(sources).as_posix() for path in sources.glob(pattern))
    return files


def _newest_header(sources):
    """When the newest header of the VM or the debugger was changed (not a header of a library of others)."""
    newest = 0.0
    for top in ("runtime", "debugger"):
        for header in (sources / top).rglob("*.h"):
            if not any(folder in header.as_posix() for folder in THIRD_PARTY):
                newest = max(newest, header.stat().st_mtime)
    return newest


class _Machine:
    """What differs by the system and the CPU that is built FOR: the compiler, its flags, the JIT's files."""

    def __init__(self, without_jit):
        self.problem = ""
        if places.ON_WINDOWS:
            self._windows(without_jit)
        else:
            self._linux(without_jit)

    def _linux(self, without_jit):
        # CXX may be a compiler and flags: CXX='g++ -m32' builds the 32-bit x86 VM
        self.cxx = os.environ.get("CXX") or "g++"
        self.cxx_cmd = shlex.split(self.cxx)
        if not has(self.cxx_cmd[0]):
            self.problem = "no C++ compiler `%s`:  sudo apt install g++" % self.cxx
            return
        # what the compiler builds FOR: x86_64-linux-gnu, arm-linux-gnueabihf ...
        self.name = output_of([*self.cxx_cmd, "-dumpmachine"]).first_line()
        if "-m32" in self.cxx_cmd and self.name.startswith("x86_64"):
            self.name = "i686-linux-gnu"        # (g++ -m32 still says x86_64: it builds the 32-bit mode of the same CPU)
        self.program_ending = ""
        self._choose_jit(without_jit)
        # runtime/glibc_compat.h in every compile: the program runs on glibc 2.35 (Ubuntu 22.04) and newer
        # although it is built on a newer one (why and how to check: the top of that header)
        compat = ["-include", "runtime/glibc_compat.h"]
        # 32-bit systems (x86 and ARM): 64-bit file offsets and inode numbers (without them stat() fails with EOVERFLOW on a
        # file system whose inode numbers do not fit in 32 bits - WSL's /mnt/c, many network disks - and a file over 2 GB
        # cannot be opened)
        large_files = ["-D_FILE_OFFSET_BITS=64"] if self.name.startswith(("i686", "arm")) else []
        self.compile_flags = ["-std=c++17", "-O2", "-w", "-pthread", *compat, *large_files, *self.jit_flags]
        self.c_flags = ["-pthread", *compat, *large_files]
        self.link_first = []
        self.link_last = ["-pthread", "-ldl", "-lrt", "-lm", *os.environ.get("LDFLAGS", "").split()]
        # 64-bit numbers shared between threads need a helper library on 32-bit CPUs
        if not self.name.startswith(("x86_64", "aarch64")):
            self.link_last.append("-latomic")
        # one compile per core, but not more than the memory allows (a compile takes up to ~400 MB;
        # a Raspberry Pi 2 has 4 cores and 1 GB - it gets 2)
        self.jobs = max(1, min(cores(), machine_memory_mb() // 450))

    def _windows(self, without_jit):
        crt = mingw.use()
        self.cxx = "g++"
        self.cxx_cmd = ["g++"]
        self.name = "Windows x64"
        self.program_ending = ".exe"
        self._choose_jit(without_jit, machine="x86_64")
        # __USE_MINGW_ANSI_STDIO: MinGW's own printf family instead of the old Windows C library's, which does
        # not format every decimal the way Linux does (very large and very small numbers lose their last
        # digits there: the library's json numbers then do not read back as what was written)
        self.compile_flags = ["-std=c++17", "-O3", "-w", "-pthread", *self.jit_flags, "-D__USE_MINGW_ANSI_STDIO=1", *crt]
        self.c_flags = ["-pthread", "-D__USE_MINGW_ANSI_STDIO=1", *crt]
        # -static: the .exe needs no MinGW DLL beside it, so it can be copied to a machine that has no compiler
        self.link_first = ["-static", *crt]
        # (-lws2_32: sockets, for sdb's machine mode; the VM itself uses none of it)
        self.link_last = ["-pthread", "-lm", "-lpsapi", "-lws2_32"]
        self.jobs = 6

    def _choose_jit(self, without_jit, machine=None):
        machine = machine or self.name
        self.jit_folder, with_library = None, False
        if not without_jit:
            if machine.startswith("x86_64"):
                self.jit_folder, with_library = "x64", True
            elif machine.startswith("aarch64"):
                self.jit_folder, with_library = "arm", True
            elif machine.startswith("arm") and "gnueabihf" in machine:
                self.jit_folder, with_library = "arm", False        # 32-bit ARM: the same folder, its own assembler
        if self.jit_folder is None:
            self.jit_flags, self.jit_sources = ["-DSHARP_NO_JIT"], []
            return
        self.jit_flags = ["-DASMJIT_STATIC"] if with_library else []
        self.jit_sources = ["runtime/jit/%s/*.cpp" % self.jit_folder, "runtime/jit/%s/*/*.cpp" % self.jit_folder]
        # the optimizing compiler, above the machine's own (its files leave themselves out where it does not exist yet)
        self.jit_sources += ["runtime/jit/optimizing/*.cpp", "runtime/jit/optimizing/*/*.cpp"]
        if with_library:
            self.jit_sources += ASSEMBLER_LIBRARY

    def before_linking(self, sources, out, which=()):
        """
        What is linked in besides the objects. Windows: the program's resources - its manifest, and what Windows calls
        it ("Sharp Runtime"; `which`: the word that says it is the debug VM or sdb). None = it failed (said).
        """
        if not places.ON_WINDOWS:
            return []
        # the manifest (runtime/entry/windows: file names, arguments and the environment are UTF-8) and the description.
        # windres is run inside that folder with plain names: it cannot be given a path with a blank in it
        folder = sources / "runtime" / "entry" / "windows"
        # the VM's version, for the resource: a file beside it for as long as windres runs (4.1.15r21 -> 4,1,15,21)
        version = places.vm_version()
        numbers = ([int(part) for part in "".join(c if c.isdigit() else " " for c in version).split()] + [0, 0, 0, 0])[:4]
        (folder / "sharp_version.h").write_text('#define SHARP_RC_VERSION %s\n#define SHARP_RC_VERSION_TEXT "%s\\0"\n'
                                                % (",".join(str(n) for n in numbers), version))
        made = output_of(["windres", *which, "sharp.rc", "-O", "coff", "-o", "manifest.res"], cwd=folder)
        (folder / "sharp_version.h").unlink(missing_ok=True)
        if not made.ok or not (folder / "manifest.res").exists():
            say("the resources were not compiled (windres, runtime/entry/windows/sharp.rc)", *made.text.splitlines()[:5])
            return None
        shutil.move(str(folder / "manifest.res"), str(out / "manifest.res"))
        return [out / "manifest.res"]
