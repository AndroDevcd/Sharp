"""
THE SOURCES: copying them into the work folder, writing the language version into them, and what
git says about them.
"""
import re
import subprocess

from . import places
from .shell import fail, has, output_of, run, say


def copy_sources():
    """
    Copies what gets compiled from the repository into the work folder (places.py says why).
    Cheap when little changed: rsync copies only changed files.
    """
    if not has("rsync"):
        fail("rsync is needed:  sudo apt install rsync")
    work = places.WORK
    for folder in (work / "src", work / "suite", work / "stdlib", work / "out"):
        folder.mkdir(parents=True, exist_ok=True)

    not_compiled = [".git", "cmake-build*", "bin", "build", "releases", "*.aout", "doc", "examples",
                    "benchmark", "tools", "/tests"]
    excludes = [word for name in not_compiled for word in ("--exclude", name)]
    run(["rsync", "-a", "--delete", *excludes, "%s/" % places.REPO, "%s/" % (work / "src")])
    run(["rsync", "-a", "--delete", "%s/" % places.LIBRARY_SOURCE, "%s/" % places.STDLIB])
    # (not the suite's build/: the tests build it there)
    run(["rsync", "-a", "--delete", "--exclude", "/build", "%s/" % (places.REPO / "tests" / "suite"), "%s/" % places.SUITE])

    # The suite says which standard library it is built with: the repository's, by a path from where
    # it lies there ("standard_library": "../../stdlib"). In this copy that is the copy of the library.
    settings = places.SUITE / "settings.json"
    wanted = '"standard_library": "%s"' % places.STDLIB
    text = re.sub(r'"standard_library": *"[^"]*"', lambda found: wanted, settings.read_text(encoding="utf-8"))
    if wanted not in text:
        fail('tests/suite/settings.json: no "standard_library" setting to point at %s' % places.STDLIB)
    settings.write_text(text, encoding="utf-8", newline="")


def set_language_version(version):
    """
    WRITES THE LANGUAGE VERSION INTO THE SOURCES - the three places that hold it:

        1. the compiler's own version          configuration.sharp:  program_vers : string = "X";
        2. the library version programs get    options.sharp:        static library_version : string = "X";
        3. the versions the compiler accepts   options.sharp:        supported_versions := new string[] { ..., "X" };

    Also run when the number is the one already there: a run that stopped half-way leaves
    program_vers new and the list without it, and a compiler built from that refuses its own library.
    """
    if not re.fullmatch(r"\d+\.\d+\.\d+", version):
        fail("'%s' is not a version number (three numbers: 0.7.1)" % version)

    # (newline="": the files keep the line endings they have - Windows ones on a Windows checkout)
    configuration = open(places.CONFIGURATION, encoding="utf-8", newline="").read()
    configuration = re.sub(r'(?m)^program_vers : string = "[^"]*";', 'program_vers : string = "%s";' % version, configuration)
    with open(places.CONFIGURATION, "w", encoding="utf-8", newline="") as file:
        file.write(configuration)

    options = open(places.OPTIONS, encoding="utf-8", newline="").read()
    options = re.sub(r'static library_version : string = "[^"]*";', 'static library_version : string = "%s";' % version, options)
    accepted = re.search(r"(?ms)^supported_versions.*?^\};", options)
    if accepted and '"%s"' % version not in accepted.group(0):
        # the new number goes after the last one of the list - the one line without a comma, whatever
        # number it holds: the list is not in order - and that line gets a comma
        longer = re.sub(r'(?m)^( *"[^"]*")(\r?)$', lambda last: '%s,%s\n    "%s"%s' % (last.group(1), last.group(2), version, last.group(2)),
                        accepted.group(0), count=1)
        options = options[:accepted.start()] + longer + options[accepted.end():]
    with open(places.OPTIONS, "w", encoding="utf-8", newline="") as file:
        file.write(options)

    accepted = re.search(r"(?ms)^supported_versions.*?^\};", options)
    written = (places.language_version() == version
               and 'static library_version : string = "%s";' % version in options
               and accepted is not None and '"%s"' % version in accepted.group(0))
    if not written:
        fail("the version could not be written into the sources: set it by hand (build-scripts/README.md says where)")
    say("the sources now say %s   (configuration.sharp, options.sharp - part of what you commit)" % version)


def with_unix_line_endings(folder):
    """
    Gives the library files in `folder` Unix line endings. A Windows checkout has Windows ones, and on
    Linux a line then ends in an invisible \\r that every `sed` or `grep ...$` of the installed files
    trips over (the compiler reads both).
    """
    for path in folder.rglob("*"):
        if path.is_file() and path.suffix in (".sharp", ".cpp", ".h"):
            content = path.read_bytes()
            if b"\r\n" in content:
                path.write_bytes(content.replace(b"\r\n", b"\n"))


# ---- what git says. (Seen from WSL a Windows checkout differs in line ends and file modes only:
#      those are not changes, hence the two settings.)

def _git(*words):
    answer = output_of(["git", "-C", places.REPO, "-c", "core.fileMode=false", "-c", "core.autocrlf=true", *words])
    return answer.text if answer.ok else ""


def commit(changes_in=None):
    """
    The commit the sources are at, as VERSION.txt says it: "55310bcc", or
    "55310bcc + changes not committed yet" when files git knows were changed since
    (changes_in="stdlib": only changes in that folder count).
    """
    short = _git("rev-parse", "--short", "HEAD").strip()
    status = _git("status", "--porcelain", "--", changes_in) if changes_in else _git("status", "--porcelain")
    changed = [line for line in status.splitlines() if changes_in or not line.startswith("??")]
    return short + (" + changes not committed yet" if changed else "")


def branch():
    return _git("rev-parse", "--abbrev-ref", "HEAD").strip()


def is_commit(name):
    """Does this repository have a commit of that name?"""
    return subprocess.run(["git", "-C", str(places.REPO), "cat-file", "-e", name + "^{commit}"],
                          stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode == 0


def changed_since(commit_name, *folders):
    """The files in `folders` that differ from that commit (":!folder" leaves a folder out)."""
    return _git("diff", "--name-only", commit_name, "--", *folders).splitlines()


def changed_files():
    """Every file `git status` lists: changed, added or new."""
    return [line[3:].strip('"') for line in _git("status", "--porcelain").splitlines()]
