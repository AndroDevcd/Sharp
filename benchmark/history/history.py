#!/usr/bin/env python3
"""
history.py  -  the tables of benchmark/history, made from history/data/<version>.tsv (track.sh writes those).

    python3 benchmark/history/history.py [<history folder>]

Writes <version>.md for every data file, and README.md: for each machine, every test with the
time of each version side by side (with -O, then plain), oldest version first.
"""
import os
import re
import sys

HISTORY = sys.argv[1] if len(sys.argv) > 1 else os.path.dirname(os.path.abspath(__file__))
DATA = os.path.join(HISTORY, "data")
SETS = [("game", "The Benchmarks Game (track sizes, seconds from start to exit)"),
        ("kostya", "kostya (seconds the program measures around its work)"),
        ("io", "File I/O (seconds the program measures around its work)"),
        ("sweep", "sweep (milliseconds of one round)")]


def version_key(version):
    numbers = [int(n) for n in re.findall(r"\d+", version.split("-")[0])]
    return numbers + [1 if version.endswith("-dev") else 0]


def read(path):
    run = {"rows": []}
    for line in open(path, encoding="utf-8"):
        line = line.rstrip("\n")
        if line.startswith("# "):
            key, _, value = line[2:].partition("\t")
            run[key] = value
        elif line:
            cells = (line.split("\t") + [""] * 6)[:6]
            run["rows"].append(dict(zip(["set", "test", "build", "seconds", "memory", "note"], cells)))
    return run


def amount(row, set_name):
    if not row:
        return ""
    if not row["seconds"]:
        return row["note"] or "-"
    value = float(row["seconds"])
    return "%.1f ms" % (value * 1000) if set_name == "sweep" else "%.2f s" % value


def version_page(run):
    lines = ["# Sharp %s" % run["version"], "",
             "%s, measured %s on %s; the best of %s run(s), Sharp built with `-O`." % (run.get("vm", ""), run.get("date", ""), run.get("machine", ""), run.get("runs", "3")), ""]
    for set_name, title in SETS:
        rows = [r for r in run["rows"] if r["set"] == set_name]
        if not rows:
            continue
        reference = "node" if set_name == "sweep" else "c"
        lines += ["## " + title, "", "| test | Sharp `-O` | %s |" % ("Node" if reference == "node" else "C"), "|---|---|---|"]
        for test in sorted({r["test"] for r in rows}, key=lambda t: [r["test"] for r in rows].index(t)):
            cell = lambda build: amount(next((r for r in rows if r["test"] == test and r["build"] == build), None), set_name)
            lines.append("| %s | %s | %s |" % (test, cell("O"), cell(reference)))
        lines.append("")
    return "\n".join(lines)


def main():
    runs = [read(os.path.join(DATA, f)) for f in os.listdir(DATA) if f.endswith(".tsv")]
    runs.sort(key=lambda r: version_key(r["version"]))
    for run in runs:
        with open(os.path.join(HISTORY, run["version"] + ".md"), "w", encoding="utf-8", newline="\n") as out:
            out.write(version_page(run))

    lines = ["# Sharp's speed, version by version", "",
             "Made by `benchmark/track.sh` (it says how to add a version); do not edit by hand.",
             "Each version has a page of its own (`<version>.md`), and its numbers in `data/`.",
             "Numbers are only compared on one machine.", ""]
    for machine in sorted({r.get("machine", "") for r in runs}):
        mine = [r for r in runs if r.get("machine", "") == machine]
        lines += ["## " + machine, ""]
        for build, words in (("O", "built with `-O`"),):
            for set_name, title in SETS:
                tests = []
                for run in mine:
                    for r in run["rows"]:
                        if r["set"] == set_name and r["test"] not in tests:
                            tests.append(r["test"])
                if not tests:
                    continue
                lines += ["### %s, %s" % (title, words), "",
                          "| test | " + " | ".join(r["version"] for r in mine) + " |",
                          "|---|" + "---|" * len(mine)]
                for test in tests:
                    cells = [amount(next((x for x in run["rows"] if x["set"] == set_name and x["test"] == test and x["build"] == build), None), set_name)
                             for run in mine]
                    lines.append("| %s | %s |" % (test, " | ".join(c or " " for c in cells)))
                lines.append("")
    with open(os.path.join(HISTORY, "README.md"), "w", encoding="utf-8", newline="\n") as out:
        out.write("\n".join(lines))


main()
