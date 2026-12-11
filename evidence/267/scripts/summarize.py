#!/usr/bin/env python3
"""Run analyze_labels.py over a directory of G-code files and print a Markdown summary.

Usage: python3 -B summarize.py <gcode-dir> <out-dir>
Writes <out-dir>/<name>.json, <out-dir>/<name>.excerpts.txt and prints the summary to stdout.
"""
import json
import os
import subprocess
import sys

here = os.path.dirname(os.path.abspath(__file__))
src, out = sys.argv[1], sys.argv[2]
os.makedirs(out, exist_ok=True)
names = sorted(f[:-6] for f in os.listdir(src) if f.endswith(".gcode"))
print("| slice | transition kind | n | XY travel to next object's first point in block | between_objects_gcode | worst whole-object cancel | worst mid-object cancel |")
print("|---|---|---|---|---|---|---|")
details = []
for n in names:
    js = os.path.join(out, n + ".json")
    subprocess.run([sys.executable, "-B", os.path.join(here, "analyze_labels.py"), os.path.join(src, n + ".gcode"),
                    "--json", js, "--excerpts", os.path.join(out, n + ".excerpts.txt")],
                   check=True, stdout=subprocess.DEVNULL)
    d = json.load(open(js))
    def worst(when):
        rows = [c for c in d["cancel"] if c["when"] == when]
        parts = []
        for variant in sorted(set(c["variant"] for c in rows)):
            rv = [c for c in rows if c["variant"] == variant]
            b = max(rv, key=lambda c: (c["max_xy_err"], c["bad_resumes"]))
            low = sum(c["low_xy_travels"] for c in rv)
            parts.append(f"{variant}: obj {b['cancelled']} {b['bad_resumes']}/{b['resumes']} bad, xy {b['max_xy_err']} mm, e {b['max_abs_e_err']}; low travels {low}")
        return "<br>".join(parts)
    first = True
    for kind, s in d["transitions"].items():
        b = s["lines"].get("between_objects_gcode", {})
        print(f"| {n if first else ''} | {kind} | {s['count']} | {s.get('final_xy_travel', {})} | {b if b else '-'} | {worst('whole') if first else ''} | {worst('mid') if first else ''} |")
        first = False
    details.append((n, d))
print()
for n, d in details:
    print(f"### {n}")
    for kind, s in d["transitions"].items():
        print(f"- {kind} ({s['count']}):")
        for sig, c in sorted(s["signatures"].items(), key=lambda x: -x[1])[:3]:
            print(f"  - {c}x `{sig}`")
    br = d["brim"]
    if br["brim_extrusion_lines"]:
        print("- skirt/brim print order: " + "; ".join(f"{o['what']} ({o['lines']} lines)" for o in br["order"][:12]))
    print()
