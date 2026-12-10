#!/usr/bin/env python3
"""Support extrusions of one layer over the down-facing painted triangles 0..gap mm above it.
usage: overlay.py file.gcode painted.npy Z out.png [--bbox x0,y0,x1,y1] [--gap 1.2] [--det 1]"""
import re, argparse
import numpy as np
import matplotlib; matplotlib.use('Agg')
import matplotlib.pyplot as plt
from matplotlib.collections import PolyCollection, LineCollection
ap = argparse.ArgumentParser(); ap.add_argument('g'); ap.add_argument('npy'); ap.add_argument('z', type=float); ap.add_argument('out')
ap.add_argument('--bbox'); ap.add_argument('--gap', type=float, default=1.2); ap.add_argument('--det', type=float, default=1.0)
a = ap.parse_args()
P = np.load(a.npy).reshape(-1, 3, 3)
n = np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0]) * np.sign(a.det)
T = P[n[:, 2] < 0]; zc = T[:, :, 2].mean(1)
T = T[(zc >= a.z) & (zc <= a.z + a.gap)]
segs = {'Support material': [], 'Support material interface': [], 'other': []}
z = None; x = y = None; role = None
for line in open(a.g, errors='replace'):
    if line.startswith(';Z:'): z = float(line[3:]); continue
    if line.startswith(';TYPE:'): role = line[6:].strip(); continue
    if not line.startswith('G1 '): continue
    m = dict((k, float(v)) for k, v in re.findall(r'([XYE])([-\d.]+)', line.split(';')[0]))
    nx, ny = m.get('X', x), m.get('Y', y)
    if z is not None and abs(z - a.z) < 1e-6 and 'E' in m and m['E'] > 0 and x is not None:
        segs[role if role in segs else 'other'].append([(x, y), (nx, ny)])
    x, y = nx, ny
fig, ax = plt.subplots(figsize=(9, 9)); ax.set_facecolor('#202020')
ax.add_collection(PolyCollection(T[:, :, :2], facecolor='#ff3030', edgecolor='none', alpha=0.45))
ax.add_collection(LineCollection(segs['other'], colors='#707070', linewidths=0.8))
ax.add_collection(LineCollection(segs['Support material'], colors='#00ff00', linewidths=1.5))
ax.add_collection(LineCollection(segs['Support material interface'], colors='#00a0ff', linewidths=1.5))
if a.bbox: b = [float(v) for v in a.bbox.split(',')]; ax.set_xlim(b[0], b[2]); ax.set_ylim(b[1], b[3])
else: ax.autoscale()
ax.set_aspect('equal'); ax.set_title(f'z={a.z}: support (green), object (grey), painted blockers {a.gap} mm above (red)')
fig.savefig(a.out, dpi=90, bbox_inches='tight', metadata={'Software': None})
