#!/usr/bin/env python3
"""Hash the extrusions of the given roles in G-code files, order-independent per layer: the multiset of
(undirected XY segment, relative E amount) of each layer, in layer order. usage: rolehash.py ROLE[,ROLE] file.gcode..."""
import sys, re, hashlib
roles = set(sys.argv[1].split(','))
for p in sys.argv[2:]:
    layers = []; cur = None; x = y = None; role = None
    for line in open(p, errors='replace'):
        if line.startswith(';Z:'): cur = []; layers.append(cur); continue
        if line.startswith(';TYPE:'): role = line[6:].strip(); continue
        code = line.split(';')[0].strip()
        if cur is None or not code.startswith('G1 '): continue
        m = dict((k, float(v)) for k, v in re.findall(r'([XYE])([-\d.]+)', code))
        nx, ny = m.get('X', x), m.get('Y', y)
        if role in roles and 'E' in m and m['E'] > 0 and x is not None and (nx, ny) != (x, y):
            a, b = (x, y), (nx, ny); cur.append((min(a, b), max(a, b), m['E']))
        x, y = nx, ny
    h = hashlib.sha1(repr([sorted(l) for l in layers]).encode()).hexdigest()[:12]
    print(f'{p.split("/")[-1]:32s} layers {len(layers):4d}  {sys.argv[1]} {h}')
