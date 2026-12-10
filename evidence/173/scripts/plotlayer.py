#!/usr/bin/env python3
"""Plot the perimeters of one layer of two G-code files side by side.
usage: plotlayer.py master.gcode fix.gcode z out.png [title] [xmin,xmax,ymin,ymax]"""
import sys, math
import matplotlib; matplotlib.use('Agg'); import matplotlib.pyplot as plt
def arc_points(cmd, x, y, nx, ny, i, j, step=0.2):
    """Points along a G2 (clockwise) or G3 (counterclockwise) arc from (x, y) to (nx, ny) around (x + i, y + j)."""
    cx, cy = x + i, y + j; r = math.hypot(i, j); a0 = math.atan2(y - cy, x - cx); a1 = math.atan2(ny - cy, nx - cx)
    sweep = (a0 - a1) % (2 * math.pi) if cmd == 'G2' else (a1 - a0) % (2 * math.pi)
    if sweep < 1e-9: sweep = 2 * math.pi
    sign = -1 if cmd == 'G2' else 1; n = max(2, int(r * sweep / step) + 1)
    return [(cx + r * math.cos(a0 + sign * sweep * k / n), cy + r * math.sin(a0 + sign * sweep * k / n)) for k in range(1, n)] + [(nx, ny)]
def paths(fn, zt):
    out = []; z = None; x = y = 0.; role = ''; cur = None
    for l in open(fn):
        if l.startswith(';Z:'): z = round(float(l[3:]), 3); continue
        if l.startswith(';TYPE:'): role = l[6:].strip(); cur = None; continue
        cmd = l[:3].strip()
        if cmd in ('G0', 'G1', 'G2', 'G3'):
            p = dict((t[0], float(t[1:])) for t in l.split(';')[0].split()[1:] if t[0] in 'XYZEIJ')
            nx, ny = p.get('X', x), p.get('Y', y)
            if z == zt and role in ('External perimeter', 'Perimeter') and p.get('E', 0) > 0 and cmd != 'G0':
                if cur is None or cur[1][-1] != (x, y): cur = (role, [(x, y)]); out.append(cur)
                cur[1].extend(arc_points(cmd, x, y, nx, ny, p.get('I', 0.), p.get('J', 0.)) if cmd in ('G2', 'G3') else [(nx, ny)])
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
