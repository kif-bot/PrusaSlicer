#!/usr/bin/env python3
"""Extrusion paths of a G-code per layer, tool and extrusion type.

Usage: gpaths.py summary <gcode>            per layer z: tool/type -> extruded path length (mm), as JSON lines
       gpaths.py diff <master> <fix>       totals and layers where a type/tool length differs
       gpaths.py times <master> <fix>      extrusion time per tool/type at the programmed feedrate
"""
import json
import math
import sys
from collections import defaultdict


def parse(path):
    """Yield (z, tool, type, x0, y0, x1, y1, feedrate mm/min) for every extruding move."""
    x = y = 0.0
    feedrate = 1.0
    z = 0.0
    tool = 0
    kind = "none"
    relative_e = False
    e = 0.0
    with open(path, encoding="utf-8", errors="replace") as f:
        for raw in f:
            line = raw.split(";", 1)[0].strip()
            if raw.startswith(";Z:"):
                z = float(raw[3:])
                continue
            if raw.startswith(";TYPE:"):
                kind = raw[6:].strip()
                continue
            if not line:
                continue
            words = line.split()
            cmd = words[0]
            if cmd == "M83":
                relative_e = True
            elif cmd == "M82":
                relative_e = False
            elif cmd.startswith("T") and cmd[1:].isdigit():
                tool = int(cmd[1:])
            elif cmd == "G92":
                for w in words[1:]:
                    if w[0] == "E":
                        e = float(w[1:])
            elif cmd in ("G0", "G1"):
                nx, ny, de = x, y, 0.0
                for w in words[1:]:
                    if w[0] == "X":
                        nx = float(w[1:])
                    elif w[0] == "Y":
                        ny = float(w[1:])
                    elif w[0] == "F":
                        feedrate = float(w[1:])
                    elif w[0] == "E":
                        v = float(w[1:])
                        de = v if relative_e else v - e
                        e = e + de if relative_e else v
                if de > 0 and (nx != x or ny != y):
                    yield z, tool, kind, x, y, nx, ny, feedrate
                x, y = nx, ny


def summary(path):
    out = defaultdict(lambda: defaultdict(float))
    for z, tool, kind, x0, y0, x1, y1, _ in parse(path):
        out[round(z, 3)][f"T{tool} {kind}"] += math.hypot(x1 - x0, y1 - y0)
    return out


def times(path):
    """Extrusion time per tool and type at the programmed feedrate (no acceleration), in seconds."""
    out = defaultdict(float)
    for z, tool, kind, x0, y0, x1, y1, feedrate in parse(path):
        out[f"T{tool} {kind}"] += math.hypot(x1 - x0, y1 - y0) / (feedrate / 60.0)
    return out


if __name__ == "__main__":
    if sys.argv[1] == "summary":
        for z, d in sorted(summary(sys.argv[2]).items()):
            print(json.dumps({"z": z, **{k: round(v, 1) for k, v in d.items()}}))
    elif sys.argv[1] == "times":
        a, b = times(sys.argv[2]), times(sys.argv[3])
        for k in sorted(set(a) | set(b)):
            d = b.get(k, 0.0) - a.get(k, 0.0)
            if abs(d) >= 0.5:
                print(f"{k}: master {a.get(k, 0.0):.0f} s, fix {b.get(k, 0.0):.0f} s, {d:+.0f} s")
    elif sys.argv[1] == "diff":
        a, b = summary(sys.argv[2]), summary(sys.argv[3])
        totals = defaultdict(float)
        rows = []
        for z in sorted(set(a) | set(b)):
            for k in sorted(set(a.get(z, {})) | set(b.get(z, {}))):
                d = b.get(z, {}).get(k, 0.0) - a.get(z, {}).get(k, 0.0)
                totals[k] += d
                if abs(d) > 1.0:
                    rows.append((z, k, round(a.get(z, {}).get(k, 0.0), 1), round(b.get(z, {}).get(k, 0.0), 1)))
        for k, v in sorted(totals.items()):
            print(f"total {k}: {v:+.1f} mm")
        for r in rows[:80]:
            print(*r)
