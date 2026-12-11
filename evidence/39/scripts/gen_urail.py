#!/usr/bin/env python3
"""#317 generic model: a U-shaped prism, two long rails 100 x R mm joined by a thin end wall of T mm,
so that the rails get inner perimeter loops of their own while one external perimeter runs around the U."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gen_models import prism_xy, write_stl
out = sys.argv[1]
for R, T in ((2.5, 1.0), (3.0, 1.0), (2.5, 0.8)):
    poly = [(0, 0), (100, 0), (100, 80), (0, 80), (0, 80 - R), (100 - T, 80 - R), (100 - T, R), (0, R)]
    write_stl(prism_xy(poly, 0, 10), os.path.join(out, "urail_r%s_t%s.stl" % (R, T)))

import math
def fillet_u(R, T, r, n=8):
    # inner concave corners at (100-T, 80-R) and (100-T, R), rounded with radius r
    pts = [(0, 0), (100, 0), (100, 80), (0, 80), (0, 80 - R)]
    cx, cy = 100 - T - r, 80 - R - r          # corner (100-T, 80-R): arc from (cx, 80-R) to (100-T, cy)
    for i in range(n + 1):
        a = math.radians(90 - 90 * i / n)
        pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    cx, cy = 100 - T - r, R + r                # corner (100-T, R): arc from (100-T, cy) to (cx, R)
    for i in range(n + 1):
        a = math.radians(0 - 90 * i / n)
        pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    pts.append((0, R))
    return pts
for r in (1.0, 3.0):
    write_stl(prism_xy(fillet_u(2.5, 1.0, r), 0, 10), os.path.join(out, "urail_fillet%s.stl" % r))
