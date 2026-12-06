#!/usr/bin/env python3
"""Aggregates the output of run-mutation.sh into JSON and Markdown tables.

Usage: aggregate-mutation.py <mutation output directory> <label> <output prefix>
Writes <prefix>.json (every case with its outcome) and <prefix>.md (summary tables).
"""
import collections
import glob
import json
import os
import re
import sys

ANSI = re.compile(r"\x1b\[[0-9;]*m")
CASE = re.compile(r"^CASE (\d+) \[(.+?) / (.+?)\] (.*)$")
RESULT = re.compile(r"^RESULT (\d+) (reported|completed|DEFECT): ?(.*)$")
CRASH = re.compile(r"^CRASH (\d+) \[(.+?) / (.+?)\] (.*?) :: exit (\d+) :: (.*)$")


def defect_class(detail):
    detail = ANSI.sub("", detail)
    if detail.startswith("process aborted"):
        return detail
    rules = [
        ("stored printer which could not be loaded was deleted", "stored file deleted"),
        ("could not be loaded and nobody was told", "stored file not reported"),
        ("expecting value of type", "feature of a wrong type throws in a preset condition"),
        ("left behind", "failed load leaves a project behind"),
        ("material_slot_count", "assertion: material slot count"),
        ("HwConfigConnectJson", "assertion: Connect tool count overflow"),
        ("HwBundleEvaluator", "assertion: evaluator template lookup"),
        ("ObservableList", "assertion: printer list left inconsistent by the exception of the previous case"),
        ("map::at", "exception: vendor or technology lookup"),
        ("_M_range_check", "exception: index out of range"),
    ]
    for needle, name in rules:
        if needle in detail:
            return name
    return detail[:120]


def main():
    directory, label, prefix = sys.argv[1:4]
    # The cases are keyed by name: the numbers restart in each run of the driver.
    cases = {}
    logs = glob.glob(os.path.join(directory, "run-*.log"))
    for path in sorted(logs, key=lambda p: int(re.findall(r"\d+", os.path.basename(p))[0])):
        names = {}
        with open(path, errors="replace") as f:
            for line in f:
                line = ANSI.sub("", line.rstrip("\n"))
                if m := CASE.match(line):
                    key = (m[2], m[3], m[4])
                    names[m[1]] = key
                    cases.setdefault(key, {})
                elif (m := RESULT.match(line)) and m[1] in names:
                    outcome = {"DEFECT": "defect"}.get(m[2], m[2])
                    cases[names[m[1]]].update(outcome=outcome, detail=m[3])
    crashes_path = os.path.join(directory, "crashes.txt")
    if os.path.exists(crashes_path):
        with open(crashes_path, errors="replace") as f:
            for line in f:
                if m := CRASH.match(ANSI.sub("", line.rstrip("\n"))):
                    cases[(m[2], m[3], m[4])] = {
                        "outcome": "defect",
                        "detail": f"process aborted (exit {m[5]}): {m[6].strip()}",
                    }
    missing = [k for k, c in cases.items() if "outcome" not in c]
    rows = collections.OrderedDict()
    classes = collections.Counter()
    for (entry, fixture, mutation), case in cases.items():
        case.update(entry=entry, fixture=fixture, mutation=mutation)
        row = rows.setdefault((entry, fixture), collections.Counter())
        row["cases"] += 1
        row[case.get("outcome", "missing")] += 1
        if case.get("outcome") == "defect":
            classes[(case["entry"], defect_class(case["detail"]))] += 1
    with open(prefix + ".json", "w") as f:
        json.dump({"label": label, "cases": list(cases.values())}, f, indent=1)
    total = collections.Counter()
    for row in rows.values():
        total.update(row)
    with open(prefix + ".md", "w") as f:
        f.write(f"### {label}\n\n")
        f.write("| Entry point | Printer | Cases | Reported | Completed | Defects |\n|---|---|---|---|---|---|\n")
        for (entry, fixture), row in rows.items():
            f.write(f"| {entry} | {fixture} | {row['cases']} | {row['reported']} | {row['completed']} | {row['defect']} |\n")
        f.write(f"| **all** | | **{total['cases']}** | **{total['reported']}** | **{total['completed']}** | **{total['defect']}** |\n\n")
        if missing:
            f.write(f"Cases without an outcome: {len(missing)}\n\n")
        if classes:
            f.write("| Entry point | Defect | Cases |\n|---|---|---|\n")
            for (entry, name), count in sorted(classes.items(), key=lambda kv: (kv[0][0], -kv[1])):
                f.write(f"| {entry} | {name} | {count} |\n")
    print(open(prefix + ".md").read())


if __name__ == "__main__":
    main()
