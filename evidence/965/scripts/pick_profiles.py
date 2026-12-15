#!/usr/bin/env python3
"""Pick the first print profile whose name contains <print substring>, and the first of its
filament profiles containing <filament substring>, from the JSON printed by
--query-print-tool-filament-profiles (the JSON may follow log lines).
Usage: pick_profiles.py <query output> <print substring> <filament substring>"""
import json, sys

text = open(sys.argv[1], errors="replace").read()
d = json.loads(text[text.index("\n{") + 1:] if not text.startswith("{") else text)
pr, fi = "", ""
for p in d.get("print_profiles", []):
    if sys.argv[2] in p["name"]:
        pr = p["name"]
        fi = next((f for f in p.get("filament_profiles", []) if sys.argv[3] in f), "")
        break
print(pr)
print(fi)
