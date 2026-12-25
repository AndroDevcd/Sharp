#!/usr/bin/env python3
"""
THE COMPUTE SUITE: builds every program in every language, checks that they agree, times them, writes the table.
(Linux / WSL.)   README.md says what the suite is and what its rules are.

    python3 run.py                      every program of programs.txt
    python3 run.py richards havlak      only these

    LANGS="c java node sharp"   the languages (default: all that are installed; C is the reference and always run)
    RUNS=5                      how often each program is run in each language (default 5); the middle value counts
    SHARP="<the VM>"  SHARPC="<the VM> <the compiler> [-stdlib <folder>]"     (default: sharp and sharpc on the PATH)
    OUT=<folder>                where the programs are built (default ~/sharp_compute/run)
    RESULTS=<folder>            where results.json and results.md go (default: results/ beside this file)
    LABEL=<text>                what this run is called in the results (default: what `sharp -V` and `sharpc -V` say)

One run of a program: `<program> <rounds>` (rounds: programs.txt). Two times are taken from it:
    whole    the whole run, start to exit, by this script's steady clock
    steady   one round once the program is warm: the middle value of the second half of the rounds the program timed itself
A program whose result is not the one C printed is not timed for that language (the table says DIFFERS).
The languages are run in turn, run by run, so that what else the machine does falls on all of them alike.
"""
import json, math, os, shlex, shutil, statistics, subprocess, sys, time
from pathlib import Path

HERE = Path(__file__).resolve().parent
OUT = Path(os.environ.get("OUT") or Path.home() / "sharp_compute" / "run")
RESULTS = Path(os.environ.get("RESULTS") or HERE / "results")
RUNS = int(os.environ.get("RUNS") or 5)
SHARP = shlex.split(os.environ.get("SHARP") or "sharp")
SHARPC = shlex.split(os.environ.get("SHARPC") or "sharpc")
NAMES = {"c": "C (gcc -O2)", "java": "Java", "node": "Node", "sharp": "Sharp -O"}


def said(command):
    try:
        done = subprocess.run(command, capture_output=True, text=True, errors="replace")
        return (done.stdout + done.stderr).strip().splitlines()[0] if (done.stdout + done.stderr).strip() else ""
    except OSError:
        return ""


def installed():
    have = ["c"] if shutil.which("gcc") else []
    if shutil.which("javac") and shutil.which("java"):
        have.append("java")
    if shutil.which("node"):
        have.append("node")
    if said([*SHARP, "-V"]).startswith("sharp"):
        have.append("sharp")
    return have


def programs():
    listed = []
    for line in (HERE / "programs.txt").read_text().splitlines():
        words = line.split("#")[0].split()
        if len(words) >= 2:
            listed.append((words[0], int(words[1])))
    return listed


def build(name, lang, folder):
    """Returns the command that runs the program (without the rounds), or None when it did not build."""
    source = HERE / name / name
    folder.mkdir(parents=True, exist_ok=True)
    if lang == "c":
        target = folder / (name + ".c.out")
        target.unlink(missing_ok=True)
        subprocess.run(["gcc", "-O2", "-std=gnu17", str(source) + ".c", "-o", str(target), "-lm"], capture_output=True)
        return [str(target)] if target.exists() else None
    if lang == "java":
        for old in folder.glob("*.class"):
            old.unlink()
        subprocess.run(["javac", "-d", str(folder), str(source) + ".java"], capture_output=True)
        return ["java", "-cp", str(folder), name] if (folder / (name + ".class")).exists() else None
    if lang == "node":
        return ["node", str(source) + ".js"]
    target = folder / (name + ".sharp.out")
    target.unlink(missing_ok=True)
    subprocess.run([*SHARPC, str(source) + ".sharp", "-O", "-j", "1", "-o", str(target)], capture_output=True)
    return [*SHARP, str(target)] if target.exists() else None


def one_run(command, rounds):
    started = time.monotonic()
    done = subprocess.run([*command, str(rounds)], capture_output=True, text=True, errors="replace")
    whole = (time.monotonic() - started) * 1000.0
    timed, result = [], None
    for line in done.stdout.splitlines():
        if line.startswith("round ") and ":" in line:
            try:
                timed.append(int(line.split(":")[1]) / 1000.0)
            except ValueError:
                pass
        elif line.startswith("result: "):
            result = line[8:].strip()
    if done.returncode != 0 or result is None or len(timed) != rounds:
        return None
    half = timed[len(timed) // 2:]
    return {"whole": whole, "steady": statistics.median(half), "first": timed[0], "result": result}


def middle(values):
    return statistics.median(values)


def main():
    wanted = sys.argv[1:]
    langs = [l for l in (os.environ.get("LANGS") or "c java node sharp").split() if l in installed()]
    if "c" not in langs:
        langs.insert(0, "c")
    listed = [(n, r) for n, r in programs() if not wanted or n in wanted]
    label = os.environ.get("LABEL") or "%s, %s" % (said([*SHARP, "-V"]), said([*SHARPC, "-V"]))
    versions = {"c": said(["gcc", "--version"]), "java": said(["java", "-version"]), "node": "node " + said(["node", "--version"]), "sharp": label}
    print("the compute suite: %d programs, %s, %d runs each" % (len(listed), ", ".join(langs), RUNS))
    for lang in langs:
        print("   %-10s %s" % (NAMES[lang], versions[lang]))
    table = {}
    for name, rounds in listed:
        commands = {lang: build(name, lang, OUT / name) for lang in langs}
        runs = {lang: [] for lang in langs}
        for r in range(RUNS):
            for lang in langs:
                if commands[lang] is not None:
                    got = one_run(commands[lang], rounds)
                    if got is not None:
                        runs[lang].append(got)
        row = {}
        wanted_result = runs["c"][0]["result"] if runs["c"] else None
        for lang in langs:
            if commands[lang] is None:
                row[lang] = {"state": "DID NOT BUILD"}
            elif len(runs[lang]) < RUNS:
                row[lang] = {"state": "FAILED (%d of %d runs ended well)" % (len(runs[lang]), RUNS)}
            elif wanted_result is not None and any(g["result"] != wanted_result for g in runs[lang]):
                row[lang] = {"state": "DIFFERS (%s, C says %s)" % (runs[lang][0]["result"], wanted_result)}
            else:
                wholes = [g["whole"] for g in runs[lang]]
                row[lang] = {"state": "ok", "whole": middle(wholes), "steady": middle([g["steady"] for g in runs[lang]]),
                             "first": middle([g["first"] for g in runs[lang]]),
                             "spread": (max(wholes) - min(wholes)) / middle(wholes) if middle(wholes) > 0 else 0, "result": runs[lang][0]["result"]}
        table[name] = {"rounds": rounds, "languages": row}
        line = "   %-12s" % name
        for lang in langs:
            cell = row[lang]
            line += ("  %s %8.1f ms whole %8.2f steady" % (lang, cell["whole"], cell["steady"])) if cell["state"] == "ok" else "  %s %s" % (lang, cell["state"])
        print(line, flush=True)

    RESULTS.mkdir(parents=True, exist_ok=True)
    (RESULTS / "results.json").write_text(json.dumps({"label": label, "versions": versions, "runs": RUNS, "languages": langs, "programs": table}, indent=1))
    text = report(table, langs, versions, label)
    (RESULTS / "results.md").write_text(text)
    print()
    print(text)


def report(table, langs, versions, label):
    lines = ["# The compute suite: results", "", "%s, %d runs of each program in each language (the middle value)." % (time.strftime("%Y-%m-%d"), RUNS), ""]
    for lang in langs:
        lines.append("- %s: %s" % (NAMES[lang], versions[lang]))
    for kind, title in (("steady", "ONE ROUND ONCE THE PROGRAM IS WARM (milliseconds; in brackets: times C)"),
                        ("whole", "THE WHOLE RUN, START TO EXIT (milliseconds; in brackets: times C)")):
        lines += ["", "## " + title, "", "| program | " + " | ".join(NAMES[l] for l in langs) + " |", "|---|" + "---:|" * len(langs)]
        for name, entry in table.items():
            row = entry["languages"]
            base = row["c"][kind] if row.get("c", {}).get("state") == "ok" else None
            cells = []
            for lang in langs:
                cell = row[lang]
                if cell["state"] != "ok":
                    cells.append(cell["state"])
                elif base and lang != "c":
                    cells.append("%.1f (%.2fx)" % (cell[kind], cell[kind] / base))
                else:
                    cells.append("%.1f" % cell[kind])
            lines.append("| %s | %s |" % (name, " | ".join(cells)))
    if "sharp" in langs:
        lines += ["", "## SHARP AGAINST EACH OF THE OTHERS", "",
                  "`their time / Sharp's time` for every program both ran well: above 1, Sharp is the faster one.", "",
                  "| against | time | Sharp faster on | middle | all together (geometric mean) | from | to |", "|---|---|---:|---:|---:|---:|---:|"]
        for other in [l for l in langs if l != "sharp"]:
            for kind in ("steady", "whole"):
                ratios = []
                for name, entry in table.items():
                    row = entry["languages"]
                    if row["sharp"]["state"] == "ok" and row[other]["state"] == "ok" and row["sharp"][kind] > 0:
                        ratios.append((row[other][kind] / row["sharp"][kind], name))
                if not ratios:
                    continue
                values = sorted(r for r, _ in ratios)
                geometric = math.exp(sum(math.log(v) for v in values) / len(values))
                lines.append("| %s | %s | %d of %d | %.2fx | %.2fx | %.2fx (%s) | %.2fx (%s) |"
                             % (NAMES[other], kind, sum(1 for v in values if v > 1.0), len(values), statistics.median(values), geometric,
                                min(ratios)[0], min(ratios)[1], max(ratios)[0], max(ratios)[1]))
        lines += ["", "## EVERY PROGRAM, SHARP AGAINST THE OTHERS (steady; above 1: Sharp is faster)", "",
                  "| program | " + " | ".join("against " + NAMES[l] for l in langs if l != "sharp") + " |", "|---|" + "---:|" * (len(langs) - 1)]
        for name, entry in table.items():
            row = entry["languages"]
            cells = []
            for other in [l for l in langs if l != "sharp"]:
                both = row["sharp"]["state"] == "ok" and row[other]["state"] == "ok"
                cells.append("%.2fx" % (row[other]["steady"] / row["sharp"]["steady"]) if both else "-")
            lines.append("| %s | %s |" % (name, " | ".join(cells)))
    troubles = [(n, l, e["languages"][l]["state"]) for n, e in table.items() for l in langs if e["languages"][l]["state"] != "ok"]
    if troubles:
        lines += ["", "## NOT TIMED", ""] + ["- %s, %s: %s" % t for t in troubles]
    spreads = [e["languages"][l]["spread"] for e in table.values() for l in langs if e["languages"][l]["state"] == "ok"]
    if spreads:
        lines += ["", "How far the runs of one program in one language were apart (largest minus smallest whole run, of the middle one): "
                  "%.0f %% in the middle, %.0f %% at most." % (statistics.median(spreads) * 100, max(spreads) * 100)]
    return "\n".join(lines) + "\n"


if __name__ == "__main__":
    main()
