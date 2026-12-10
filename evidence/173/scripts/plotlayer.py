#!/usr/bin/env python3
"""Plot the perimeters of one layer of two G-code files side by side.
usage: plotlayer.py master.gcode fix.gcode z out.png [title] [xmin,xmax,ymin,ymax]"""
import sys, math
import matplotlib; matplotlib.use('Agg'); import matplotlib.pyplot as plt
def paths(fn, zt):
    out = []; z = None; x = y = 0.; role = ''; cur = None
    for l in open(fn):
        if l.startswith(';Z:'): z = round(float(l[3:]), 3); continue
        if l.startswith(';TYPE:'): role = l[6:].strip(); cur = None; continue
        if l.startswith('G1') or l.startswith('G0'):
            p = dict((t[0], float(t[1:])) for t in l.split(';')[0].split()[1:] if t[0] in 'XYZE')
            nx, ny = p.get('X', x), p.get('Y', y)
            if z == zt and role in ('External perimeter', 'Perimeter') and p.get('E', 0) > 0 and l.startswith('G1'):
                if cur is None or cur[1][-1] != (x, y): cur = (role, [(x, y)]); out.append(cur)
                cur[1].append((nx, ny))
            else: cur = None
            x, y = nx, ny
    return out
z = float(sys.argv[3]); fig, axs = plt.subplots(1, 2, figsize=(18, 9))
for ax, fn, t in zip(axs, sys.argv[1:3], ['master', 'fix']):
    for role, pts in paths(fn, z):
        ax.plot([p[0] for p in pts], [p[1] for p in pts], '-', lw=0.5, color='#d62728' if role == 'External perimeter' else '#ff9f1c')
    if len(sys.argv) > 6:
        x0, x1, y0, y1 = map(float, sys.argv[6].split(',')); ax.set_xlim(x0, x1); ax.set_ylim(y0, y1)
    ax.set_aspect('equal'); ax.set_title(f'{t}, z = {z}' + (f' ({sys.argv[5]})' if len(sys.argv) > 5 else ''))
fig.tight_layout(); fig.savefig(sys.argv[4], dpi=110)
