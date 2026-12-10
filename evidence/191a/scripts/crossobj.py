#!/usr/bin/env python3
"""Support extrusions of one object inside another object's outer perimeters, per layer.
Uses the '; printing object NAME' markers and External perimeter loops of each object.
usage: crossobj.py file.gcode"""
import sys, re, math
from shapely.geometry import Polygon, LineString
from shapely.ops import unary_union
def layers(p):
    L = None; obj = None; role = None; x = y = None; loop = []
    for line in open(p, errors='replace'):
        if line.startswith(';Z:'):
            L = {'z': float(line[3:]), 'peri': {}, 'sup': {}}; yield_layers.append(L); continue
        if line.startswith('; printing object '): obj = line[18:].strip(); continue
        if line.startswith('; stop printing object'): obj = None; continue
        if line.startswith(';TYPE:'): role = line[6:].strip(); continue
        c = line.split(';')[0].strip()
        if not c.startswith(('G1', 'G2 ', 'G3 ')) or L is None: continue
        m = dict((k, float(v)) for k, v in re.findall(r'([XYEIJ])([-\d.]+)', c))
        nx, ny = m.get('X', x), m.get('Y', y)
        if m.get('E', 0) > 0 and x is not None and obj:
            pts = [(x, y)]
            if c.startswith(('G2', 'G3')):
                # Arc (I/J centre form) as chords of at most 0.2 mm.
                cx, cy = x + m.get('I', 0.), y + m.get('J', 0.); r = math.hypot(x - cx, y - cy)
                a0 = math.atan2(y - cy, x - cx); a1 = math.atan2(ny - cy, nx - cx); cw = c.startswith('G2')
                d = (a0 - a1) if cw else (a1 - a0)
                while d <= 1e-9: d += 2 * math.pi
                n = max(1, int(math.ceil(r * d / 0.2)))
                pts += [(cx + r * math.cos(a0 - d * k / n if cw else a0 + d * k / n), cy + r * math.sin(a0 - d * k / n if cw else a0 + d * k / n)) for k in range(1, n)]
            pts.append((nx, ny))
            for seg in zip(pts, pts[1:]):
                if role == 'External perimeter': L['peri'].setdefault(obj, []).append(seg)
                elif role and role.startswith('Support'): L['sup'].setdefault(obj, []).append(seg)
        x, y = nx, ny
yield_layers = []
for _ in layers(sys.argv[1]) or []: pass
def chains(segs):
    polys = []; cur = []
    for a, b in segs:
        if cur and a != cur[-1]:
            if len(cur) > 3: polys.append(cur)
            cur = []
        if not cur: cur = [a]
        cur.append(b)
    if len(cur) > 3: polys.append(cur)
    out = []
    for c in polys:
        try:
            pg = Polygon(c).buffer(0)
            if pg.area > 1: out.append(pg)
        except Exception: pass
    return unary_union(out) if out else None
total = 0.
for L in yield_layers:
    outl = {o: chains(s) for o, s in L['peri'].items()}
    for o, segs in L['sup'].items():
        for other, pg in outl.items():
            if other == o or pg is None: continue
            inside = sum(LineString(s).intersection(pg).length for s in segs if s[0] != s[1])
            if inside > 0.5:
                total += inside
                print(f"z {L['z']:.2f}: support of {o} inside {other}: {inside:.1f} mm")
print(f"total {total:.1f} mm")
