#!/usr/bin/env python3
"""Volumetric flow of every extrusion of a G-code, by extrusion type (`;TYPE:`) and tool.

Usage: python3 -B flow.py [--diameter 1.75] <file.gcode>...

An extrusion is a G0/G1 move with X/Y and E > 0. Its flow is E (mm of filament) * filament area / move time, the
time being the XY length over the current feed rate (F, mm/min, set by this or an earlier line). The wipe tower
is the `;TYPE:Wipe tower` block of 2.9 and 3.0, split by its `; CP ...` comments (UNLOAD: ramming and the cooling
moves, which push the filament back and forth in the nozzle and do not deposit it; WIPE: the purge; EMPTY GRID: a
sparse layer). Moves without XY (ramming in place, loading) are not counted. With
`G2`/`G3` arcs the chord length is used (an underestimate of the length, so an overestimate of the flow).

Prints, per file, a table: type, tool, number of extrusions, maximum flow, 95th percentile, median, and the line of
the maximum.
"""
import collections
import math
import re
import sys

WORD = re.compile(r"([A-Z])(-?[\d.]+)")


def analyse(path, diameter):
    area = math.pi * diameter * diameter / 4
    relative = False
    pos = {"X": 0.0, "Y": 0.0, "E": 0.0}
    feed = 0.0
    kind = "none"
    section = ""
    tool = 0
    flows = collections.defaultdict(list)
    with open(path, encoding="utf-8", errors="replace") as f:
        for number, raw in enumerate(f, 1):
            line = raw.rstrip("\n")
            if line.startswith(";TYPE:"):
                kind = line[6:]
                section = ""
                continue
            if line.startswith("; CP ") and kind == "Wipe tower":
                # The part of a wipe tower block: TOOLCHANGE UNLOAD (ramming, cooling moves), LOAD, WIPE (the
                # purge), EMPTY GRID (sparse layer), ...
                section = line[5:].strip()
                continue
            code = line.split(";")[0].strip()
            if not code:
                continue
            if code.startswith("M83"):
                relative = True
            elif code.startswith("M82"):
                relative = False
            elif re.match(r"^T\d+\b", code):
                tool = int(re.match(r"^T(\d+)", code).group(1))
            elif code.startswith("G92"):
                for k, v in WORD.findall(code[3:]):
                    if k == "E":
                        pos["E"] = float(v)
            elif re.match(r"^G[0-3]\b", code):
                words = dict(WORD.findall(code[2:]))
                if "F" in words:
                    feed = float(words["F"])
                x = float(words.get("X", pos["X"]))
                y = float(words.get("Y", pos["Y"]))
                e = None
                if "E" in words:
                    ev = float(words["E"])
                    e = ev if relative else ev - pos["E"]
                    pos["E"] = pos["E"] + ev if relative else ev
                length = math.hypot(x - pos["X"], y - pos["Y"])
                pos["X"], pos["Y"] = x, y
                if e is not None and e > 0 and length > 1e-6 and feed > 0:
                    flow = e * area / (length / (feed / 60.0))
                    flows[(f"{kind} / {section}" if section else kind, tool)].append((flow, number))
    return flows


def main():
    args = sys.argv[1:]
    diameter = 1.75
    if args and args[0] == "--diameter":
        diameter = float(args[1])
        args = args[2:]
    for path in args:
        flows = analyse(path, diameter)
        print(f"## {path.split('/')[-1]}")
        print("| type | tool | extrusions | max mm³/s | p95 mm³/s | median mm³/s | line of max |")
        print("|---|---|---|---|---|---|---|")
        for (kind, tool), values in sorted(flows.items()):
            values.sort()
            p95 = values[int(0.95 * (len(values) - 1))][0]
            median = values[(len(values) - 1) // 2][0]
            print(f"| {kind} | T{tool} | {len(values)} | {values[-1][0]:.2f} | {p95:.2f} | {median:.2f} | {values[-1][1]} |")
        print()


if __name__ == "__main__":
    main()
