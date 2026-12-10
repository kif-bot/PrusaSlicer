#!/usr/bin/env python3
"""Layers that differ between two G-code files (comments and M73/M117 dropped), and for each one whether only
the order differs or the extrusions themselves (per role: multiset of undirected XY segments with E).
usage: difflayers.py a.gcode b.gcode"""
import sys, re, hashlib
from collections import Counter, defaultdict
def parse(p):
    out = []; x = y = None; role = None
    for line in open(p, errors='replace'):
        if line.startswith(';Z:'): out.append({'z': line[3:].strip(), 'code': hashlib.sha1(), 'ext': defaultdict(Counter)}); continue
        if line.startswith(';TYPE:'): role = line[6:].strip(); continue
        c = line.split(';')[0].strip()
        if not c or not out or c.startswith(('M73', 'M117')): continue
        L = out[-1]; L['code'].update(c.encode() + b'\n')
        if c.startswith('G1 '):
            m = dict((k, float(v)) for k, v in re.findall(r'([XYE])([-\d.]+)', c))
            nx, ny = m.get('X', x), m.get('Y', y)
            if m.get('E', 0) > 0 and x is not None:
                L['ext'][role][(min((x, y), (nx, ny)), max((x, y), (nx, ny)), m['E'])] += 1
            x, y = nx, ny
    return out
a, b = parse(sys.argv[1]), parse(sys.argv[2])
if len(a) != len(b): print(f'layer count {len(a)} vs {len(b)}')
for i, (la, lb) in enumerate(zip(a, b)):
    if la['code'].digest() == lb['code'].digest(): continue
    roles = sorted(r for r in set(la['ext']) | set(lb['ext']) if la['ext'][r] != lb['ext'][r])
    print(f"layer {i} z {la['z']}: " + ('order only' if not roles else 'differs in ' + ', '.join(map(str, roles))))
