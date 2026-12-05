"""
THE SUITE'S ONE PROGRAM (tests/suite), built and run from Python.

How the suite is built and judged is written once, in bash, for the test scripts:
compiler/tests/suite_program.sh (its top explains the suite, the isolated programs beside it, and
what a run prints). The functions here call those bash functions, so that a release, `test.py suite`
and the test scripts all build and judge the suite in exactly the same way.

    build(...)                           suite_build: the tests build, kept in a file, and the isolated programs
    run_way(...)                         suite_way: one run, judged - "<label>: PASS   all N tests passed"

Both return an Output (shell.py): .ok says whether it worked, .text is what the function printed.
On Windows the bash is the one Git for Windows brings.
"""
from pathlib import Path

from . import places
from .shell import git_bash, output_of

SUITE_PROGRAM = places.REPO / "compiler" / "tests" / "suite_program.sh"


def _call(function, *arguments, env=None):
    """Runs one function of suite_program.sh with these arguments."""
    words = [word.as_posix() if isinstance(word, Path) else str(word) for word in arguments]
    if places.ON_WINDOWS:
        # (--login: Git's bash then has its own tools - grep, sed, timeout - on the PATH;
        #  CHERE_INVOKING: and stays in the folder it was started in)
        bash = [git_bash(), "--login"]
        env = dict(env or {}, CHERE_INVOKING="1")
    else:
        bash = ["bash"]
    return output_of([*bash, "-c", 'source "$0"; "$@"', SUITE_PROGRAM.as_posix(), function, *words], env=env)


def build(project, copy_to, log, compile_command):
    """
    Builds the suite: `compile_command` is the whole compile, -P <project> included (the function
    adds -tests). The program is copied to `copy_to`; the isolated programs are built beside it.
    """
    return _call("suite_build", project, copy_to, log, *compile_command)


def run_way(label, project, log, seconds, run_command, only_groups=()):
    """
    Runs the program (`run_command` ends with the program's path) in the project's folder; killed
    after `seconds`. A way PASSES when the exit code is 0 AND the summary says all passed.
    only_groups: run only these groups (-test-only each).
    """
    return _call("suite_way", label, project, log, seconds, *run_command, env={"SUITE_PICK": " ".join(only_groups)})
