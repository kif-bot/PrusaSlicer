#!/usr/bin/env python3
"""Compare single layers of two G-code files (comments and M73/M117 dropped).
For each requested layer: whether the G-code is identical, and whether the extrusions are the same
multiset of (undirected XY segment, E amount), that is, the same extrusions in another order.
Requires relative extrusion (M83). usage: layercmp.py a.gcode b.gcode layer..."""
import sys, re
def parse(p):
    layers = []; cur = None; x = y = None
    for line in open(p, errors='replace'):
        if line.startswith(';Z:'):
            cur = {'code': [], 'ext': []}; layers.append(cur); continue
        code = line.split(';')[0].strip()
        if not code or cur is None or code.startswith(('M73', 'M117')): continue
        cur['code'].append(code)
        if code.startswith('G1 '):
            m = dict((k, float(v)) for k, v in re.findall(r'([XYE])([-\d.]+)', code))
            nx, ny = m.get('X', x), m.get('Y', y)
            if 'E' in m and m['E'] > 0 and x is not None and nx is not None and (nx, ny) != (x, y):
                a, b = (x, y), (nx, ny)
                cur['ext'].append((min(a, b), max(a, b), m['E']))
            x, y = nx, ny
    return layers
A, B = parse(sys.argv[1]), parse(sys.argv[2])
for i in map(int, sys.argv[3:]):
    la, lb = A[i], B[i]
    print(f'layer {i}: G-code {"identical" if la["code"] == lb["code"] else "differs"}, '
          f'extrusions {len(la["ext"])}/{len(lb["ext"])} '
          f'{("the same" if la["code"] == lb["code"] else "the same, in another order") if sorted(la["ext"]) == sorted(lb["ext"]) else "differ"}')
