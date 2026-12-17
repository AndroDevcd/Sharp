"""
`test.py check`: THE EVERYDAY TEST. The files git says changed since the last commit are mapped (tests/test_map.txt) to the
suite groups and the numbered tests that cover them; only those run, in FAST mode (a test marked @slow is left out and
counted), together with a SMOKE set of core groups. On Windows it runs on the Windows VM; in WSL / Linux on the Linux VM.

    test.py check                    the changed files' groups + the smoke set, on this machine's own system
    test.py check --both             on Windows and on the Linux VM (WSL)        --linux / --windows: one of them
    test.py check --all-groups       every group of the suite, fast mode: the run before a push
    test.py check suite.library.net  these groups (and the smoke set); no changed file needed
    test.py check --files a b        as if these files were the changed ones (what would a change to a file run?)
    test.py check --plan             say what would run, run nothing        test.py check --groups   list every group

What it prints first: the changed files, the groups and tests each one asked for, the estimate. It builds only what the
changes need: the compiler (in WSL, then handed to Windows) when compiler/ or runtime/ changed since the last check, the
Windows VM when runtime/ changed; the suite itself is compiled every time (about a minute; it holds every test).
It ends with ONE line:   CHECK: PASS   (N tests, M skipped as slow)   in X min Y s      or      CHECK: FAIL ...
"""
import hashlib
import json
import os
import re
import sys
import time

from . import capacity, places, plugin, sources, suite, test_map, testing, vm
from .shell import has_line, last_lines, output_of, read, run, say, wsl_command

# a few core groups, run with every check: the language, the control flow, the functions, the strings, the collections
SMOKE = ["suite.arrays", "suite.classes", "suite.control", "suite.exceptions", "suite.functions", "suite.generics",
         "suite.jit", "suite.language", "suite.strings", "suite.library.basics", "suite.library.collections",
         "suite.library.math", "suite.library.text", "suite.library.util"]

# about how long a numbered test takes (seconds, on this machine: `test.py list` and doc/TESTING.md say where they come from)
NUMBER_SECONDS = {2: 3, 3: 5, 4: 20, 5: 240, 6: 60, 9: 120, 11: 60, 12: 30, 14: 20, 15: 30, 16: 60, 19: 20, 20: 120, 21: 60,
                  22: 60, 25: 300}
STAMPS = testing.LOGS / "check_stamps.json"


# ---------------------------------------------------------------------------------------------
# the changed files
# ---------------------------------------------------------------------------------------------

def changed_files():
    """Every file git lists as changed, added or new (untracked folders opened up into their files). Renames: the new name."""
    said = output_of(["git", "-C", places.REPO, "-c", "core.fileMode=false", "status", "--porcelain", "-uall"])
    return files_of_status(said.text if said.ok else "")


def files_of_status(text):
    """The paths in `git status --porcelain` text. (A pure function: the unit tests feed it.)"""
    files = []
    for line in text.splitlines():
        if len(line) < 4:
            continue
        path = line[3:]
        if " -> " in path:
            path = path.split(" -> ", 1)[1]
        path = path.strip().strip('"').replace("\\", "/")
        if path and path not in files:
            files.append(path)
    return files


# ---------------------------------------------------------------------------------------------
# what is already built (a fingerprint of the sources, kept in build/test/check_stamps.json)
# ---------------------------------------------------------------------------------------------

def fingerprint(*paths):
    """A hash of the names, sizes and times of every file under the paths (folders skipped: build outputs, .git)."""
    digest = hashlib.sha1()
    for base in paths:
        if base.is_file():
            files = [base]
        else:
            files = []
            for folder, names, found in os.walk(base):
                names[:] = [name for name in names if name not in (".git", "build", "__pycache__") and not name.startswith("cmake-build")]
                files += [os.path.join(folder, name) for name in found]
        for name in sorted(files):
            try:
                info = os.stat(name)
            except OSError:
                continue
            digest.update(("%s %d %d\n" % (name, info.st_size, info.st_mtime_ns)).encode("utf-8", "replace"))
    return digest.hexdigest()


def _stamps():
    try:
        return json.loads(read(STAMPS) or "{}")
    except ValueError:
        return {}


def _keep_stamp(name, value):
    stamps = _stamps()
    stamps[name] = value
    STAMPS.parent.mkdir(parents=True, exist_ok=True)
    STAMPS.write_text(json.dumps(stamps), encoding="utf-8")


def compiler_stamp():
    return fingerprint(places.REPO / "compiler", places.REPO / "runtime", places.SCRIPTS / "seed.txt")


def windows_vm_stamp():
    return fingerprint(places.REPO / "runtime", places.REPO / "CMakeLists.txt")


# ---------------------------------------------------------------------------------------------
# the plan
# ---------------------------------------------------------------------------------------------

class Plan:
    def __init__(self):
        self.files = []
        self.picked = test_map.Picked()
        self.groups = []            # what runs in the suite: picked + smoke (empty with all_groups: everything)
        self.all_groups = False
        self.systems = []           # "windows", "linux"
        self.numbers = []           # numbered tests
        self.hone = self.plugin = self.python_tests = False
        self.fallback = []          # (file, part)
        self.estimate = 0.0


def fallback_parts(file):
    """The parts that own a file the map does not cover: what `test.py changed` would pick for that file alone."""
    original = sources.changed_files
    try:
        sources.changed_files = lambda: [file]
        return testing.changed_parts()
    finally:
        sources.changed_files = original


def make_plan(files, explicit_groups, all_groups, systems, rules=None):
    plan = Plan()
    plan.files = files
    plan.systems = systems
    plan.all_groups = all_groups
    plan.picked = test_map.pick(rules if rules is not None else test_map.load(), files)
    picked = plan.picked
    plan.numbers = list(picked.numbers)
    plan.hone, plan.plugin, plan.python_tests = picked.hone, picked.plugin, picked.python_tests
    for file in picked.unmapped:
        for part in fallback_parts(file):
            plan.fallback.append((file, part))
            if part == "hone":
                plan.hone = True
            elif part == "tools" and "plugin" not in plan.fallback:
                pass
            else:
                for number in testing.PARTS[part].quick:
                    if number != 8 and number not in plan.numbers:
                        plan.numbers.append(number)
    plan.numbers.sort()
    if all_groups:
        plan.groups = []
    else:
        plan.groups = test_map.without_inner(list(picked.groups) + list(explicit_groups) + SMOKE)
    plan.estimate = estimate_seconds(plan)
    return plan


def estimate_seconds(plan):
    """A rough figure, to tell a person what to expect. The build part is one minute for the suite's compile per system."""
    times = test_map.group_seconds()
    seconds = 0.0
    for system in plan.systems:
        seconds += 75.0                                                     # the suite's compile and start-up
        seconds += 1.2 * (90.0 if plan.all_groups else test_map.estimate_seconds(plan.groups, times))
    for number in plan.numbers:
        seconds += NUMBER_SECONDS.get(number, 30)
    if plan.hone:
        seconds += 45
    if plan.plugin:
        seconds += 150
    return seconds


def _minutes(seconds):
    return "%d min %02d s" % (int(seconds) // 60, int(seconds) % 60) if seconds >= 60 else "%d s" % int(seconds)


def describe(plan):
    picked = plan.picked
    say("check: %d file%s changed since the last commit" % (len(plan.files), "" if len(plan.files) == 1 else "s"))
    for file in plan.files[:12]:
        say("    " + file)
    if len(plan.files) > 12:
        say("    ... and %d more" % (len(plan.files) - 12))
    if picked.nothing:
        say("  no test reads: %d file%s (documents, notes)" % (len(picked.nothing), "" if len(picked.nothing) == 1 else "s"))
    if picked.unmapped:
        say("  unmapped (no rule in tests/test_map.txt): " + " ".join(picked.unmapped[:6]) + (" ..." if len(picked.unmapped) > 6 else ""))
        for file, part in plan.fallback:
            say("      %s falls back on the part `%s`" % (file, part))
    if picked.why:
        say("  picked, and why:")
        for target, why in picked.why.items():
            say("      %-44s <- %s" % (target, why[0] + (" (+%d more)" % (len(why) - 1) if len(why) > 1 else "")))
    if plan.all_groups:
        say("  groups: EVERY group of the suite, fast mode")
    else:
        say("  groups to run: %s" % " ".join(plan.groups))
        say("      (the smoke set is in them: %s)" % " ".join(g.replace("suite.", "") for g in SMOKE))
    if plan.numbers:
        say("  numbered tests: %s      (python test.py numbers says what they are)" % " ".join(str(n) for n in plan.numbers))
    for name, on in (("hone's own suite", plan.hone), ("the plugin's gradle tests", plan.plugin), ("the build scripts' unit tests", plan.python_tests)):
        if on:
            say("  also: " + name)
    say("  on: %s;   estimate: about %s" % (" and ".join(plan.systems), _minutes(plan.estimate)), "  " + capacity.describe())


# ---------------------------------------------------------------------------------------------
# running it
# ---------------------------------------------------------------------------------------------

class Verdict:
    def __init__(self):
        self.lines = []             # (what, "PASS"/"FAIL", detail)
        self.tests = 0
        self.slow = 0

    def add(self, what, passed, detail=""):
        self.lines.append((what, "PASS" if passed else "FAIL", detail))
        return passed


def _summary_numbers(text, verdict):
    found = re.search(r"(?m)^(?:\S*)all (\d+) tests passed(?:, (\d+) skipped)?(?:, (\d+) skipped as slow)?", text)
    if found:
        verdict.tests += int(found.group(1))
        verdict.slow += int(found.group(3) or 0)


def _linux_suite(plan, verdict):
    """The suite on the Linux VM (this machine when it is Linux; WSL from Windows), fast, the groups chosen."""
    words = ["suite-once", *plan.groups, "--", "-test-fast"]
    began = time.time()
    done = testing._linux_half(words, testing.LOGS / "check_linux.txt")
    ok = has_line(done.text, "exit 0") and re.search(r"(?m)^all \d+ tests passed", done.text) is not None
    _summary_numbers(done.text, verdict)
    verdict.add("suite on the Linux VM", ok, "%s   (%s)" % (_minutes(time.time() - began), testing.LOGS / "check_linux.txt"))
    if not ok:
        for line in last_lines(done.text, 14):
            say("    " + line)
    return ok


def _windows_build(plan):
    """Compiler (WSL, handed over) and the Windows VM, each only when its sources changed since the last check."""
    began = time.time()
    stamps = _stamps()
    now_compiler, now_vm = compiler_stamp(), windows_vm_stamp()
    handed = (testing.LOGS / "sharpc").exists()
    if stamps.get("compiler") != now_compiler or not handed:
        say("== the compiler (WSL: built from the repository, handed over to Windows)")
        if run(wsl_command(testing.TEST_SCRIPT, "build-compiler"), log=testing.LOGS / "check_compiler.txt") != 0:
            say(*last_lines(read(testing.LOGS / "check_compiler.txt"), 20))
            return False
        _keep_stamp("compiler", now_compiler)
    else:
        say("== the compiler: unchanged since the last check (build/test/sharpc)")
    if stamps.get("windows_vm") != now_vm or not places.WINDOWS_VM.exists():
        say("== the Windows VM (runtime/ changed since the last check)")
        if not vm.build_vm():
            return False
        _keep_stamp("windows_vm", now_vm)
    else:
        say("== the Windows VM: unchanged since the last check")
    say("   (built in %s)" % _minutes(time.time() - began))
    return True


def _windows_suite(plan, verdict):
    """The suite on the Windows VM: built with the compiler handed over, run in fast mode."""
    began = time.time()
    if not _windows_build(plan):
        return verdict.add("suite on the Windows VM", False, "the build failed")
    project, out = places.REPO / "tests" / "suite", testing.LOGS / "suite_windows"
    out.mkdir(parents=True, exist_ok=True)
    built = suite.build(project, out / "suite", out / "compile.txt",
                        [places.WINDOWS_VM, testing.LOGS / "sharpc", "-P", project, "-j", "1", "-stdlib", places.LIBRARY_SOURCE])
    if not built.ok:
        say(*built.text.splitlines()[:30])
        return verdict.add("suite on the Windows VM", False, "did not compile")
    os.environ["SHARP_TEST_FAST"] = "1"             # (the program reads it: -test-fast)
    ran = suite.run_way("the suite on the Windows VM", project, out / "run.txt", int(os.environ.get("SUITE_SECONDS") or 3600),
                        [places.WINDOWS_VM, out / "suite"], plan.groups)
    say(*ran.text.splitlines()[:30])
    _summary_numbers(read(out / "run.txt"), verdict)
    return verdict.add("suite on the Windows VM", ran.ok, "%s   (%s)" % (_minutes(time.time() - began), out / "run.txt"))


def _numbered(plan, verdict):
    began = time.time()
    done = testing._linux_half(["numbers", "once", *[str(n) for n in plan.numbers]], testing.LOGS / "check_numbers.txt")
    ok = has_line(done.text, "TESTS: PASS")
    detail = "tests %s, %s   (%s)" % (" ".join(str(n) for n in plan.numbers), _minutes(time.time() - began), testing.LOGS / "check_numbers.txt")
    return verdict.add("numbered tests", ok, detail)


def _python_tests():
    folder = places.SCRIPTS / "tests"
    if not folder.exists():
        return True
    done = output_of([sys.executable, "-m", "unittest", "discover", "-s", str(folder)], cwd=places.REPO)
    say(*last_lines(done.text, 3))
    return done.ok


def run_check(words):
    explicit, systems, files, all_groups = [], [], None, False
    plan_only = list_groups = False
    index = 0
    while index < len(words):
        word = words[index]
        if word == "--linux":
            systems = ["linux"]
        elif word == "--windows":
            systems = ["windows"]
        elif word == "--both":
            systems = ["windows", "linux"]
        elif word == "--all-groups":
            all_groups = True
        elif word == "--plan":
            plan_only = True
        elif word == "--groups":
            list_groups = True
        elif word == "--files":
            files = []
            while index + 1 < len(words) and not words[index + 1].startswith("--"):
                index += 1
                files.append(words[index].replace("\\", "/"))
        elif word.startswith("suite."):
            explicit.append(word)
        else:
            say("test.py check: unknown word '%s'   (python test.py help says what check takes)" % word)
            return False
        index += 1
    if list_groups:
        say(*all_groups_of_the_suite())
        return True
    if not systems:
        systems = ["windows"] if places.ON_WINDOWS else ["linux"]
    if "windows" in systems and not places.ON_WINDOWS:
        say("test.py check: --windows needs Windows (this is Linux): running on the Linux VM only")
        systems = ["linux"]
    began = time.time()
    plan = make_plan(files if files is not None else changed_files(), explicit, all_groups, systems)
    describe(plan)
    if plan_only:
        return True
    if not (plan.picked.groups or plan.numbers or plan.hone or plan.plugin or plan.python_tests or explicit or all_groups):
        say("  (nothing picked beyond the smoke set)")
    testing.LOGS.mkdir(parents=True, exist_ok=True)
    verdict = Verdict()
    if plan.python_tests:
        verdict.add("build scripts' unit tests", _python_tests())
    if plan.hone:
        try:
            verdict.add("hone", testing.run_hone([], quiet=True))
        except SystemExit:                  # (fail(): a message was printed; the check goes on and says FAIL)
            verdict.add("hone", False, "see the message above")
    if plan.numbers:
        _numbered(plan, verdict)
    if plan.plugin:
        if places.ON_WINDOWS:
            verdict.add("the plugin's tests", bool(plugin.build(with_tests=True)))
        else:
            say("  (the plugin's tests: not run, start this on Windows)")
    for system in systems:
        if system == "linux":
            _linux_suite(plan, verdict)
        else:
            _windows_suite(plan, verdict)
    seconds = time.time() - began
    say("", "======== CHECK")
    for what, result, detail in verdict.lines:
        say("%-4s %-32s %s" % (result, what, detail))
    ok = all(result == "PASS" for _, result, _ in verdict.lines)
    slow = ", %d skipped as slow" % verdict.slow if verdict.slow else ""
    say("CHECK: %s   (%d tests%s)   in %s" % ("PASS" if ok else "FAIL", verdict.tests, slow, _minutes(seconds)))
    return ok


def all_groups_of_the_suite():
    """Every group name the suite declares (tests "suite.x.y" {), sorted."""
    names = set()
    for path in (places.REPO / "tests" / "suite").rglob("*.sharp"):
        if "build" in path.relative_to(places.REPO / "tests" / "suite").parts[:1]:
            continue
        for found in re.finditer(r'(?m)^tests "(suite(?:\.[A-Za-z0-9_]+)*)"', read(path)):
            names.add(found.group(1))
    return sorted(names)
