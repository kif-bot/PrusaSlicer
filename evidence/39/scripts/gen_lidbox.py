#!/usr/bin/env python3
"""#317 slide-lid box approximation, built from overlapping closed boxes (slicing unites them):
floor 100x80x2, walls 2 mm up to H; a lid groove 1.2 mm deep x 2 mm high cut 3 mm below the rim on the
inside of the left, right and back walls is modelled by making those walls only 0.8 mm thick in the
groove band; the front wall stops 5 mm below the rim (lid slot)."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gen_models import prism_xy, merge, write_stl
def box(x0, y0, z0, x1, y1, z1):
    return prism_xy([(x0, y0), (x1, y0), (x1, y1), (x0, y1)], z0, z1)
out = sys.argv[1]
for H in (20, 25, 30, 40):
    W, G, GH, GB = 2.0, 1.2, 2.0, 3.0
    zg0, zg1 = H - GB - GH, H - GB
    parts = [box(0, 0, 0, 100, 80, 2)]
    # left (x 0..W), right (x 100-W..100), back (y 80-W..80) walls: full below and above the groove, thin in it
    for (a0, a1, b0, b1, thin) in ((0, W, 0, 80, (0, W - G, 0, 80)), (100 - W, 100, 0, 80, (100 - W + G, 100, 0, 80)),
                                   (0, 100, 80 - W, 80, (0, 100, 80 - W + G, 80))):
        parts.append(box(a0, b0, 0, a1, b1, zg0))
        parts.append(box(thin[0], thin[2], zg0, thin[1], thin[3], zg1))
        parts.append(box(a0, b0, zg1, a1, b1, H))
    parts.append(box(0, 0, 0, 100, W, H - 5))  # front wall, lower: lid slides in over it
    write_stl(merge(*parts), os.path.join(out, "lidbox_h%d.stl" % H))
