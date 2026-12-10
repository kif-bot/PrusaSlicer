#!/usr/bin/env python3
"""Hash G-code outputs for run-to-run comparison, ignoring comments and M73/M117.
Per file: the whole-file hash, the hash without the first two layers, and an order-independent
hash of the extrusion segments (equal when only the order or direction of extrusions differs).
usage: runhash.py file.gcode..."""
import sys, re, hashlib, math
def parse(p):
    layers = []; cur = None; x = y = None
    for line in open(p, errors='replace'):
        if line.startswith(';Z:'):
            cur = {'code': hashlib.sha1(), 'segs': []}; layers.append(cur); continue
        code = line.split(';')[0].strip()
        if not code or cur is None or code.startswith(('M73', 'M117')): continue
        cur['code'].update(code.encode() + b'\n')
        if code.startswith('G1 '):
            m = dict((k, float(v)) for k, v in re.findall(r'([XYE])([-\d.]+)', code))
            nx, ny = m.get('X', x), m.get('Y', y)
            if 'E' in m and m['E'] > 0 and x is not None and nx is not None:
                a, b = (round(x, 2), round(y, 2)), (round(nx, 2), round(ny, 2))
                cur['segs'].append((min(a, b), max(a, b)))
            x, y = nx, ny
    return layers
def h(parts): s = hashlib.sha1(); [s.update(p) for p in parts]; return s.hexdigest()[:12]
for p in sys.argv[1:]:
    L = parse(p)
    full = h(l['code'].digest() for l in L)
    upper = h(l['code'].digest() for l in L[2:])
    unordered = h(repr(sorted(l['segs'])).encode() for l in L)
    print(f'{p.split("/")[-1]:32s} layers {len(L):4d}  full {full}  from-layer-2 {upper}  unordered {unordered}')
