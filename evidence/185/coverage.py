#!/usr/bin/env python3
"""Support coverage of overhangs, from G-code (G2/G3 arcs chorded by gmoves.py), on a raster of `px` mm.

For each layer N above the first:
  model(N)    = model extrusions of the layer (all roles except support, skirt/brim, wipe tower, custom), each line
                drawn `w` mm wide, holes filled (the solid cross-section);
  overhang(N) = model(N) minus model(N-1) grown by `d` = layer height / tan(threshold);
  covered(N)  = overhang(N) pixels within `r` mm of a support or support interface extrusion printed at a Z in
                [z(N) - dz, z(N)).
Prints the overhang area, the covered area and the covered share, in total and per 10 mm of height.
usage: coverage.py file.gcode threshold_deg [r=1.2] [dz=0.45] [w=0.45] [px=0.1]"""
import sys, math, collections
import numpy as np
import gmoves

path = sys.argv[1]
thr = float(sys.argv[2])
r = float(sys.argv[3]) if len(sys.argv) > 3 else 1.2
dz = float(sys.argv[4]) if len(sys.argv) > 4 else 0.45
w = float(sys.argv[5]) if len(sys.argv) > 5 else 0.45
px = float(sys.argv[6]) if len(sys.argv) > 6 else 0.1

SKIP = ('Skirt', 'Brim', 'Wipe', 'Custom', 'Prime')
model = collections.defaultdict(list); sup = collections.defaultdict(list)
for z, role, x0, y0, x1, y1, ext in gmoves.moves(path):
    if z is None or not ext or role is None: continue
    if role.startswith('Support'): sup[z].append((x0, y0, x1, y1))
    elif not role.startswith(SKIP): model[z].append((x0, y0, x1, y1))
zs = sorted(model)
allpts = np.array([s for z in zs for s in model[z]])
x_min = allpts[:, [0, 2]].min() - 3; y_min = allpts[:, [1, 3]].min() - 3
nx = int((allpts[:, [0, 2]].max() + 3 - x_min) / px) + 1; ny = int((allpts[:, [1, 3]].max() + 3 - y_min) / px) + 1

def draw(segs):
    g = np.zeros((ny, nx), bool)
    for x0, y0, x1, y1 in segs:
        n = max(1, int(math.hypot(x1 - x0, y1 - y0) / (px / 2)))
        t = np.linspace(0, 1, n + 1)
        ix = ((x0 + (x1 - x0) * t - x_min) / px).astype(int); iy = ((y0 + (y1 - y0) * t - y_min) / px).astype(int)
        ok = (ix >= 0) & (ix < nx) & (iy >= 0) & (iy < ny)
        g[iy[ok], ix[ok]] = True
    return g

def grow(g, rad):
    k = int(round(rad / px))
    if k <= 0: return g
    out = g.copy()
    for dy in range(-k, k + 1):
        dx = int(math.sqrt(k * k - dy * dy))
        row = np.roll(g, dy, axis=0)
        if dy > 0: row[:dy] = False
        elif dy < 0: row[dy:] = False
        # OR of horizontal shifts -dx..dx via a running window (prefix sums)
        c = np.cumsum(np.pad(row, ((0, 0), (dx + 1, dx)), constant_values=False).astype(np.int32), axis=1)
        out |= (c[:, 2 * dx + 1:] - c[:, :-(2 * dx + 1)]) > 0
    return out

def fill_holes(g):
    # Outside = flood fill of the free pixels from the raster border.
    free = ~g
    out = np.zeros_like(g); out[0, :] = free[0, :]; out[-1, :] = free[-1, :]; out[:, 0] = free[:, 0]; out[:, -1] = free[:, -1]
    while True:
        n = out.copy()
        n[1:, :] |= out[:-1, :]; n[:-1, :] |= out[1:, :]; n[:, 1:] |= out[:, :-1]; n[:, :-1] |= out[:, 1:]
        n &= free
        if (n == out).all(): return ~out
        out = n

tot_o = tot_c = 0
band = collections.defaultdict(lambda: [0, 0])
prev = None; prev_z = None
sup_z = sorted(sup)
for z in zs:
    cur = fill_holes(grow(draw(model[z]), w / 2))
    if prev is not None:
        h = z - prev_z
        over = cur & ~grow(prev, h / math.tan(math.radians(thr)) + px)
        if over.any():
            below = [s for sz in sup_z if z - dz <= sz < z - 1e-6 for s in sup[sz]]
            cov = over & grow(draw(below), r) if below else np.zeros_like(over)
            o = int(over.sum()); c = int(cov.sum())
            tot_o += o; tot_c += c
            b = band[int(z // 10) * 10]; b[0] += o; b[1] += c
    prev, prev_z = cur, z
a = px * px
for k in sorted(band):
    o, c = band[k]
    print(f'z {k:5.0f}-{k + 10:<5.0f} overhang {o * a:8.1f} mm2 covered {c * a:8.1f} mm2 ({100 * c / max(o, 1):5.1f} %)')
print(f'total overhang {tot_o * a:.1f} mm2, covered {tot_c * a:.1f} mm2 ({100 * tot_c / max(tot_o, 1):.1f} %)')
