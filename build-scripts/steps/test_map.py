"""
THE TEST MAP: which tests a changed file asks for. `test.py check` reads tests/test_map.txt (plain text, one
rule a line) and turns the files git says changed into the suite groups and the parts it must run.

A RULE is a path prefix, an arrow, and what it asks for:

    stdlib/std/net/   ->  suite.library.net suite.library.net2        # a comment, to the end of the line

    suite.<...>     a suite group (and the groups inside it)           suite.library.net
    test:<n>        one of the numbered tests of the Linux half        test:5   (test.py numbers)
    hone            hone's own suite                                   (hone/tests)
    plugin          the CLion plugin's gradle tests                    (Windows)
    python-tests    the unit tests of the build scripts                (build-scripts/tests, seconds)
    none            nothing: a file no test reads (documents, notes)

THE MOST SPECIFIC RULE WINS: the one whose prefix is the longest for a file. Two rules with the same prefix
both count. A file no rule covers is `unmapped` (test.py check then falls back on the part that owns the
file, as `test.py changed` does, and says so). A prefix ending in / means a folder; without it, the path itself
(or any path that begins that way: `runtime/jit` also matches `runtime/jit_x.cpp`; end with / to avoid it).
"""
import re
from collections import OrderedDict

from . import places

MAP_FILE = places.REPO / "tests" / "test_map.txt"
TIMES_FILE = places.REPO / "tests" / "test_times.txt"       # `<group> <seconds>` a line: what a group took (for the estimate)

PART_WORDS = {"hone", "plugin", "python-tests", "none"}


class MapError(Exception):
    """A line of the map that cannot be read."""


class Rule:
    def __init__(self, prefix, targets, line):
        self.prefix, self.targets, self.line = prefix, targets, line

    def __repr__(self):
        return "Rule(%r, %r, line %d)" % (self.prefix, self.targets, self.line)


def _target_ok(word):
    return word in PART_WORDS or re.fullmatch(r"suite(\.[A-Za-z0-9_]+)*", word) is not None \
        or re.fullmatch(r"test:\d+", word) is not None


def parse(text):
    """The rules of a map's text, in the order written. Raises MapError (with the line number) for a line that is no rule."""
    rules = []
    for number, raw in enumerate(text.splitlines(), 1):
        line = raw.split("#", 1)[0].strip()
        if not line:
            continue
        if "->" not in line:
            raise MapError("line %d: no `->` in `%s`" % (number, line))
        left, right = line.split("->", 1)
        prefix, words = left.strip().replace("\\", "/"), right.split()
        if not prefix or " " in prefix:
            raise MapError("line %d: `%s` is not one path prefix" % (number, left.strip()))
        if not words:
            raise MapError("line %d: `%s` asks for nothing (write `none` for that)" % (number, prefix))
        for word in words:
            if not _target_ok(word):
                raise MapError("line %d: `%s` is no group (suite.x.y), no test:<n>, and not hone, plugin, python-tests or none" % (number, word))
        rules.append(Rule(prefix, words, number))
    return rules


def load(path=None):
    path = path or MAP_FILE
    return parse(path.read_text(encoding="utf-8")) if path.exists() else []


def match(rules, file):
    """The rules that cover `file`: all those with the longest matching prefix ([] when none match)."""
    file = file.replace("\\", "/")
    best, found = -1, []
    for rule in rules:
        if file.startswith(rule.prefix):
            if len(rule.prefix) > best:
                best, found = len(rule.prefix), [rule]
            elif len(rule.prefix) == best:
                found.append(rule)
    return found


class Picked:
    """What a set of changed files asks for."""

    def __init__(self):
        self.groups = []                # suite groups, in the order first asked for
        self.numbers = []               # numbered tests
        self.hone = self.plugin = self.python_tests = False
        self.why = OrderedDict()        # target -> the files that asked for it
        self.unmapped = []              # files no rule covers
        self.nothing = []               # files that ask for nothing (`none`)


def pick(rules, files):
    result = Picked()
    for file in files:
        found = match(rules, file)
        if not found:
            result.unmapped.append(file)
            continue
        targets = [word for rule in found for word in rule.targets]
        if targets == ["none"] or all(word == "none" for word in targets):
            result.nothing.append(file)
            continue
        for word in targets:
            if word == "none":
                continue
            result.why.setdefault(word, []).append(file)
            if word == "hone":
                result.hone = True
            elif word == "plugin":
                result.plugin = True
            elif word == "python-tests":
                result.python_tests = True
            elif word.startswith("test:"):
                number = int(word[5:])
                if number not in result.numbers:
                    result.numbers.append(number)
            elif word not in result.groups:
                result.groups.append(word)
    result.numbers.sort()
    return result


def without_inner(groups):
    """The groups with every one dropped that lies inside another of the list (suite.a.b inside suite.a), duplicates too."""
    chosen = []
    for group in groups:
        if group in chosen:
            continue
        chosen.append(group)
    return [group for group in chosen if not any(group.startswith(other + ".") for other in chosen)]


def group_seconds(path=None):
    """{group: seconds} from tests/test_times.txt ({} when there is none)."""
    path = path or TIMES_FILE
    found = {}
    if not path.exists():
        return found
    for raw in path.read_text(encoding="utf-8").splitlines():
        line = raw.split("#", 1)[0].split()
        if len(line) == 2:
            try:
                found[line[0]] = float(line[1])
            except ValueError:
                pass
    return found


def estimate_seconds(groups, times, otherwise=3.0):
    """Seconds the groups take together: each group's own time from the table, else `otherwise`;
    a group inside another (suite.a.b of suite.a) is taken as part of it when the table has it."""
    total = 0.0
    for group in without_inner(groups):
        if group in times:
            total += times[group]
        else:
            inside = [seconds for name, seconds in times.items() if name.startswith(group + ".")]
            total += sum(inside) if inside else otherwise
    return total
