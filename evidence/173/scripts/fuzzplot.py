#!/usr/bin/env python3
"""Plot the perimeters of one layer with the fuzzy-painted facets crossing that layer (thick green).
usage: fuzzplot.py file.3mf file.gcode z out.png [xmin ymin xmax ymax] [--title T]"""
import sys, runpy, argparse, re, math
import numpy as np
import matplotlib; matplotlib.use('Agg'); import matplotlib.pyplot as plt
from matplotlib.collections import LineCollection
def arc_points(cmd, x, y, nx, ny, i, j, step=0.2):
    """Points along a G2 (clockwise) or G3 (counterclockwise) arc from (x, y) to (nx, ny) around (x + i, y + j)."""
    cx, cy = x + i, y + j; r = math.hypot(i, j); a0 = math.atan2(y - cy, x - cx); a1 = math.atan2(ny - cy, nx - cx)
    sweep = (a0 - a1) % (2 * math.pi) if cmd == 'G2' else (a1 - a0) % (2 * math.pi)
    if sweep < 1e-9: sweep = 2 * math.pi
    sign = -1 if cmd == 'G2' else 1; n = max(2, int(r * sweep / step) + 1)
    return [(cx + r * math.cos(a0 + sign * sweep * k / n), cy + r * math.sin(a0 + sign * sweep * k / n)) for k in range(1, n)] + [(nx, ny)]
ap = argparse.ArgumentParser(); ap.add_argument('tmf'); ap.add_argument('gcode'); ap.add_argument('z', type=float); ap.add_argument('out')
ap.add_argument('bbox', nargs='*', type=float); ap.add_argument('--title', default='')
a = ap.parse_args()
sys.argv = ['fuzzpaint', a.tmf, '/dev/null']
g = runpy.run_path(__file__.replace('fuzzplot.py', 'fuzzpaint.py'))
segs = {}; started = False; zcur = None; role = None; x = y = None; prevz = 0
for line in open(a.gcode, errors='replace'):
    if line.startswith(';Z:'):
        zz = float(line[3:])
        if started and zz > zcur + 1e-6: break
        if not started and zz >= a.z - 1e-6: started = True; zcur = zz; lh = zz - prevz
        prevz = zz; continue
    if line.startswith(';TYPE:'): role = line[6:].strip(); continue
    c = line.split(';')[0].strip()
    if not c.startswith(('G1 ', 'G0 ', 'G2 ', 'G3 ')): continue
    m = dict((k, float(v)) for k, v in re.findall(r'([XYEIJ])([-\d.]+)', c)); nx, ny = m.get('X', x), m.get('Y', y)
    if started and 'E' in m and m['E'] > 0 and x is not None and role in ('External perimeter', 'Perimeter'):
        pts = arc_points(c[:2], x, y, nx, ny, m.get('I', 0.), m.get('J', 0.)) if c.startswith(('G2', 'G3')) else [(nx, ny)]
        for q in pts: segs.setdefault(role, []).append(((x, y), q)); x, y = q
    x, y = nx, ny
ps = g['painted_segments'](zcur - 0.5 * lh)
fig, ax = plt.subplots(figsize=(9, 9), dpi=110)
ax.add_collection(LineCollection([(tuple(p), tuple(q)) for p, q in ps], colors='#2ca02c', linewidths=5, alpha=0.35, label=f'painted fuzzy facets ({len(ps)})'))
for r, col in (('External perimeter', '#d62728'), ('Perimeter', '#ff9f1c')):
    if r in segs: ax.add_collection(LineCollection(segs[r], colors=col, linewidths=1, label=r))
ax.set_aspect('equal'); ax.autoscale()
if len(a.bbox) == 4: ax.set_xlim(a.bbox[0], a.bbox[2]); ax.set_ylim(a.bbox[1], a.bbox[3])
ax.legend(loc='upper right', fontsize=7); ax.set_title(f'{a.title} z={zcur}', fontsize=9); fig.tight_layout(); fig.savefig(a.out); print(a.out, zcur)
