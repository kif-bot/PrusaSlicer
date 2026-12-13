#!/usr/bin/env python3
"""Per layer, tool and extrusion type: the X extent and the length of the extrusions in a Z window (#276: which
layers carry the painted region as a region of its own).

Usage: python3 -B regions.py <z min> <z max> <file.gcode>...
"""
import re
import sys

WORD = re.compile(r"([A-Z])(-?[\d.]+)")


def main():
    lo, hi = float(sys.argv[1]), float(sys.argv[2])
    for path in sys.argv[3:]:
        print(f"## {path.split('/')[-1]}")
        print("| z | tool | type | x min | x max | length mm |")
        print("|---|---|---|---|---|---|")
        z, kind, tool, x, y = None, "", 0, 0.0, 0.0
        stats = {}
        for line in open(path, encoding="utf-8", errors="replace"):
            if line.startswith(";Z:"):
                z = float(line[3:])
                continue
            if line.startswith(";TYPE:"):
                kind = line[6:].strip()
                continue
            s = line.split(";")[0].strip()
            m = re.match(r"^T(\d+)", s)
            if m:
                tool = int(m.group(1))
                continue
            if s.startswith("G1"):
                w = dict(WORD.findall(s[2:]))
                nx, ny = float(w.get("X", x)), float(w.get("Y", y))
                if "E" in w and float(w["E"]) > 0 and kind != "Wipe tower" and z is not None and lo <= z <= hi:
                    r = stats.setdefault((z, tool, kind), [1e9, -1e9, 0.0])
                    r[0], r[1] = min(r[0], nx), max(r[1], nx)
                    r[2] += ((nx - x) ** 2 + (ny - y) ** 2) ** 0.5
                x, y = nx, ny
        for (z, t, k), (a, b, n) in sorted(stats.items()):
            print(f"| {z:.2f} | T{t} | {k} | {a:.1f} | {b:.1f} | {n:.0f} |")
        print()


if __name__ == "__main__":
    main()
