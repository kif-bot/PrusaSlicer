#!/usr/bin/env python3
"""Support extrusion length per layer, role and tool. usage: roletool.py before.gcode after.gcode: layers that differ"""
import sys, re, math
from collections import defaultdict
def parse(p):
    L = defaultdict(lambda: defaultdict(float)); z = None; x = y = None; role = None; tool = 0
    for line in open(p, errors='replace'):
        if line.startswith(';Z:'): z = float(line[3:]); continue
        if line.startswith(';TYPE:'): role = line[6:].strip(); continue
        c = line.split(';')[0].strip()
        mt = re.match(r'T(\d+)\b', c)
        if mt: tool = int(mt.group(1)); continue
        if not c.startswith('G1 '): continue
        m = dict((k, float(v)) for k, v in re.findall(r'([XYE])([-\d.]+)', c))
        nx, ny = m.get('X', x), m.get('Y', y)
        if 'E' in m and m['E'] > 0 and x is not None and z is not None and role and role.startswith('Support'):
            L[z][(role.replace('Support material', 'S').strip() or 'S', tool)] += math.hypot(nx - x, ny - y)
        x, y = nx, ny
    return L
a, b = parse(sys.argv[1]), parse(sys.argv[2])
tot = defaultdict(float)
for z in sorted(set(a) | set(b)):
    ka = {k: round(v) for k, v in a.get(z, {}).items()}; kb = {k: round(v) for k, v in b.get(z, {}).items()}
    if ka != kb: print(f'z {z}: before {dict(sorted(ka.items()))}  after {dict(sorted(kb.items()))}')
for name, d in (('before', a), ('after', b)):
    t = defaultdict(float)
    for z in d:
        for k, v in d[z].items(): t[k] += v
    print(name, {k: round(v) for k, v in sorted(t.items())})
