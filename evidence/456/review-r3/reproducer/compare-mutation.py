#!/usr/bin/env python3
"""Joins two outputs of aggregate-mutation.py into one CSV and a transition table.

Usage: compare-mutation.py <before.json> <after.json> <output prefix>
Cases are matched by entry point, printer and mutation. Writes <prefix>.csv and <prefix>.md.
"""
import collections
import csv
import json
import re
import sys

# Absolute paths in exception texts are shortened to the file name.
PATH = re.compile(r"(?:/[^\s/:'\"]+)+/([^\s/:'\"]+)")


def load(path):
    cases = json.load(open(path))["cases"]
    return {(c.get("entry"), c.get("fixture"), c.get("mutation")): c for c in cases}


def clean(text):
    return PATH.sub(r"\1", text or "")


def main():
    before, after, prefix = load(sys.argv[1]), load(sys.argv[2]), sys.argv[3]
    keys = list(before) + [k for k in after if k not in before]
    transitions = collections.Counter()
    with open(prefix + ".csv", "w", newline="") as f:
        out = csv.writer(f)
        out.writerow(["entry point", "printer", "mutation", "before", "before detail", "after", "after detail"])
        for key in keys:
            b, a = before.get(key, {}), after.get(key, {})
            ob, oa = b.get("outcome", "not run"), a.get("outcome", "not run")
            transitions[(key[0], ob, oa)] += 1
            out.writerow([*key, ob, clean(b.get("detail")), oa, clean(a.get("detail"))])
    with open(prefix + ".md", "w") as f:
        f.write("| Entry point | Before | After | Cases |\n|---|---|---|---|\n")
        for (entry, ob, oa), n in sorted(transitions.items()):
            f.write(f"| {entry} | {ob} | {oa} | {n} |\n")
    print(open(prefix + ".md").read())


if __name__ == "__main__":
    main()
