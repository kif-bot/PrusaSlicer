#!/usr/bin/env python3
"""Enclosed gaps: uncovered pockets fully surrounded by printed beads (area 0.01..1 mm2).
Needs no model outline. Usage: enclosed_gaps.py <gcode> <z1,z2,...>"""
import math
import sys

import numpy as np
from scipy import ndimage

from gcode_metrics import parse, bead_widths, paint


def enclosed(gcode, zs, px=0.02):
    cfg, layers = parse(gcode)
    fil = math.pi * 1.75 ** 2 / 4
    out = []
    for z in zs:
        l = min(layers, key=lambda L: abs(L["z"] - z))
        bead_widths(l, fil, l["h"] or 0.2)
        mv = [m for m in l["moves"] if m["len"] > 0]
        pts = np.array([p for m in mv for p in m["pts"]])
        org = (pts[:, 0].min() - 1, pts[:, 1].min() - 1)
        shape = (int((np.ptp(pts[:, 1]) + 2) / px) + 1, int((np.ptp(pts[:, 0]) + 2) / px) + 1)
        cov = paint(mv, org, shape, px) > 0
        holes = ndimage.binary_fill_holes(cov) & ~cov
        holes = ndimage.binary_opening(holes)
        lab, n = ndimage.label(holes)
        areas = ndimage.sum(holes, lab, np.arange(1, n + 1)) * px * px if n else np.array([])
        small = areas[(areas >= 0.01) & (areas <= 1.0)]
        out.append((l["z"], int(len(small)), round(float(small.sum()), 3), round(float(small.max()) if len(small) else 0.0, 3)))
    return out


if __name__ == "__main__":
    for r in enclosed(sys.argv[1], [float(z) for z in sys.argv[2].split(",")]):
        print("z=%.2f pockets=%d area=%.3f mm2 max=%.3f mm2" % r)
