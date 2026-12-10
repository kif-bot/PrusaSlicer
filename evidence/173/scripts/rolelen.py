#!/usr/bin/env python3
"""Extrusion length and move count per layer (z) and role of a G-code file. G2/G3 arcs count with their arc length.
usage: rolelen.py master.gcode fix.gcode [role]: print the layers where the role differs most"""
import sys, math, collections
def arc_len(cmd, x, y, nx, ny, i, j):
    """Length of a G2 (clockwise) or G3 (counterclockwise) arc from (x, y) to (nx, ny) around (x + i, y + j)."""
    cx, cy = x + i, y + j; r = math.hypot(i, j)
    a0 = math.atan2(y - cy, x - cx); a1 = math.atan2(ny - cy, nx - cx)
    sweep = (a0 - a1) % (2 * math.pi) if cmd == 'G2' else (a1 - a0) % (2 * math.pi)
    if sweep < 1e-9: sweep = 2 * math.pi
    return r * sweep
def load(fn):
    out = collections.defaultdict(lambda: [0., 0]); z = 0.; x = y = 0.; e_rel = True; role = ''
    for l in open(fn):
        if l.startswith(';Z:'): z = round(float(l[3:]), 3); continue
        if l.startswith(';TYPE:'): role = l[6:].strip(); continue
        cmd = l[:3].strip()
        if cmd in ('G0', 'G1', 'G2', 'G3'):
            p = dict((t[0], float(t[1:])) for t in l.split(';')[0].split()[1:] if t[0] in 'XYZEIJ')
            nx, ny = p.get('X', x), p.get('Y', y)
            if p.get('E', 0) > 0 and cmd != 'G0':
                d = arc_len(cmd, x, y, nx, ny, p.get('I', 0.), p.get('J', 0.)) if cmd in ('G2', 'G3') else math.hypot(nx - x, ny - y)
                out[(z, role)][0] += d; out[(z, role)][1] += 1
            x, y = nx, ny
    return out
a, b = load(sys.argv[1]), load(sys.argv[2]); role = sys.argv[3] if len(sys.argv) > 3 else 'Perimeter'
tot = collections.defaultdict(lambda: [0., 0., 0, 0])
for k in set(a) | set(b):
    t = tot[k[1]]; t[0] += a[k][0]; t[1] += b[k][0]; t[2] += a[k][1]; t[3] += b[k][1]
for r, t in sorted(tot.items()): print(f'{r:28s} length {t[0]:10.0f} -> {t[1]:10.0f} mm   moves {t[2]:8d} -> {t[3]:8d}')
d = sorted(((b[k][1] - a[k][1], k[0]) for k in set(a) | set(b) if k[1] == role), key=lambda v: -abs(v[0]))[:8]
print(role, 'layers with most change in moves:', d)
