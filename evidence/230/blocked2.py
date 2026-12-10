#!/usr/bin/env python3
"""Fast approximate variant of blocked.py: down-facing painted triangles are binned by centroid into a
0.5 mm XY grid; a support segment counts as blocked if a binned triangle (3x3 cells) lies 0..gap above it.
usage: blocked2.py file.gcode painted.npy [--gap 1.2] [--det 1]"""
import re, argparse
import numpy as np
ap = argparse.ArgumentParser(); ap.add_argument('g'); ap.add_argument('npy'); ap.add_argument('--gap', type=float, default=1.2); ap.add_argument('--det', type=float, default=1.0); ap.add_argument('--cell', type=float, default=0.5)
a = ap.parse_args()
P = np.load(a.npy).reshape(-1, 3, 3)
n = np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0]) * np.sign(a.det)
T = P[n[:, 2] < 0]; Cn = T.mean(1)
grid = {}
for x, y, z in Cn:
    grid.setdefault((int(x // a.cell), int(y // a.cell)), []).append(z)
grid = {k: np.array(v) for k, v in grid.items()}
tot = 0.0; blk = 0.0; zs = set(); box = [1e9, 1e9, 1e9, -1e9, -1e9, -1e9]
z = None; x = y = None; role = None
for line in open(a.g, errors='replace'):
    if line.startswith(';Z:'): z = float(line[3:]); continue
    if line.startswith(';TYPE:'): role = line[6:].strip(); continue
    if not line.startswith('G1 '): continue
    m = dict((k, float(v)) for k, v in re.findall(r'([XYE])([-\d.]+)', line.split(';')[0]))
    nx, ny = m.get('X', x), m.get('Y', y)
    if 'E' in m and m['E'] > 0 and x is not None and role and role.startswith('Support'):
        L = float(np.hypot(nx - x, ny - y)); tot += L
        mx, my = (x + nx) / 2, (y + ny) / 2; cx, cy = int(mx // a.cell), int(my // a.cell)
        hit = False
        for dx in (-1, 0, 1):
            for dy in (-1, 0, 1):
                v = grid.get((cx + dx, cy + dy))
                if v is not None and ((v >= z) & (v <= z + a.gap)).any(): hit = True
        if hit:
            blk += L; zs.add(z); box = [min(box[0], mx), min(box[1], my), min(box[2], z), max(box[3], mx), max(box[4], my), max(box[5], z)]
    x, y = nx, ny
print(f'{a.g}: down-facing painted {len(T)}/{len(P)}; support {tot:.0f} mm, under painted {blk:.0f} mm in {len(zs)} layers, bbox {np.round(box,1).tolist() if blk else "-"}')
