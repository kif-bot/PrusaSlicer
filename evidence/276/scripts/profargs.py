#!/usr/bin/env python3
"""Print CLI profile arguments (one per line) for a printer from a --query-print-tool-filament-profiles JSON.

Usage: python3 -B profargs.py <query.json> <printer> <print name part> <filament name part> [filament slots]
"""
import json
import sys

q, printer, want_print, want_fil = sys.argv[1:5]
d = json.load(open(q))
prints = d["print_profiles"]
p = next((x for x in prints if want_print in x["name"]), prints[0])
n = int(sys.argv[5]) if len(sys.argv) > 5 else printer.count(",") + 1
tools = [t for t in dict.fromkeys(p.get("tool_print_profiles") or []) if t != "no tool"]
tool = next((t for t in tools if "SPEED" in t), tools[0] if tools else None)
fil = next((f for f in p["filament_profiles"] if want_fil in f), p["filament_profiles"][0])
args = ["--printer-profile", printer, "--print-profile", p["name"]]
if tool:
    args += ["--tool-print-profile", ",".join([tool] * n)]
args += ["--material-profile", ",".join([fil] * n)]
print("\n".join(args))
