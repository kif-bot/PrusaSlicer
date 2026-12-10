#!/usr/bin/env python3
"""Render one layer of a G-code file to PNG, extrusions coloured by role.
usage: render.py file.gcode z out.png [xmin ymin xmax ymax] [--title T] [--only role,role]
The layer is the first ';Z:' at or above z. Extrusions of a role named in --only are drawn; default all."""
import sys, re, argparse
import matplotlib; matplotlib.use('Agg')
import matplotlib.pyplot as plt
from matplotlib.collections import LineCollection
ap = argparse.ArgumentParser(); ap.add_argument('gcode'); ap.add_argument('z', type=float); ap.add_argument('out')
ap.add_argument('bbox', nargs='*', type=float); ap.add_argument('--title', default=''); ap.add_argument('--only', default='')
ap.add_argument('--obj', default='', help='only extrusions printed while ; printing object <name> is active')
a = ap.parse_args()
COL = {'External perimeter': '#d62728', 'Perimeter': '#ff9f1c', 'Overhang perimeter': '#1f77b4', 'Internal infill': '#8c564b',
       'Solid infill': '#9467bd', 'Top solid infill': '#e377c2', 'Bridge infill': '#17becf', 'Gap fill': '#2ca02c',
       'Skirt/Brim': '#7f7f7f', 'Support material': '#bcbd22', 'Support material interface': '#7f7f00'}
only = set(a.only.split(',')) if a.only else None
segs = {}; zcur = None; role = '?'; x = y = None; width = 0.45; obj = ''; started = False; done = False
for line in open(a.gcode, errors='replace'):
    if line.startswith(';Z:'):
        z = float(line[3:])
        if started and z > zcur + 1e-6: break
        if not started and z >= a.z - 1e-6: started = True; zcur = z
        continue
    if line.startswith(';TYPE:'): role = line[6:].strip(); continue
    if line.startswith(';WIDTH:'): width = float(line[7:]); continue
    if line.startswith('; printing object '): obj = line[18:].strip(); continue
    if line.startswith('; stop printing object'): obj = ''; continue
    code = line.split(';')[0].strip()
    if not code.startswith(('G1 ', 'G0 ', 'G2 ', 'G3 ')): continue
    m = dict((k, float(v)) for k, v in re.findall(r'([XYE])([-\d.]+)', code))
    nx, ny = m.get('X', x), m.get('Y', y)
    if started and 'E' in m and m['E'] > 0 and x is not None and (only is None or role in only) and (not a.obj or a.obj in obj):
        segs.setdefault(role, []).append(((x, y), (nx, ny)))
    x, y = nx, ny
fig, ax = plt.subplots(figsize=(8, 8), dpi=110)
for r, s in segs.items():
    ax.add_collection(LineCollection(s, colors=COL.get(r, 'k'), linewidths=1.2, label=f'{r} ({len(s)})'))
ax.set_aspect('equal'); ax.autoscale()
if len(a.bbox) == 4: ax.set_xlim(a.bbox[0], a.bbox[2]); ax.set_ylim(a.bbox[1], a.bbox[3])
ax.legend(loc='upper right', fontsize=7); ax.set_title(f'{a.title} z={zcur}', fontsize=9)
fig.tight_layout(); fig.savefig(a.out); print(a.out, zcur, {r: len(s) for r, s in segs.items()})
