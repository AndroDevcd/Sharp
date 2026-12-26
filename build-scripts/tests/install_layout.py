#!/usr/bin/env python3
"""
THE SIDE-BY-SIDE INSTALL, TESTED: the installers, the uninstallers and the starters of build-scripts/zip-contents.

    python build-scripts\\tests\\install_layout.py            Windows (win-install.cmd, the starter shim)
    python3 build-scripts/tests/install_layout.py           Linux / WSL (unix-install.sh, the starter script)
    ... --timing                                            also: 50 runs through the starter against 50 direct

Nothing here touches the Sharp installed on this machine (%LOCALAPPDATA%\\Sharp, ~/.sharp): every install goes
into a temporary root (the installers' /root and --root). The installed Sharp is only READ: its VM, compiler and
library are copied into small FAKE releases (9.9.9 and 9.9.10), which the installers then install for real - the
proof at the end of an installer (compile and run hello, `hone --version`) runs for each of them. The Windows
starter (zip-contents/windows/shim/sharp_shim.c) is built here with the MinGW (steps/vm.py: build_shim).

Checks: the layout, `current`, arguments (with blanks, empty), output, input, the exit code, SHARP_VERSION, two
versions beside each other, switching `current` by hand, the messages when `current` is missing or names a version
that is not there, installing the same version again, a running program (Windows locks its sharp.exe), the move of
an old flat install, and the uninstaller keeping packages and github.token.
"""
import os
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[1]
sys.path.insert(0, str(REPO / "build-scripts"))
from steps import places                                    # noqa: E402

WINDOWS = os.name == "nt"
ZIP_CONTENTS = REPO / "build-scripts" / "zip-contents"
PASSED, FAILED = [], []


def check(name, ok, detail=""):
    (PASSED if ok else FAILED).append(name)
    print("  %s  %s%s" % ("ok  " if ok else "FAIL", name, "" if ok else "   <- " + str(detail)[:600]))
    return ok


def clean_env(**more):
    env = {k: v for k, v in os.environ.items() if k not in ("SHARP_VERSION", "SHARP_INSTALL_ROOT", "SHARP_ROOT", "HONE_HOME")}
    env.update(more)
    return env


def run(command, **kw):
    kw.setdefault("env", clean_env())
    return subprocess.run([str(c) for c in command], capture_output=True, text=True, encoding="utf-8", errors="replace", **kw)


# ---------------------------------------------------------------------------------------------
# what is copied into the fake releases: the installed Sharp's VM, compiler and library (read only)
# ---------------------------------------------------------------------------------------------

def real_parts():
    root = places.installed_folder()
    here = places.installed_version_folder(root)
    name = "sharp.exe" if WINDOWS else "sharp"
    # (the VM of the version in use: sharp-vm, or sharp in a version from before the VM had two programs)
    vm = next((p for p in (places.installed_vm(here), here / "bin" / name, root / "bin" / name) if p.is_file() and p.stat().st_size > 500000), None)
    compilers = [p for p in sorted((here / "compiler").glob("sharpc-v*")) if "unoptimized" not in p.name and "debug" not in p.name]
    if not WINDOWS and places.VM.exists() and places.COMPILER.exists():       # the work folder's build
        return places.VM, places.COMPILER, places.STDLIB
    if vm is None or not compilers or not (here / "lib").is_dir():
        sys.exit("install_layout.py: needs an installed Sharp to copy a VM, a compiler and a library from (%s)" % here)
    return vm, compilers[-1], here / "lib"


def this_platform():
    """the platform word of the machine this runs on (what the zips and `platform: ...` lines use); the pointer size is the userland's"""
    import platform as the_platform
    if WINDOWS:
        return "windows-x64"
    machine, bits = the_platform.machine().lower(), 64 if sys.maxsize > 2 ** 32 else 32
    if machine in ("x86_64", "amd64"):
        return "linux-x64" if bits == 64 else "linux-x86"
    if machine in ("aarch64", "arm64"):
        return "linux-arm64" if bits == 64 else "linux-arm32"
    if machine.startswith(("armv7", "armv8", "arm")):
        return "linux-arm32"
    return "linux-x86" if machine.startswith("i") else "unknown"


def fill(template, target, version, crlf):
    text = template.read_text(encoding="utf-8").replace("\r\n", "\n").replace("@VERSION@", version)
    with open(target, "w", encoding="utf-8", newline="\r\n" if crlf else "\n") as file:
        file.write(text)


def compile_program(vm, compiler, lib, source, target):
    made = run([vm, compiler, "-installed-stdlib", lib, source, "-o", target])
    if not Path(target).exists():
        sys.exit("install_layout.py: could not compile %s:\n%s%s" % (source, made.stdout, made.stderr))


def make_release(base, version, vm, compiler, lib, probe, shim, hone=True):
    """A small release folder, shaped like what package.py packs; its VM, compiler and library are real."""
    top = base / ("sharp-" + version)
    for part in ("windows", "linux", "shared/compiler", "shared/examples"):
        (top / part).mkdir(parents=True)
    (top / "VERSION.txt").write_text("Sharp %s\r\n\r\nthe fake release of install_layout.py\r\n" % version, encoding="utf-8")
    shutil.copytree(lib, top / "shared" / "lib")
    shutil.copy(compiler, top / "shared" / "compiler" / ("sharpc-v" + version))
    shutil.copy(compiler, top / "shared" / "compiler" / ("sharpc-unoptimized-v" + version))
    fill(ZIP_CONTENTS / "shared" / "examples" / "hello.sharp", top / "shared" / "examples" / "hello.sharp", version, False)
    if hone:
        (top / "shared" / "hone").mkdir()
        shutil.copy(probe, top / "shared" / "hone" / "hone-v0.1.0")      # the probe stands in for hone
    for name in ("win-install.cmd", "win-uninstall.cmd", "sharpc.cmd", "hone.cmd"):
        fill(ZIP_CONTENTS / "windows" / name, top / "windows" / name, version, True)
    for name in ("unix-install.sh", "unix-uninstall.sh", "sharpc", "hone", "starter"):
        fill(ZIP_CONTENTS / "linux" / name, top / "linux" / name, version, False)
        (top / "linux" / name).chmod(0o755)
    # the VM, and - the same program standing in for it - the debug VM, which says its name when asked (probe: `which`)
    shutil.copy(vm, top / "windows" / "sharp-vm.exe" if WINDOWS else top / "linux" / "sharp-vm")
    shutil.copy(vm, top / "windows" / "sharp-vm-debug.exe" if WINDOWS else top / "linux" / "sharp-vm-debug")
    if shim:
        shutil.copy(shim, top / "windows" / "starter.exe")
    return top


def install(release, root, *more):
    if WINDOWS:
        return run([release / "windows" / "win-install.cmd", "/quiet", "/root", root, *more])
    return run(["sh", release / "linux" / "unix-install.sh", "--root", root, *more])


def uninstall(release, root):
    if WINDOWS:
        return run([release / "windows" / "win-uninstall.cmd", "/quiet", "/root", root])
    return run(["sh", release / "linux" / "unix-uninstall.sh", "--root", root])


def tree(folder):
    return sorted((p.relative_to(folder).as_posix(), p.stat().st_size) for p in Path(folder).rglob("*") if p.is_file())


def main(argv):
    vm, compiler, lib = real_parts()
    print("copying from: VM %s, compiler %s, library %s" % (vm, compiler.name, lib))
    work = Path(tempfile.mkdtemp(prefix="sharp_layout_"))
    try:
        shim = None
        if WINDOWS:
            from steps import vm as vm_steps
            shim = vm_steps.build_shim(work / "starter.exe")
            if shim is None:
                sys.exit("install_layout.py: the starter did not build")
        probe = work / "probe"
        compile_program(vm, compiler, lib, HERE / "probe.sharp", probe)
        r1 = make_release(work / "zips", "9.9.9", vm, compiler, lib, probe, shim)
        r2 = make_release(work / "zips", "9.9.10", vm, compiler, lib, probe, shim)
        r3 = make_release(work / "zips", "9.9.11", vm, compiler, lib, probe, shim, hone=False)
        test_everything(work, r1, r2, r3, probe, vm, argv)
    finally:
        shutil.rmtree(work, ignore_errors=True)
    print("\n%d checks: %d passed, %d FAILED" % (len(PASSED) + len(FAILED), len(PASSED), len(FAILED)))
    for name in FAILED:
        print("   FAILED: " + name)
    return 1 if FAILED else 0


def test_everything(work, r1, r2, r3, probe, vm, argv):
    exe = "sharp.exe" if WINDOWS else "sharp"                   # the VM of an install of the OLD kind, and of a version moved out of one
    vm_exe = "sharp-vm.exe" if WINDOWS else "sharp-vm"          # the VM in a version's folder
    debug_exe = "sharp-vm-debug.exe" if WINDOWS else "sharp-vm-debug"
    cmd = ".cmd" if WINDOWS else ""

    def tools(root):
        return root / "bin" / ("sharp" + (".exe" if WINDOWS else "")), root / "bin" / ("sharpc" + cmd), root / "bin" / ("hone" + cmd)

    def said(r):
        return (r.stdout + r.stderr)

    # ------------------------------------------------------------------ 1. a first install
    print("== a first install, into a root with a blank in its name")
    root = work / "my sharp root"
    r = install(r1, root)
    check("install 9.9.9: exit 0 (its own proof compiled and ran hello, and asked hone)", r.returncode == 0, said(r))
    check("the proof says Hello from Sharp", "Hello from Sharp" in r.stdout, r.stdout)
    sharp, sharpc, hone = tools(root)
    v1 = root / "versions" / "9.9.9"
    check("layout: bin has the starters", all(p.is_file() for p in (sharp, sharpc, hone, root / "bin" / ("sdb" + (".exe" if WINDOWS else "")))), os.listdir(root / "bin"))
    check("layout: versions/9.9.9 is whole", all((v1 / n).exists() for n in (vm_exe, debug_exe, "compiler", "lib", "examples/hello.sharp", "VERSION.txt", "hone/hone-v0.1.0")), os.listdir(v1))
    check("layout: the version has no program called sharp (the command is the starter)", not (v1 / exe).exists(), os.listdir(v1))
    check("current says 9.9.9 (no newline needed)", (root / "current").read_text().strip() == "9.9.9", (root / "current").read_text())
    check("no .part or .old left behind", not [p for p in (root / "versions").iterdir() if p.name.endswith((".part", ".old"))])
    check("nothing of the old flat layout in the root", not any((root / n).exists() for n in ("compiler", "lib", "examples", "VERSION.txt")))
    check("the starter is small (a few KB)" if WINDOWS else "the starter is a script", sharp.stat().st_size < 16384, sharp.stat().st_size)

    # ------------------------------------------------------------------ 2. the starter forwards everything
    print("== the starter forwards arguments, output, input, exit code")
    probe_out = work / "probe_program"
    made = run([sharpc, HERE / "probe.sharp", "-o", probe_out])
    check("bin/sharpc compiles a program with the version in use", probe_out.exists(), said(made))
    direct = run([vm, probe_out, "a", "b c", "", 'q"uote', "back\\slash\\", "50%"])
    shimmed = run([sharp, probe_out, "a", "b c", "", 'q"uote', "back\\slash\\", "50%"])
    check("arguments (blank, empty, quote, trailing backslash, %) arrive exactly as when the VM is started directly",
          shimmed.returncode == 0 and shimmed.stdout.replace("\r", "") == direct.stdout.replace("\r", "").replace("SHARP_ROOT=-", "SHARP_ROOT=" + str(root)),
          shimmed.stdout + "|" + direct.stdout)
    check("the starters tell the program SHARP_ROOT", "SHARP_ROOT=" + str(root) in shimmed.stdout.replace("\r", ""), shimmed.stdout)
    failing = run([sharp, probe_out, "fail"])
    check("the exit code of a failing program (7) is returned", failing.returncode == 7, failing.returncode)
    fed = run([sharp, probe_out, "stdin"], input="hello from stdin\n")
    check("standard input reaches the program", "got: hello from stdin" in fed.stdout, said(fed))
    asked = run([sharp, "-V"])
    check("sharp -V goes through", asked.returncode == 0 and asked.stdout.strip() == run([vm, "-V"]).stdout.strip(), said(asked))
    out_file = work / "captured.txt"
    with open(out_file, "w") as handle:
        subprocess.run([str(sharp), str(probe_out), "x"], stdout=handle, env=clean_env())
    check("output redirected to a file arrives", "[x]" in out_file.read_text(), out_file.read_text())

    # ------------------------------------------------------------------ 2a. sharp --debug: the debug VM
    print("== sharp --debug starts the version's other VM")
    debugged = run([sharp, "--debug", probe_out, "a", "b c", "", 'q"uote', "back\\slash\\", "50%"])
    check("--debug is the starter's word: the program gets the same arguments as without it",
          debugged.returncode == 0 and debugged.stdout == shimmed.stdout and "[--debug]" not in debugged.stdout, debugged.stdout + "|" + shimmed.stdout)
    later = run([sharp, probe_out, "--debug"])
    check("... only as the FIRST word: after the program it is the program's argument", "[--debug]" in later.stdout, said(later))
    # (which file ran: with the VM out of the way, --debug still runs and plain `sharp` cannot)
    (v1 / vm_exe).rename(v1 / (vm_exe + ".away"))
    only_debug, plain = run([sharp, "--debug", "-V"]), run([sharp, "-V"])
    (v1 / (vm_exe + ".away")).rename(v1 / vm_exe)
    check("sharp --debug runs sharp-vm-debug, sharp runs sharp-vm",
          only_debug.returncode == 0 and plain.returncode == 1 and "no program of that name" in plain.stderr, said(only_debug) + "|" + said(plain))
    (v1 / debug_exe).rename(v1 / (debug_exe + ".away"))
    none = run([sharp, "--debug", "-V"])
    (v1 / (debug_exe + ".away")).rename(v1 / debug_exe)
    check("a version without a debug VM says so", none.returncode == 1 and "has no debug VM" in none.stderr, said(none))
    from_hone = run([hone, "--version"])
    check("hone starter runs the hone program and sets SHARP_ROOT and HONE_HOME",
          from_hone.returncode == 0 and "SHARP_ROOT=" + str(root) in from_hone.stdout.replace("\r", "")
          and "HONE_HOME=" + str(v1) in from_hone.stdout.replace("\r", "") and "[--version]" in from_hone.stdout, from_hone.stdout + from_hone.stderr)

    # ------------------------------------------------------------------ 2b. the options file: the memory the tools get
    print("== the options file: the memory of hone, sharpc and sdb")
    options = root / "options"

    def memory_of(program, *more, **env):
        done = run([program, *more], env=clean_env(**env))
        return [line for line in done.stdout.replace("\r", "").split("\n") if line.startswith("SHARP_TOOL_MEMORY=")]

    check("no options file: hone gets 512mb", memory_of(hone, "x") == ["SHARP_TOOL_MEMORY=512mb"], memory_of(hone, "x"))
    options.write_text("# my settings\n\nmemory = 700mb\n")
    check("memory = 700mb is read (a comment and a blank line are fine)", memory_of(hone, "x") == ["SHARP_TOOL_MEMORY=700mb"], memory_of(hone, "x"))
    options.write_text("memory = 700mb\nhone.memory = 1gb   # more for hone\nsharpc.memory = 2gb\n")
    check("hone.memory beats memory, and a comment after the value is ignored", memory_of(hone, "x") == ["SHARP_TOOL_MEMORY=1gb"], memory_of(hone, "x"))
    options.write_bytes(b"hone.memory = 3gb\r\nmemory = 1gb\r\n")
    check("a file with Windows line ends is read right", memory_of(hone, "x") == ["SHARP_TOOL_MEMORY=3gb"], memory_of(hone, "x"))
    options.write_text("sharpc.memory = 2gb\nhone.memory=1gb\nhone.memory = 4gb\n")
    check("no spaces around the = are fine, and the last line of a key wins", memory_of(hone, "x") == ["SHARP_TOOL_MEMORY=4gb"], memory_of(hone, "x"))
    options.write_text("honexmemory = 9gb\nsomething.hone.memory = 8gb\n")
    check("another key that only looks alike is not taken (the dot is a dot)", memory_of(hone, "x") == ["SHARP_TOOL_MEMORY=512mb"], memory_of(hone, "x"))
    options.write_text("sharpc.memory = 1gb\n")
    check("a line for another tool is not taken", memory_of(hone, "x") == ["SHARP_TOOL_MEMORY=512mb"], memory_of(hone, "x"))
    check("the plain sharp starter is left alone (no ceiling is set for your program)",
          "SHARP_TOOL_MEMORY=-" in run([sharp, probe_out, "x"]).stdout, run([sharp, probe_out, "x"]).stdout)
    options.write_text("sharpc.memory = 8mb\n")
    small = run([sharpc, HERE / "probe.sharp", "-o", work / "probe_small"])
    check("sharpc with a ceiling far too small for the compiler stops, and does not write the program",
          not (work / "probe_small").exists(), said(small))
    options.write_text("sharpc.memory = 700mb\n")
    fine = run([sharpc, HERE / "probe.sharp", "-o", work / "probe_fine"])
    check("sharpc with 700mb compiles", fine.returncode == 0 and (work / "probe_fine").exists(), said(fine))
    if not WINDOWS:
        sdb_probe = v1 / "sdb"
        sdb_probe.write_text('#!/bin/sh\necho "SHARP_TOOL_MEMORY=$SHARP_TOOL_MEMORY"\necho "args: $*"\n')
        sdb_probe.chmod(0o755)
        sdb = root / "bin" / "sdb"
        options.unlink()
        said_sdb = run([sdb, "program"], env=clean_env(SHARP_VERSION="9.9.9")).stdout
        check("sdb gets 1gb by default, and the VM is told it (-mem 1gb before the program)", "SHARP_TOOL_MEMORY=1gb" in said_sdb and "args: -mem 1gb program" in said_sdb, said_sdb)
        options.write_text("memory = 600mb\n")
        said_sdb = run([sdb, "program"], env=clean_env(SHARP_VERSION="9.9.9")).stdout
        check("memory = 600mb is taken by sdb too", "args: -mem 600mb program" in said_sdb, said_sdb)
        options.write_text("memory = 600mb\nsdb.memory = 3gb\n")
        said_sdb = run([sdb, "program"], env=clean_env(SHARP_VERSION="9.9.9")).stdout
        check("sdb.memory beats memory", "args: -mem 3gb program" in said_sdb, said_sdb)
        sdb_probe.unlink()
    if options.exists():
        options.unlink()

    # ------------------------------------------------------------------ 3. two versions side by side
    print("== a second version beside the first")
    before = tree(v1)
    r = install(r2, root)
    check("install 9.9.10: exit 0", r.returncode == 0, said(r))
    v2 = root / "versions" / "9.9.10"
    check("both versions are there, 9.9.9 untouched", v1.is_dir() and v2.is_dir() and tree(v1) == before)
    check("current now says 9.9.10", (root / "current").read_text().strip() == "9.9.10")
    now = run([hone, "x"])
    check("hone runs from 9.9.10 (HONE_HOME)", "HONE_HOME=" + str(v2) in now.stdout.replace("\r", ""), now.stdout)
    over = run([hone, "x"], env=clean_env(SHARP_VERSION="9.9.9"))
    check("SHARP_VERSION=9.9.9 overrides current for one run", "HONE_HOME=" + str(v1) in over.stdout.replace("\r", ""), over.stdout)
    check("... and current is still 9.9.10", (root / "current").read_text().strip() == "9.9.10")
    over_c = run([sharpc, HERE / "probe.sharp", "-o", work / "probe_b"], env=clean_env(SHARP_VERSION="9.9.9"))
    check("SHARP_VERSION is honoured by sharpc", (work / "probe_b").exists(), said(over_c))
    over_s = run([sharp, "-V"], env=clean_env(SHARP_VERSION="9.9.9"))
    check("SHARP_VERSION is honoured by the sharp starter", over_s.returncode == 0 and over_s.stdout.strip() == run([vm, "-V"]).stdout.strip(), said(over_s))
    (root / "current").write_text("9.9.9")
    back = run([hone, "x"])
    check("current switched by hand to 9.9.9 -> hone runs from 9.9.9", "HONE_HOME=" + str(v1) in back.stdout.replace("\r", ""), back.stdout)
    (root / "current").write_text("9.9.9\r\n")
    back = run([hone, "x"])
    check("a current with a line end is read right", "HONE_HOME=" + str(v1) in back.stdout.replace("\r", ""), back.stdout)

    # ------------------------------------------------------------------ 4. messages
    print("== the messages")
    (root / "current").unlink()
    for name, program in (("sharp", [sharp, "-V"]), ("sharpc", [sharpc, "x.sharp"]), ("hone", [hone, "x"])):
        r = run(program)
        check("no current: %s says to run  hone sharp use <version>  and exits 1" % name,
              r.returncode == 1 and "no Sharp version is selected: run  hone sharp use <version>" in r.stderr, said(r) + " rc=%s" % r.returncode)
    (root / "current").write_text("0.7.0")
    for name, program in (("sharp", [sharp, "-V"]), ("sharpc", [sharpc, "x.sharp"]), ("hone", [hone, "x"])):
        r = run(program)
        check("current names a missing version: %s says it is not installed" % name, r.returncode == 1 and "version 0.7.0 is not installed" in r.stderr, said(r))
    (root / "current").write_text("..\\..\\evil" if WINDOWS else "../../evil")
    r = run([sharp, "-V"])
    check("a current that is not a version name is refused (it names a folder)", r.returncode == 1 and "is not a version of Sharp" in r.stderr, said(r))
    r = run([sharp, "-V"], env=clean_env(SHARP_VERSION="9.9.9"))
    check("SHARP_VERSION works with a bad current", r.returncode == 0, said(r))
    sdb_missing = run([root / "bin" / ("sdb" + (".exe" if WINDOWS else ""))], env=clean_env(SHARP_VERSION="9.9.9"))
    check("sdb of a version that has none says so", sdb_missing.returncode == 1 and "no program of that name" in sdb_missing.stderr, said(sdb_missing))
    (root / "current").write_text("9.9.10")

    # ------------------------------------------------------------------ 4b. what an OLDER hone leaves behind
    print("== a version an older hone installed")
    if not WINDOWS:
        # (the hone of 0.8.5 and before marked only `sharp` and `sdb` as programs: the VMs of a later version came without it)
        for name, program in (("sharp", [sharp, "-V"]), ("sharpc", [sharpc, "-V"]), ("hone", [hone, "x"])):
            for one in (vm_exe, debug_exe):
                (v2 / one).chmod(0o644)
            r = run(program)
            check("VMs unpacked without the execute permission: %s runs and puts it right" % name,
                  r.returncode == 0 and all(os.access(v2 / one, os.X_OK) for one in (vm_exe, debug_exe)), said(r))
    # `hone sharp update` puts the new hone.cmd over the one that is running it, and Windows goes on in the new file at the byte
    # the old one had reached: after the line that runs hone. For every hone.cmd released (0.7.1 to 0.8.5: byte 1708; 0.8.8: 1862)
    # that byte must lie in the lines of colons, which do nothing
    text = (ZIP_CONTENTS / "windows" / "hone.cmd").read_bytes().replace(b"\r\n", b"\n").replace(b"\n", b"\r\n")
    first = text.find(b"\r\n::::") + 2
    last = text.find(b"\r\nexit /b %ERRORLEVEL%\r\n")
    for was, at in (("0.7.1 to 0.8.5", 1708), ("0.8.8", 1862)):
        check("hone.cmd: the hone.cmd of %s, replaced while it runs, comes back into the lines of colons" % was,
              2 <= first <= at <= last and set(text[at:last].replace(b"\r\n", b"")) <= {ord(":")}, "colons %d..%d, back at %d" % (first, last, at))
    check("hone.cmd: its own last line never comes back to the file", b'"%HONE%" %* & call exit /b %%ERRORLEVEL%%\r\n' in text)

    # ------------------------------------------------------------------ 5. same version again, a running program
    print("== the same version again; a program that is running")
    r = install(r2, root)
    check("installing 9.9.10 again replaces it (exit 0, no .old, still whole)",
          r.returncode == 0 and not (root / "versions" / "9.9.10.old").exists() and (v2 / vm_exe).is_file(), said(r))
    runner = subprocess.Popen([str(sharp), str(probe_out), "sleep"], stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=clean_env())
    time.sleep(1.5)
    snapshot = tree(v2)
    r = install(r2, root)
    if WINDOWS:
        check("while a 9.9.10 program runs, installing 9.9.10 stops and changes nothing",
              r.returncode == 1 and "still running" in r.stdout and tree(v2) == snapshot and not (root / "versions" / "9.9.10.part").exists(), said(r))
    else:
        check("while a program runs, a replacement still works on Linux", r.returncode == 0, said(r))
    r = install(r3, root)
    check("while a program runs, installing ANOTHER version (9.9.11) works", r.returncode == 0, said(r))
    out, _ = runner.communicate(timeout=30)
    check("the program that was running finished normally", runner.returncode == 0, runner.returncode)
    check("9.9.11 (without hone) is current now", (root / "current").read_text().strip() == "9.9.11")
    check("three versions are installed", sorted(p.name for p in (root / "versions").iterdir()) == ["9.9.10", "9.9.11", "9.9.9"],
          os.listdir(root / "versions"))

    # ------------------------------------------------------------------ 6. the uninstaller
    print("== the uninstaller keeps packages and github.token")
    (root / "packages" / "github.com" / "x" / "y" / "1.0.0").mkdir(parents=True)
    (root / "packages" / "github.com" / "x" / "y" / "1.0.0" / "settings.json").write_text("{}")
    (root / "github.token").write_text("secret")
    r = uninstall(r1, root)
    time.sleep(3)           # (the Windows uninstaller deletes its own copy a moment after it ended)
    left = sorted(p.name for p in root.iterdir()) if root.exists() else []
    check("uninstall: exit 0", r.returncode == 0, said(r))
    check("uninstall: only packages and github.token are left", left == ["github.token", "packages"], left)
    check("uninstall: the package file and the token are intact",
          (root / "packages" / "github.com" / "x" / "y" / "1.0.0" / "settings.json").read_text() == "{}" and (root / "github.token").read_text() == "secret")
    r = uninstall(r1, root)
    check("uninstall again: says nothing is installed, exit 0", r.returncode == 0 and "not installed" in r.stdout, said(r))

    # ------------------------------------------------------------------ 7. the old flat layout
    print("== an old flat install is moved to versions/<its version>")
    flat = work / "flat"
    (flat / "bin").mkdir(parents=True)
    shutil.copy(vm, flat / "bin" / exe)
    shutil.copytree(r1 / "shared" / "compiler", flat / "compiler")
    shutil.copytree(r1 / "shared" / "lib", flat / "lib")
    shutil.copytree(r1 / "shared" / "examples", flat / "examples")
    (flat / "VERSION.txt").write_text("Sharp 0.5.0-dev\r\n\r\nthe old install\r\n")
    (flat / "bin" / ("sharpc" + cmd)).write_text("old starter")
    (flat / "packages" / "p").mkdir(parents=True)
    (flat / "packages" / "p" / "f.txt").write_text("keep")
    (flat / "github.token").write_text("tok")
    r = install(r1, flat)
    check("migration: install exit 0", r.returncode == 0, said(r))
    check("migration: it says that it moved the old layout", "OLD layout" in r.stdout, r.stdout)
    old = flat / "versions" / "0.5.0-dev"
    check("migration: versions/0.5.0-dev has sharp, compiler, lib, examples, VERSION.txt",
          all((old / n).exists() for n in (exe, "compiler", "lib", "examples", "VERSION.txt")), os.listdir(flat / "versions"))
    check("migration: the root holds no flat files any more",
          not any((flat / n).exists() for n in ("compiler", "lib", "examples", "VERSION.txt")), os.listdir(flat))
    check("migration: bin/sharp is the starter now, and 9.9.9 is current",
          (flat / "bin" / exe).stat().st_size < 16384 if WINDOWS else "starter" in (flat / "bin" / "sharp").read_text())
    check("migration: current is 9.9.9", (flat / "current").read_text().strip() == "9.9.9")
    check("migration: packages and github.token untouched", (flat / "packages" / "p" / "f.txt").read_text() == "keep" and (flat / "github.token").read_text() == "tok")
    old_run = run([flat / "bin" / exe, "-V"], env=clean_env(SHARP_VERSION="0.5.0-dev"))
    check("migration: the moved old version still runs (SHARP_VERSION=0.5.0-dev)", old_run.returncode == 0, said(old_run))
    old_compile = run([flat / "bin" / ("sharpc" + cmd), r1 / "shared" / "examples" / "hello.sharp", "-o", work / "hello_old"], env=clean_env(SHARP_VERSION="0.5.0-dev"))
    check("migration: ... and its compiler too (sharpc-v9.9.9 found by name pattern in the old folder)", (work / "hello_old").exists(), said(old_compile))
    uninstall(r1, flat)
    time.sleep(3)

    # ------------------------------------------------------------------ 8. the environment variable as the root
    print("== SHARP_INSTALL_ROOT")
    envroot = work / "env_root"
    r = (run([r1 / "windows" / "win-install.cmd", "/quiet"], env=clean_env(SHARP_INSTALL_ROOT=str(envroot))) if WINDOWS
         else run(["sh", r1 / "linux" / "unix-install.sh"], env=clean_env(SHARP_INSTALL_ROOT=str(envroot))))
    check("SHARP_INSTALL_ROOT is the root of an install (exit 0)", r.returncode == 0 and (envroot / "versions" / "9.9.9").is_dir(), said(r))
    here_run = run([envroot / "bin" / ("hone" + cmd), "x"], env=clean_env())
    check("starters of that root work without the variable", "HONE_HOME=" + str(envroot / "versions" / "9.9.9") in here_run.stdout.replace("\r", ""), here_run.stdout)
    elsewhere = run([envroot / "bin" / ("hone" + cmd), "x"], env=clean_env(SHARP_INSTALL_ROOT=str(root)))
    check("the variable also points the starters at another root", elsewhere.returncode == 1, said(elsewhere))

    # ------------------------------------------------------------------ 9. a zip of one platform
    print("== a per-platform zip: only this system's folder, and a `platform:` line in VERSION.txt")
    mine = this_platform()
    other = "linux-arm64" if mine != "linux-arm64" else "linux-x64"

    def per_platform(version, platform):
        folder = work / "zips" / ("sharp-%s-%s" % (version, platform))
        shutil.copytree(r1, folder)
        shutil.rmtree(folder / ("linux" if WINDOWS else "windows"))
        (folder / "VERSION.txt").write_text("Sharp %s\r\n\r\nplatform: %s\r\ngui library: not included\r\nthe fake release of install_layout.py\r\n" % (version, platform), encoding="utf-8")
        return folder

    zip4 = per_platform("9.9.12", mine)
    check("the per-platform zip has no folder of the other system", not (zip4 / ("linux" if WINDOWS else "windows")).exists())
    root4 = work / "per platform root"
    r = install(zip4, root4)
    check("a zip with only this system's folder installs (exit 0, its proof ran)", r.returncode == 0 and "Hello from Sharp" in r.stdout, said(r))
    v4 = root4 / "versions" / "9.9.12"
    check("... into versions/9.9.12, VERSION.txt with its platform line", (v4 / vm_exe).exists() and "platform: " + mine in (v4 / "VERSION.txt").read_text(), os.listdir(v4))
    check("... and the matching platform gets no warning", "WARNING" not in r.stdout, r.stdout)
    uninstall(zip4, root4)
    time.sleep(3)
    if not WINDOWS:
        zip5 = per_platform("9.9.13", other)
        r = install(zip5, work / "wrong platform root")
        check("Linux: a zip for another platform is warned about (and the proof decides: the VM in this fake zip is this machine's, so it works)",
              "WARNING: this archive is for %s, but this machine looks like %s" % (other, mine) in r.stdout, r.stdout)
        check("... and says which zip is the right one", "sharp-9.9.13-%s.tar.gz" % mine in r.stdout, r.stdout)

    if "--timing" in argv:
        timing(work, envroot, vm, probe_out)


def timing(work, root, vm, program):
    """50 runs of a hello program through the starter, 50 directly."""
    hello = work / "hello_timing"
    sharpc = root / "bin" / ("sharpc" + (".cmd" if WINDOWS else ""))
    run([sharpc, ZIP_CONTENTS / "shared" / "examples" / "hello.sharp", "-o", hello], env=clean_env(SHARP_INSTALL_ROOT=str(root)))
    through = root / "bin" / ("sharp" + (".exe" if WINDOWS else ""))
    results = {}
    for round_ in range(3):
        for label, exe in (("through the starter", through), ("directly", vm)):
            start = time.perf_counter()
            for _ in range(50):
                subprocess.run([str(exe), str(hello)], capture_output=True, env=clean_env(SHARP_INSTALL_ROOT=str(root)))
            results.setdefault(label, []).append(time.perf_counter() - start)
    print("== 50 runs of hello (3 rounds each, seconds):")
    for label, times in results.items():
        print("   %-20s %s   best %.2f s = %.1f ms a run" % (label, " ".join("%.2f" % t for t in times), min(times), min(times) * 1000 / 50))
    print("   overhead of the starter: %.1f ms a run" % ((min(results["through the starter"]) - min(results["directly"])) * 1000 / 50))


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
