#!/usr/bin/env python3
"""#178 residual: deviation of the external perimeter on the arc side of an arc bar from the ideal centre line
(the arc offset inwards by half the external perimeter width), on one layer.
The bar is centred at (125, 105) by --center. Only the arc away from the corners (|x| < 70 mm) is measured, sampled every 0.02 mm.
Usage: python3 -B arc_dev.py <gcode> <R> [z]"""
import math
import re
import sys

import numpy as np


def ext_paths(path, z0):
    z = None; role = ""; x = y = 0.0; cur = []; out = []; ew = 0.45
    for line in open(path):
        if line.startswith("; external_perimeter_extrusion_width"):
            ew = float(line.split("=")[1])
        if line.startswith(";TYPE:"):
            role = line[6:].strip()
        if line.startswith(";Z:"):
            z = float(line[3:])
        if line.startswith(("G1", "G0")):
            d = dict(re.findall(r"([XYZE])([-\d.]+)", line.split(";")[0]))
            nx, ny = float(d.get("X", x)), float(d.get("Y", y))
            ext = line.startswith("G1") and "E" in d and float(d["E"]) > 0
            if z is not None and abs(z - z0) < 1e-3 and role.lower().startswith("external") and ext and (nx, ny) != (x, y):
                if not cur:
                    cur = [(x, y)]
                cur.append((nx, ny))
            elif cur:
                out.append(cur); cur = []
            x, y = nx, ny
    if cur:
        out.append(cur)
    return out, ew


gcode, R = sys.argv[1], float(sys.argv[2])
z0 = float(sys.argv[3]) if len(sys.argv) > 3 else 2.0
L = 150.0
sag = R - math.sqrt(R * R - L * L / 4)
paths, ew = ext_paths(gcode, z0)
ctr = np.array([125.0, 105.0 - (8.0 + sag) / 2 + 8.0 + sag - R])
ideal = R - ew / 2
devs, n_vertices, n_segments, seg_lengths = [], 0, 0, []
for p in paths:
    P = np.array(p)
    for a, b in zip(P[:-1], P[1:]):
        # Sample every segment; measure the samples on the arc side away from the corners.
        s = a + np.outer(np.linspace(0, 1, max(65, int(np.linalg.norm(b - a) / 0.02))), b - a)
        s = s[(np.abs(s[:, 0] - 125) < 70) & (s[:, 1] > 105)]
        if len(s) == 0:
            continue
        n_segments += 1
        seg_lengths.append(float(np.linalg.norm(b - a)))
        devs.extend(np.abs(np.linalg.norm(s - ctr, axis=1) - ideal))
devs = np.array(devs)
print("R=%g sagitta=%.4f layer z=%.2f arc-side segments=%d (mean %.2f mm, max %.2f mm) max dev=%.4f mm p99=%.4f mm"
      % (R, sag, z0, n_segments, np.mean(seg_lengths), np.max(seg_lengths), devs.max(), np.percentile(devs, 99)))
