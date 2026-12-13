#!/usr/bin/env python3
"""Generated models for the E32 triage. Usage: python3 -B gen_models.py <out-dir>

cube20.stl   20 x 20 x 20 mm cube.
box40.stl    40 x 40 x 20 mm box.
"""
import os
import struct
import sys


def box(x0, y0, z0, x1, y1, z1):
    v = [(x, y, z) for z in (z0, z1) for y in (y0, y1) for x in (x0, x1)]
    t = [(0, 2, 1), (1, 2, 3), (4, 5, 6), (5, 7, 6), (0, 1, 4), (1, 5, 4), (2, 6, 3), (3, 6, 7), (0, 4, 2), (2, 4, 6),
         (1, 3, 5), (3, 7, 5)]
    return v, t


def write_stl(path, mesh):
    v, t = mesh
    with open(path, "wb") as f:
        f.write(b"\0" * 80)
        f.write(struct.pack("<I", len(t)))
        for a, b, c in t:
            f.write(struct.pack("<3f", 0, 0, 0))
            for i in (a, b, c):
                f.write(struct.pack("<3f", *v[i]))
            f.write(b"\0\0")


out = sys.argv[1]
os.makedirs(out, exist_ok=True)
write_stl(os.path.join(out, "cube20.stl"), box(0, 0, 0, 20, 20, 20))
write_stl(os.path.join(out, "box40.stl"), box(0, 0, 0, 40, 40, 20))
