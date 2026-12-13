#!/usr/bin/env python3
"""Travels over the wipe tower at a low height (#275): a nozzle that crosses the tower just above its top can hit a
purge blob.

Usage: python3 -B xtower.py <file.gcode>...

The tower footprint is the bounding box of every `;TYPE:Wipe tower` extrusion, the tower top at a move is the highest
Z of a tower extrusion so far. A travel is an XY move without extrusion. For every travel that crosses the footprint
(its segment intersects the box), the clearance is the Z of the nozzle minus the tower top. Travels inside a tower block
(from `;TYPE:Wipe tower` to the next `;TYPE:`) are counted apart: they are the tower's own moves.

Prints, per file: number of travels over the tower outside its blocks, and how many have a clearance below 0.3 mm,
0.6 mm and 1 mm; the same for travels inside the tower blocks.
"""
import re
import sys

WORD = re.compile(r"([A-Z])(-?[\d.]+)")


def parse(path):
    """Yields (kind, x0, y0, x1, y1, z, extruding)."""
    relative = False
    pos = {"X": 0.0, "Y": 0.0, "Z": 0.0, "E": 0.0}
    kind = "none"
    with open(path, encoding="utf-8", errors="replace") as f:
        for raw in f:
            line = raw.rstrip("\n")
            if line.startswith(";TYPE:"):
                kind = line[6:]
                continue
            code = line.split(";")[0].strip()
            if not code:
                continue
            if code.startswith("M83"):
                relative = True
            elif code.startswith("M82"):
                relative = False
            elif code.startswith("G92"):
                for k, v in WORD.findall(code[3:]):
                    if k == "E":
                        pos["E"] = float(v)
            elif re.match(r"^G[0-3]\b", code):
                w = dict(WORD.findall(code[2:]))
                x, y = float(w.get("X", pos["X"])), float(w.get("Y", pos["Y"]))
                z = float(w.get("Z", pos["Z"]))
                e = 0.0
                if "E" in w:
                    ev = float(w["E"])
                    e = ev if relative else ev - pos["E"]
                    pos["E"] = pos["E"] + ev if relative else ev
                if (x, y) != (pos["X"], pos["Y"]):
                    yield kind, pos["X"], pos["Y"], x, y, max(z, pos["Z"]) if "Z" in w else z, e > 0
                pos["X"], pos["Y"], pos["Z"] = x, y, z


def crosses(box, x0, y0, x1, y1):
    """Liang-Barsky: does the segment intersect the box?"""
    bx0, by0, bx1, by1 = box
    t0, t1 = 0.0, 1.0
    dx, dy = x1 - x0, y1 - y0
    for p, q in ((-dx, x0 - bx0), (dx, bx1 - x0), (-dy, y0 - by0), (dy, by1 - y0)):
        if p == 0:
            if q < 0:
                return False
        else:
            r = q / p
            if p < 0:
                t0 = max(t0, r)
            else:
                t1 = min(t1, r)
    return t0 <= t1


def analyse(path):
    moves = list(parse(path))
    tower = [m for m in moves if m[0] == "Wipe tower" and m[6]]
    if not tower:
        return None
    box = (min(min(m[1], m[3]) for m in tower), min(min(m[2], m[4]) for m in tower),
           max(max(m[1], m[3]) for m in tower), max(max(m[2], m[4]) for m in tower))
    top = 0.0
    out = {"outside": [], "inside": []}
    for kind, x0, y0, x1, y1, z, extruding in moves:
        if extruding:
            if kind == "Wipe tower":
                top = max(top, z)
            continue
        if top > 0 and crosses(box, x0, y0, x1, y1):
            out["inside" if kind == "Wipe tower" else "outside"].append(z - top)
    return box, out


def main():
    print("| file | where | travels over the tower | clearance < 0.3 mm | < 0.6 mm | < 1 mm | min clearance |")
    print("|---|---|---|---|---|---|---|")
    for path in sys.argv[1:]:
        r = analyse(path)
        name = path.split("/")[-1]
        if r is None:
            print(f"| {name} | no wipe tower | | | | | |")
            continue
        _, out = r
        for where, c in out.items():
            low = [sum(1 for v in c if v < lim) for lim in (0.3, 0.6, 1.0)]
            print(f"| {name} | {where} blocks | {len(c)} | {low[0]} | {low[1]} | {low[2]} | "
                  f"{min(c):.2f} |" if c else f"| {name} | {where} blocks | 0 | | | | |")


if __name__ == "__main__":
    main()
