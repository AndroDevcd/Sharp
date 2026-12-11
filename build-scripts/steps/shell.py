"""
RUNNING PROGRAMS and reading what they print: the small tools every step uses.

    fail("message")                       say it and stop the whole script with exit code 1
    run(command, ...)                     run a program; its output goes to the screen, or to a file
    output_of(command, ...)               run a program and hand back what it printed
    need_tools(...)                       check that programs are installed BEFORE anything is built

    errors_in(text), show_errors(text)    the compiler's `error` lines in a compile's output
    last_lines(text, n), show_last_lines  the end of a long output

    in_wsl(script, words...)              from Windows: run one of these Python scripts inside WSL
    git_bash()                            from Windows: the bash that Git for Windows brings (the tests are bash)

A command is a list: the program, then its arguments. Paths may be given as they are (Path objects).
"""
import os
import shutil
import subprocess
import sys
from pathlib import Path

from . import places

KILLED = 137        # the exit code of a program that was killed for taking too long (as `timeout -s KILL` gives)

# A letter the terminal cannot show (a Windows console, an odd byte in a compile's output) is
# shown as "?" instead of stopping the script.
for _stream in (sys.stdout, sys.stderr):
    if hasattr(_stream, "reconfigure"):
        _stream.reconfigure(errors="replace")


def fail(*lines):
    """Say why, and stop the whole script: exit code 1."""
    for line in lines:
        print(line)
    sys.stdout.flush()
    sys.exit(1)


def say(*lines):
    """Print now (not when the buffer is full): what a step says must come before what it starts."""
    for line in lines:
        print(line)
    sys.stdout.flush()


# ---------------------------------------------------------------------------------------------
# running a program
# ---------------------------------------------------------------------------------------------

def _words(command):
    return [str(word) for word in command]


def _environment(more):
    """This script's environment, with `more` ({"NAME": "value"}) on top."""
    if not more:
        return None
    environment = dict(os.environ)
    environment.update({name: str(value) for name, value in more.items()})
    return environment


def run(command, cwd=None, env=None, log=None, seconds=None, keyboard=False):
    """
    Runs a program and waits for it. Returns its exit code.

        log=<file>      everything it prints goes into that file instead of the screen
        seconds=<n>     it is killed after that long, and the exit code is KILLED (137)
        env={...}       more environment variables for it
        cwd=<folder>    the folder it runs in

    The program gets no keyboard (a script that waits for an answer would wait for ever) unless
    keyboard=True: a program someone is trying out reads what they type.
    """
    sys.stdout.flush()
    target = open(log, "wb") if log else None
    try:
        done = subprocess.run(_words(command), cwd=cwd, env=_environment(env), timeout=seconds,
                              stdin=None if keyboard else subprocess.DEVNULL,
                              stdout=target, stderr=subprocess.STDOUT if target else None)
        return done.returncode
    except subprocess.TimeoutExpired:
        return KILLED
    except OSError as problem:          # the program is not there, or cannot be started
        message = "could not start %s: %s\n" % (_words(command)[0], problem)
        if target:
            target.write(message.encode())
        else:
            print(message, end="")
        return 127
    finally:
        if target:
            target.close()


class Output:
    """What a program printed (text) and how it ended (code)."""

    def __init__(self, code, text):
        self.code = code
        self.text = text
        self.ok = code == 0

    def first_line(self):
        lines = self.text.splitlines()
        return lines[0].strip() if lines else ""


def output_of(command, cwd=None, env=None, seconds=None):
    """Runs a program and returns an Output: everything it printed (errors too), and its exit code."""
    try:
        done = subprocess.run(_words(command), cwd=cwd, env=_environment(env), timeout=seconds,
                              stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        return Output(done.returncode, done.stdout.decode("utf-8", errors="replace").replace("\r\n", "\n"))
    except subprocess.TimeoutExpired as late:
        return Output(KILLED, (late.stdout or b"").decode("utf-8", errors="replace"))
    except OSError as problem:
        return Output(127, "could not start %s: %s\n" % (_words(command)[0], problem))


def run_and_keep(command, log, cwd=None, env=None, show=None):
    """
    Runs a program, shows what it prints AS IT COMES and keeps all of it in the file `log`.
    Returns an Output.    show=<function>: only the lines it says yes to are shown (all are kept).
    """
    sys.stdout.flush()
    kept = []
    with open(log, "w", encoding="utf-8", newline="\n") as file:
        process = subprocess.Popen(_words(command), cwd=cwd, env=_environment(env), stdin=subprocess.DEVNULL,
                                   stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        for raw in process.stdout:
            line = raw.decode("utf-8", errors="replace").rstrip("\r\n")
            kept.append(line)
            file.write(line + "\n")
            if show is None or show(line):
                print(line, flush=True)
        process.wait()
    return Output(process.returncode, "\n".join(kept) + ("\n" if kept else ""))


def version_line(program, *arguments):
    """What `program -V` says first: "sharp 4.0.22r19 build-3"."""
    return output_of([program, *arguments, "-V"]).first_line()


# ---------------------------------------------------------------------------------------------
# what is installed, and how much the machine has
# ---------------------------------------------------------------------------------------------

def has(program):
    """Is this program installed (on the PATH)?"""
    return shutil.which(str(program)) is not None


def need_tools(*tools):
    """
    CHECK THE TOOLS FIRST, and say everything that is missing at once - before anything is built.

        need_tools(("g++", "sudo apt install g++"), ("rsync", "sudo apt install rsync"))

    Stops the script when any is missing.
    """
    missing = [(program, how) for program, how in tools if not has(program)]
    if missing:
        print("THIS MACHINE IS MISSING what the build needs:")
        for program, how in missing:
            print("    %s    get it with:  %s" % (program, how))
        fail("Nothing was built. Install the above and run this again.")


def _memory_line(name, otherwise):
    """A line of /proc/meminfo in MB (Linux), or `otherwise` where there is no such file."""
    try:
        for line in open("/proc/meminfo"):
            if line.startswith(name + ":"):
                return int(line.split()[1]) // 1024
    except OSError:
        pass
    return otherwise


def machine_memory_mb():
    return _memory_line("MemTotal", 2048)


def free_memory_mb():
    return _memory_line("MemAvailable", 2048)


def cores():
    return os.cpu_count() or 2


def test_jobs():
    """
    How many compiles and test programs run at once inside a test: one per core, but no more than
    the free memory allows (a compile takes up to about 500 MB).   TEST_JOBS=<n> chooses it yourself.
    """
    if os.environ.get("TEST_JOBS"):
        return int(os.environ["TEST_JOBS"])
    return max(1, min(cores(), free_memory_mb() // 500))


# ---------------------------------------------------------------------------------------------
# reading output
# ---------------------------------------------------------------------------------------------

def read(path):
    """The text of a file ("" when it is not there). Odd bytes do not stop it: logs hold anything."""
    try:
        return Path(path).read_bytes().decode("utf-8", errors="replace").replace("\r\n", "\n")
    except OSError:
        return ""


def errors_in(text):
    """How many lines of a compile's output start with `error`."""
    return sum(1 for line in text.splitlines() if line.startswith("error"))


def show_errors(text, after=6, limit=45, width=190):
    """Prints each `error` line with the `after` lines below it: at most `limit` lines, cut at `width`."""
    lines = text.splitlines()
    shown = 0
    keep_until = -1
    for index, line in enumerate(lines):
        if line.startswith("error"):
            keep_until = index + after
        if index <= keep_until:
            print(line[:width])
            shown += 1
            if shown >= limit:
                break
    sys.stdout.flush()


def last_lines(text, count, width=None):
    """The last `count` lines of a text, each cut at `width`."""
    lines = text.splitlines()[-count:]
    return [line[:width] for line in lines] if width else lines


def show_last_lines(text, count, width=None):
    for line in last_lines(text, count, width):
        print(line)
    sys.stdout.flush()


def has_line(text, start):
    """Does any line of the text start with `start`?"""
    return any(line.startswith(start) for line in text.splitlines())


# ---------------------------------------------------------------------------------------------
# Windows: the Linux half runs inside WSL; the tests are bash
# ---------------------------------------------------------------------------------------------

def wsl_path(path):
    """A Windows path as WSL sees it:  C:\\Users\\me\\Sharp  ->  /mnt/c/Users/me/Sharp   ("" when WSL does not answer)."""
    answer = output_of(["wsl", "wslpath", "-a", str(path).replace("\\", "/")])
    return answer.first_line() if answer.ok else ""


def need_wsl():
    """Stops, saying what to install, when this PC has no WSL that answers."""
    if not has("wsl") or not wsl_path(places.REPO):
        fail("WSL did not answer: the Linux half is built inside it.",
             "    get it with:  wsl --install   then, inside it:  sudo apt install g++ rsync python3 libsdl2-dev")


def wsl_command(script, *words):
    """The command that runs one of the repository's Python scripts inside WSL."""
    return ["wsl", "python3", wsl_path(script), *words]


def in_wsl(script, *words):
    """From Windows: runs one of the repository's Python scripts inside WSL. Returns its exit code."""
    return run(wsl_command(script, *words))


def git_bash():
    """
    The bash of Git for Windows. (Plain `bash` on a Windows PATH is often WSL's - another system.)
    The test scripts are bash; on Windows this is what runs them.
    """
    git = shutil.which("git")
    if git:
        for folder in Path(git).resolve().parents:
            candidate = folder / "bin" / "bash.exe"
            if candidate.exists():
                return candidate
    fail("Git for Windows was not found (its bash runs the test scripts): install Git, or put it on the PATH")


# ---------------------------------------------------------------------------------------------
# version numbers in file names
# ---------------------------------------------------------------------------------------------

def version_key(path):
    """The numbers in a file's name, for sorting: sharp-0.6.10.zip -> [0, 6, 10] (so 0.6.10 is after 0.6.9)."""
    name = Path(path).name
    return [int(number) for number in "".join(c if c.isdigit() else " " for c in name).split()]


def newest(paths):
    """The path with the highest version number in its name, or None when there are none."""
    paths = list(paths)
    return max(paths, key=version_key) if paths else None
