#!/usr/bin/env python3
"""Markdown table of the #965 cases: per case, the result on master, the fix head and 2.9.7.
A case missing from a file is "not run".
Usage: summarize.py <master runs.jsonl> <head runs.jsonl> <2.9.7 runs.jsonl>"""
import json, sys

ARGS = {
    "a": "MK3S, `--no-binary-gcode --output-filename-format job.bgcode -o a.gcode`",
    "a_dir": "MK3S, `--no-binary-gcode --output-filename-format job.bgcode -o <dir>`",
    "b1": "project saved with `binary_gcode` off and the name format `{input_filename_base}.bgcode`, `-o <dir>`",
    "b2": "the same project with `--no-binary-gcode`, `-o <dir>`",
    "c": "MK3S, `--binary-gcode --output-filename-format job.gcode -o <dir>`",
    "q2": "MK3S, `--no-binary-gcode --output-filename-format job.gcode -o x.bgcode`",
    "q2_upper": "MK3S stock profiles, `-o x.BGCODE`",
    "on_o_bg": "MK3S, `--binary-gcode --output-filename-format job.gcode -o x.bgcode`",
    "on_o_g": "MK3S, `--binary-gcode --output-filename-format job.bgcode -o x.gcode`",
    "mk3s_stock": "MK3S stock profiles (`binary_gcode` off), `-o <dir>`",
    "mk4s_stock": "MK4S stock profiles (`binary_gcode` on), `-o <dir>`",
}


def load(path):
    try:
        return {r["label"]: r for r in map(json.loads, open(path)) if r}
    except OSError:
        return {}


def cell(r):
    if r is None:
        return "not run"
    files = ", ".join(f"{f['encoding']} `{f['name']}`" for f in r["files"]) or "no file"
    # exit null: the exit code was not recorded (master runs, see the README).
    return files if r["exit"] in (0, None) else f"exit {r['exit']}, {files}"


runs = [load(p) for p in sys.argv[1:4]]
print("| case | arguments | master | fix | 2.9.7 |")
print("|---|---|---|---|---|")
for k, a in ARGS.items():
    print(f"| {k} | {a} | " + " | ".join(cell(r.get(k)) for r in runs) + " |")
