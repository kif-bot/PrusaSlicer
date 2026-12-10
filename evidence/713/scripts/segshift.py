#!/usr/bin/env python3
"""For two G-code files, per layer and role: match each extrusion segment found only in A to the
nearest segment found only in B (distance = the larger of the two endpoint distances) and report the
largest such shift over the file.
usage: segshift.py a.gcode b.gcode"""
import sys, re, math, collections
def parse(p):
    layers = []; cur = None; role = '?'; x = y = None
    for line in open(p, errors='replace'):
        if line.startswith(';Z:'):
            cur = {'z': line[3:].strip(), 'roles': collections.defaultdict(collections.Counter)}; layers.append(cur); continue
        if line.startswith(';TYPE:'): role = line[6:].strip(); continue
        code = line.split(';')[0].strip()
        if not code or cur is None: continue
        if code.startswith('G1 ') or code.startswith('G0 '):
            m = dict((k, float(v)) for k, v in re.findall(r'([XYE])([-\d.]+)', code))
            nx, ny = m.get('X', x), m.get('Y', y)
            if 'E' in m and m['E'] > 0 and x is not None and nx is not None:
                a, b = (round(x, 2), round(y, 2)), (round(nx, 2), round(ny, 2))
                cur['roles'][role][(min(a, b), max(a, b))] += 1
            x, y = nx, ny
    return layers

A, B = parse(sys.argv[1]), parse(sys.argv[2])
worst = 0.; nseg = 0
for la, lb in zip(A, B):
    for role in set(la['roles']) | set(lb['roles']):
        ca, cb = la['roles'].get(role, collections.Counter()), lb['roles'].get(role, collections.Counter())
        oa, ob = list((ca - cb).elements()), list((cb - ca).elements())
        for s in oa:
            nseg += 1
            if not ob: worst = float('inf'); continue
            d = min(max(math.dist(s[0], t[0]), math.dist(s[1], t[1])) for t in ob)
            if d > worst: worst = d; where = (la['z'], role, s)
print(f'{nseg} segments differ; largest endpoint shift {worst:.3f} mm' + (f' at z {where[0]} {where[1]}' if nseg else ''))
