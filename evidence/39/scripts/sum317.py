#!/usr/bin/env python3
"""#317 summary for the reporter project variants. Zones: fillet z<=5, walls 5<z<=Hw, lid z>Hw where
Hw = height - 7.12 (the uniform wall zone ends at 22.88 for the 30 mm box). Counts loop starts
(perimeter loops) and travel endpoints that are on a side wall more than CORNER_R from a corner."""
import math, os, sys, re
from collections import Counter, defaultdict
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gcode
R = float(os.environ.get("CORNER_R", 4.0))
def main(path):
    moves = gcode.parse(path)
    ext = [m for m in moves if gcode.is_extrusion(m) and m.role == "External perimeter"]
    xs = [m.x1 for m in ext]; ys = [m.y1 for m in ext]
    x0, x1, y0, y1 = min(xs), max(xs), min(ys), max(ys)
    H = max(m.layer_z for m in moves if m.layer_z is not None and gcode.is_extrusion(m))
    hw = H - 7.12
    def where(x, y):
        nearx = min(abs(x - x0), abs(x - x1)); neary = min(abs(y - y0), abs(y - y1))
        if nearx > 2.6 and neary > 2.6: return "inside"
        if nearx <= 2.6 and neary <= 2.6: return "corner"
        along = neary if nearx <= 2.6 else nearx
        return "corner" if along < R else "wall"
    def zone(z):
        return "fillet" if z <= 5.0 + 1e-6 else ("walls" if z <= hw + 1e-6 else "lid")
    starts = Counter(); tr = Counter(); ex = defaultdict(list)
    prev = None; trav = []
    for m in moves:
        if gcode.is_extrusion(m):
            if trav:
                a, b = trav[0], trav[-1]
                for (x, y) in ((a.x0, a.y0), (b.x1, b.y1)):
                    if where(x, y) == "wall" and a.layer_z:
                        tr[zone(a.layer_z)] += 1
                        ex["trav_" + zone(a.layer_z)].append((a.layer_z, a.lineno, round(x, 2), round(y, 2), prev.role if prev else None, m.role))
                trav = []
            if m.role in ("External perimeter", "Perimeter") and (prev is None or prev.role != m.role or abs(prev.x1 - m.x0) > 1e-3 or abs(prev.y1 - m.y0) > 1e-3):
                w = where(m.x0, m.y0)
                if w == "wall":
                    starts[(zone(m.layer_z), m.role)] += 1
                    ex["start_" + zone(m.layer_z)].append((m.layer_z, m.lineno, m.role, round(m.x0, 2), round(m.y0, 2)))
            prev = m
        elif math.hypot(m.x1 - m.x0, m.y1 - m.y0) > 1e-6:
            trav.append(m)
    print("%s: H=%.1f wall zone 5..%.2f | loop starts on side wall: %s | travel endpoints on side wall: %s" % (
        os.path.basename(path), H, hw, dict(starts), dict(tr)))
    if "-v" in sys.argv:
        for k in sorted(ex):
            print("  ", k, len(ex[k]), ex[k][:8])
main(sys.argv[1])
