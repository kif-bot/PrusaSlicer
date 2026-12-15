#!/usr/bin/env python3
"""Compare two G-code files layer by layer: the extruding segments as an undirected multiset (rounded to 0.01 mm),
the extruded length, the travel length and the reversed runs. Usage: python3 -B segdiff.py <base.gcode> <head.gcode>"""
import math
import re
import sys
from collections import Counter

MOVE = re.compile(r'^G1 ([^;]*)')


def layers(path):
    out = {}
    x = y = z = 0.0
    cur = None
    with open(path) as f:
        for line in f:
            if line.startswith(';LAYER_CHANGE'):
                cur = None
            elif line.startswith(';Z:'):
                cur = round(float(line[3:]), 3)
                out.setdefault(cur, {'segs': Counter(), 'dsegs': Counter(), 'e': 0.0, 'travel': 0.0})
            m = MOVE.match(line)
            if not m:
                continue
            words = dict((w[0], float(w[1:])) for w in m.group(1).split() if w[0] in 'XYZE')
            nx, ny = words.get('X', x), words.get('Y', y)
            if 'Z' in words:
                z = words['Z']
            if cur is not None and (nx, ny) != (x, y):
                L = out[cur]
                if words.get('E', 0) > 0:
                    a, b = (round(x, 2), round(y, 2)), (round(nx, 2), round(ny, 2))
                    L['segs'][tuple(sorted((a, b)))] += 1
                    L['dsegs'][(a, b)] += 1
                    L['e'] += words['E']
                else:
                    L['travel'] += math.hypot(nx - x, ny - y)
            x, y = nx, ny
    return out


base, head = layers(sys.argv[1]), layers(sys.argv[2])
geo = rev = 0
de = dt = 0.0
for z in sorted(set(base) | set(head)):
    b, h = base.get(z), head.get(z)
    if b is None or h is None:
        print(f'z {z}: layer only in one file'); geo += 1; continue
    if b['segs'] != h['segs']:
        geo += 1
        extra = (h['segs'] - b['segs']) + (b['segs'] - h['segs'])
        print(f'z {z}: undirected segments differ ({sum(extra.values())} segments)')
    elif b['dsegs'] != h['dsegs']:
        rev += 1
    de += h['e'] - b['e']
    dt += h['travel'] - b['travel']
print(f'layers with different geometry: {geo}; layers with the same segments, some reversed: {rev}; '
      f'extrusion head - base: {de:+.5f} mm; travel head - base: {dt:+.2f} mm')
