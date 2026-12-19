"""
THE EXAMPLES OF THE DOCUMENTATION: one file each, run exactly as a page shows them.

Every example a page shows is a whole program in examples/docs/<name>.sharp - nothing hidden, nothing added: what
the reader copies is what is run. What it must print is beside it, examples/docs/<name>.out. A page names the
example, and its code block (and the output block, when it shows one) is a COPY of those files:

    Markdown (README.md, GETTING_STARTED.md, doc/, debugger/doc/):
        <!-- example: car_engine tests -->          the next ``` block is examples/docs/car_engine.sharp
        ```javascript
        ...
        ```
        <!-- output: car_engine -->                 the next ``` block is examples/docs/car_engine.out
        ```
        ...
        ```

    HTML (tools/site/pages):
        <pre class="sharp" data-example="car_engine" data-check="tests">...</pre>
        <pre data-example-output="car_engine">...</pre>

HOW AN EXAMPLE IS CHECKED (the word after the name; `run` when there is none):
    run       compiled and run: it must end with exit code 0 and print exactly its .out (when there is one)
    tests     built with -tests and run: every test must pass, and the output is its .out (when there is one)
    compile   compiled only: a window, a server, the network - what a test cannot run
    refused   must NOT compile: every line of its .out (the errors the page shows) is a line the compiler printed

    test.py examples                every example: the pages agree with the files, and every file is run
    test.py examples car_engine     these examples only
    test.py examples sync           the pages' copies written again from the files (after a file changed)
    test.py examples list           every example, how it is checked, and the pages that show it

A copy that differs from its file is an error of `test.py examples` (a page edited by hand drifts): change the
file, then `sync`. The programs run with the VM, the compiler and the library of the repository, as `try` does.
"""
import html
import os
import re
import subprocess

from . import places

FOLDER = places.REPO / "examples" / "docs"
KINDS = ("run", "tests", "compile", "refused")
SECONDS = 120                                   # one compile, or one run, at most

MD_EXAMPLE = re.compile(r"^<!-- example: ([a-z0-9_/]+)(?: (run|tests|compile|refused))? -->$")
MD_OUTPUT = re.compile(r"^<!-- output: ([a-z0-9_/]+) -->$")
HTML_BLOCK = re.compile(r'(<pre\b[^>]*\bdata-example(-output)?="([a-z0-9_/]+)"[^>]*>)(.*?)(</pre>)', re.S)
HTML_CHECK = re.compile(r'\bdata-check="(run|tests|compile|refused)"')


def pages():
    """the documents that may show examples"""
    found = [places.REPO / "README.md", places.REPO / "GETTING_STARTED.md", places.REPO / "debugger" / "doc" / "sdb.md"]
    found += sorted(p for p in (places.REPO / "doc").glob("*.md") if p.name != "CHANGELIST.md")
    found += sorted((places.REPO / "tools" / "site" / "pages").glob("*.html"))
    return [p for p in found if p.exists()]


def _read(path):
    return path.read_text(encoding="utf-8").replace("\r\n", "\n")


def _file_of(name, output):
    return FOLDER / (name + (".out" if output else ".sharp"))


def _wanted(name, output):
    """the text a copy must be: the file without its final newline; None when the file is missing"""
    path = _file_of(name, output)
    return _read(path).rstrip("\n") if path.exists() else None


class Use:
    """one copy on a page: which example, code or output, how it is checked, where"""
    def __init__(self, page, line, name, output, kind, text):
        self.page, self.line, self.name, self.output, self.kind, self.text = page, line, name, output, kind, text

    def where(self):
        return "%s:%d" % (self.page.relative_to(places.REPO).as_posix(), self.line)


def _markdown(page, text, rewrite):
    """the uses in a Markdown page; with rewrite, the page's text with every copy written from its file"""
    lines, uses, out, i = text.split("\n"), [], [], 0
    while i < len(lines):
        line = lines[i]
        out.append(line)
        named = MD_EXAMPLE.match(line.strip()) or MD_OUTPUT.match(line.strip())
        if named and i + 1 < len(lines) and lines[i + 1].startswith("```"):
            output = line.strip().startswith("<!-- output")
            kind = None if output else (named.group(2) or "run")
            out.append(lines[i + 1])
            j = i + 2
            while j < len(lines) and not lines[j].startswith("```"):
                j += 1
            uses.append(Use(page, i + 1, named.group(1), output, kind, "\n".join(lines[i + 2:j])))
            wanted = _wanted(named.group(1), output)
            out.extend(wanted.split("\n") if rewrite and wanted is not None else lines[i + 2:j])
            if j < len(lines):
                out.append(lines[j])
            i = j + 1
            continue
        i += 1
    return uses, "\n".join(out)


def _html(page, text, rewrite):
    uses = []

    def each(match):
        opening, output, name, body, closing = match.group(1), bool(match.group(2)), match.group(3), match.group(4), match.group(5)
        kind = None if output else ((HTML_CHECK.search(opening) or [None, "run"])[1])
        line = text.count("\n", 0, match.start()) + 1
        uses.append(Use(page, line, name, output, kind, html.unescape(body)))
        wanted = _wanted(name, output)
        if rewrite and wanted is not None:
            body = html.escape(wanted, quote=False)
        return opening + body + closing

    rewritten = HTML_BLOCK.sub(each, text)
    return uses, rewritten


def scan(rewrite=False):
    """every use on every page; with rewrite, the pages whose copies differ are written again. Returns (uses, written)"""
    every, written = [], []
    for page in pages():
        text = _read(page)
        uses, new = (_html if page.suffix == ".html" else _markdown)(page, text, rewrite)
        every += uses
        if rewrite and new != text:
            raw = page.read_bytes().decode("utf-8")
            page.write_text(new.replace("\n", "\r\n") if "\r\n" in raw else new, encoding="utf-8", newline="")
            written.append(page)
    return every, written


def problems_of_pages(uses):
    """what is wrong with the pages: a missing file, a copy that drifted, one example checked two ways"""
    found, kinds = [], {}
    for use in uses:
        wanted = _wanted(use.name, use.output)
        if wanted is None:
            found.append("%s: no file %s" % (use.where(), _file_of(use.name, use.output).relative_to(places.REPO).as_posix()))
        elif use.text.rstrip("\n") != wanted:
            found.append("%s: the copy of %s%s differs from its file (change the file, then `test.py examples sync`)" % (
                use.where(), use.name, " (output)" if use.output else ""))
        if use.kind:
            kinds.setdefault(use.name, set()).add(use.kind)
    for name, said in kinds.items():
        if len(said) > 1:
            found.append("%s is checked as %s on different pages: say one" % (name, " and ".join(sorted(said))))
    return found


def _run(command, cwd):
    try:
        done = subprocess.run([str(c) for c in command], cwd=str(cwd), capture_output=True, timeout=SECONDS)
        return done.returncode, done.stdout.decode("utf-8", "replace").replace("\r\n", "\n")
    except subprocess.TimeoutExpired:
        return None, "(did not end within %d s)" % SECONDS


def check_one(name, kind):
    """compile and run one example as its kind says; returns None when it is right, else what is wrong"""
    source = _file_of(name, False)
    out = places.WORK / "out" / "examples" / name.replace("/", "_")
    out.mkdir(parents=True, exist_ok=True)
    program = out / "program"
    program.unlink(missing_ok=True)
    options = ["-tests"] if kind == "tests" else []
    code, said = _run([places.VM, places.COMPILER, source, "-o", program, "-j", "1", "-L", places.STDLIB, *options], out)
    if kind == "refused":
        if program.exists():
            return "compiled, but the page says the compiler refuses it"
        printed = {l.rstrip() for l in said.splitlines()}
        missing = [l for l in (_wanted(name, True) or "").splitlines() if l.strip() and l.rstrip() not in printed]
        return ("the compiler did not say:\n      " + "\n      ".join(missing)) if missing else None
    if not program.exists():
        errors = [l for l in said.splitlines() if l.strip() and not l.startswith(("time:", "unknown"))]
        return "did not compile:\n      " + "\n      ".join(errors[:12])
    if kind == "compile":
        return None
    code, printed = _run([places.VM, program], out)
    if kind == "tests":     # the last line of a tests run is for scripts ("RESULT PASS <program> (N tests)") and names the file: not shown
        printed = "\n".join(l for l in printed.rstrip("\n").split("\n") if not l.startswith("RESULT "))
    wanted = _wanted(name, True)
    if code is None:
        return printed
    if code != 0:
        return "ended with exit code %d:\n      %s" % (code, "\n      ".join(printed.rstrip("\n").splitlines()[-12:]))
    if wanted is not None and printed.strip("\n") != wanted.strip("\n"):    # (blank lines at either end: a page cannot show them)
        return "printed something else than %s.out:\n    printed:\n      %s\n    wanted:\n      %s" % (
            name, "\n      ".join(printed.rstrip("\n").splitlines()[:20]), "\n      ".join(wanted.splitlines()[:20]))
    return None


def run_examples(words):
    """test.py examples [sync | list | <name>...]; True when everything is right"""
    if words[:1] == ["sync"]:
        uses, written = scan(rewrite=True)
        for page in written:
            print("written: %s" % page.relative_to(places.REPO).as_posix())
        missing = [p for p in problems_of_pages(uses) if "no file" in p]
        for line in missing:
            print(line)
        print("%d copies of %d examples; %d pages written again" % (len(uses), len({u.name for u in uses}), len(written)))
        return not missing
    uses, _ = scan()
    examples = {}
    for use in uses:
        if use.kind:
            examples.setdefault(use.name, use.kind)
    if words[:1] == ["list"]:
        for name in sorted(examples):
            print("%-36s %-8s %s" % (name, examples[name], ", ".join(sorted({u.where() for u in uses if u.name == name}))))
        unused = sorted(p.relative_to(FOLDER).as_posix()[:-6] for p in FOLDER.rglob("*.sharp")
                        if p.relative_to(FOLDER).as_posix()[:-6] not in examples) if FOLDER.exists() else []
        if unused:
            print("not shown on any page: " + ", ".join(unused))
        return True
    chosen = [w for w in words if w in examples]
    unknown = [w for w in words if w not in examples]
    if unknown:
        print("no example named: " + ", ".join(unknown))
        return False
    bad = problems_of_pages(uses)
    for line in bad:
        print("PAGE  " + line)
    # the VM and the compiler as they are now - unless this is numbered test 25 of a run, whose step 1 built
    # them: tests run side by side, and a second build would take the compiler away from the others for a moment
    if not os.environ.get("SHARP_ALREADY_BUILT"):
        from .testing import _build_quietly
        _build_quietly()
    failed = 0
    for name in sorted(chosen or examples):
        wrong = check_one(name, examples[name])
        print("%s  %-36s %s" % ("ok   " if wrong is None else "FAIL ", name, examples[name]))
        if wrong:
            failed += 1
            print("    " + wrong)
    print()
    total = len(chosen or examples)
    if bad or failed:
        print("EXAMPLES: FAIL (%d of %d examples, %d problems with the pages)" % (failed, total, len(bad)))
        return False
    print("EXAMPLES: PASS (%d examples, every copy on the pages the same as its file)" % total)
    return True
