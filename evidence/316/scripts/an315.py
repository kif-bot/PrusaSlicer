#!/usr/bin/env python3
"""#315: two cylinders (r=6, centres (110,110) and (140,110)) joined by a slab y 107..113 at z 15..20.
Bridge anchors (concave corners where the slab meets a cylinder) at x=115.196/134.804, y=107/113.
Per layer: start XY of each external perimeter loop, its distance to the nearest anchor, and whether it is
on the bridge span. Also the seam jump between consecutive layers."""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gcode  # noqa: E402

DX = math.sqrt(36 - 9)
ANCHORS = [(110 + DX, 107), (110 + DX, 113), (140 - DX, 107), (140 - DX, 113)]


def loop_starts(moves, role="External perimeter"):
    out = {}
    prev = None
    for m in moves:
        if gcode.is_extrusion(m):
            if m.role == role and (prev is None or prev.role != role or abs(prev.x1 - m.x0) > 1e-3 or abs(prev.y1 - m.y0) > 1e-3):
                out.setdefault(round(m.layer_z, 3), []).append((m.x0, m.y0, m.lineno))
            prev = m
        elif math.hypot(m.x1 - m.x0, m.y1 - m.y0) > 1e-6:
            prev = None
    return out


def main(path, zmin=12.0, zmax=23.0):
    starts = loop_starts(gcode.parse(path))
    print("file", os.path.basename(path))
    print("  z      seam_x   seam_y  d_anchor  on_bridge  jump   (only the loop that includes the bridge, z>=15)")
    prev = None
    stats = {"near": 0, "bridge": 0, "n": 0}
    for z in sorted(starts):
        if not (zmin <= z <= zmax):
            continue
        for (x, y, ln) in starts[z]:
            if z <= 15.0 + 1e-6 and x > 125:
                # before the bridge there are two loops: print both
                pass
            d = min(math.hypot(x - ax, y - ay) for ax, ay in ANCHORS)
            on_bridge = (110 + DX - 0.5 < x < 140 - DX + 0.5) and abs(y - 110) < 3.6
            jump = "" if prev is None else "%.2f" % math.hypot(x - prev[0], y - prev[1])
            print("  %-6.2f %7.2f %8.2f %8.2f  %-9s %s  (line %d)" % (z, x, y, d, on_bridge, jump, ln))
            if 15.0 < z <= 20.0 + 1e-6:
                stats["n"] += 1
                stats["near"] += d < 1.0
                stats["bridge"] += on_bridge
            prev = (x, y)
    print("  bridge layers (15<z<=20): %d loops, seam within 1 mm of an anchor: %d, seam on bridge span: %d" % (
        stats["n"], stats["near"], stats["bridge"]))


if __name__ == "__main__":
    main(sys.argv[1])
