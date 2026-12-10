#!/usr/bin/env python3
"""Support extrusions standing on nothing: for each print Z, the length of support paths farther than `tol` mm from
every extrusion (any role) printed at a Z in [z - dz, z) (all tool changes and interleaved layers merged), on a 0.1 mm
raster. Extrusions at the lowest Z stand on the bed. G2/G3 arcs are included (gmoves.py).
usage: floating2.py file.gcode [tol=1.5] [dz=0.45] [min_report=5]"""
import sys, re, collections
import numpy as np
tol = float(sys.argv[2]) if len(sys.argv) > 2 else 1.5
dz = float(sys.argv[3]) if len(sys.argv) > 3 else 0.45
minrep = float(sys.argv[4]) if len(sys.argv) > 4 else 5.
R = 0.1
import gmoves
allseg = collections.defaultdict(list); supseg = collections.defaultdict(list)
for z, role, x0, y0, x1, y1, ext in gmoves.moves(sys.argv[1]):
    if z is None or not ext: continue
    s = (x0, y0, x1, y1); allseg[z].append(s)
    if role and role.startswith('Support'): supseg[z].append(s)
def samples(segs):
    pts = []; lens = []
    for x0, y0, x1, y1 in segs:
        l = ((x1-x0)**2 + (y1-y0)**2) ** 0.5; n = max(1, int(l / R))
        t = (np.arange(n) + 0.5) / n
        pts.append(np.stack([x0 + (x1-x0)*t, y0 + (y1-y0)*t], 1)); lens.append(np.full(n, l / n))
    return (np.concatenate(pts), np.concatenate(lens)) if pts else (np.zeros((0, 2)), np.zeros(0))
zs = sorted(allseg)
allpts = np.concatenate([samples(allseg[q])[0] for q in zs])
x0, y0 = allpts.min(0) - tol - 1
nx_, ny_ = ((allpts.max(0) + tol + 1 - [x0, y0]) / R).astype(int) + 1
k = int(round(tol / R)); yy, xx = np.mgrid[-k:k+1, -k:k+1]; disk = np.argwhere(xx**2 + yy**2 <= k*k) - k
total = 0.; worst = []
for zi in zs[1:]:
    if not supseg[zi]: continue
    below = [s for q in zs if zi - dz - 1e-6 <= q < zi for s in allseg[q]]
    grid = np.zeros((nx_, ny_), bool)
    p, _ = samples(below)
    if len(p):
        ij = np.unique(((p - [x0, y0]) / R).astype(int), axis=0)
        for di, dj in disk:
            grid[np.clip(ij[:, 0] + di, 0, nx_-1), np.clip(ij[:, 1] + dj, 0, ny_-1)] = True
    q, w = samples(supseg[zi])
    qi = ((q - [x0, y0]) / R).astype(int)
    bad = ~grid[qi[:, 0], qi[:, 1]]
    fl = float(w[bad].sum())
    if fl > minrep:
        c = q[bad].mean(0)
        print(f"z {zi:.2f}: floating support {fl:.1f} mm around ({c[0]:.1f}, {c[1]:.1f})")
    total += fl
print(f"total floating support {total:.1f} mm")
