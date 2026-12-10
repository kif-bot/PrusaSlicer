#!/usr/bin/env python3
"""Support extrusion inside the blocks of the ev25/mkgrid.py 'cells' grid (n x n, pitch), shrunk by 0.5 mm, below
the block top (8 mm). G2/G3 arcs included (gmoves.py). usage: inbox.py file.gcode n pitch"""
import sys, math, gmoves
f, n, pitch = sys.argv[1], int(sys.argv[2]), float(sys.argv[3])
cx, cy = 125 - (n - 1) * pitch / 2, 105 - (n - 1) * pitch / 2
boxes = [(cx + i * pitch + 9 - 4 + .5, cy + j * pitch - 15 + .5, cx + i * pitch + 9 + 4 - .5, cy + j * pitch + 15 - .5) for j in range(n) for i in range(n)]
def clip(x0, y0, x1, y1, b):  # Liang-Barsky length of segment inside box
    t0, t1, dx, dy = 0., 1., x1 - x0, y1 - y0
    for p, q in ((-dx, x0 - b[0]), (dx, b[2] - x0), (-dy, y0 - b[1]), (dy, b[3] - y0)):
        if p == 0:
            if q < 0: return 0.
        else:
            t = q / p
            if p < 0: t0 = max(t0, t)
            else: t1 = min(t1, t)
    return max(0., t1 - t0) * math.hypot(dx, dy)
tot = 0.; layers = set()
for z, role, x0, y0, x1, y1, ext in gmoves.moves(f):
    if ext and role and role.startswith('Support') and z is not None and z < 8 - 1e-6:
        l = sum(clip(x0, y0, x1, y1, b) for b in boxes)
        if l > 0: tot += l; layers.add(z)
print(f"{f}: support inside blocks below z 8: {tot:.1f} mm on {len(layers)} layers")
