#!/usr/bin/env python3
"""Compare the area covered by the extrusions of two G-code files, ignoring how the paths are split,
ordered or directed: per layer and role, sample every extrusion segment every 0.05 mm, snap the
samples to a 0.05 mm grid, and compare the sets of grid cells (dilated by one cell, so that a shift
below 0.1 mm does not count). Prints the layers with cells covered in one file only.
usage: coverage.py a.gcode b.gcode"""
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

G = 0.05
def cells(counter):
    out = set()
    for (a, b) in counter:
        n = max(1, int(math.dist(a, b) / G))
        for i in range(n + 1):
            t = i / n
            out.add((round((a[0] + t * (b[0] - a[0])) / G), round((a[1] + t * (b[1] - a[1])) / G)))
    return out
def dilate(s):
    return {(x + dx, y + dy) for (x, y) in s for dx in (-1, 0, 1) for dy in (-1, 0, 1)}
A, B = parse(sys.argv[1]), parse(sys.argv[2])
nl = 0
for la, lb in zip(A, B):
    out = []
    for role in sorted(set(la['roles']) | set(lb['roles'])):
        ca, cb = la['roles'].get(role, collections.Counter()), lb['roles'].get(role, collections.Counter())
        if ca == cb: continue
        sa, sb = cells(ca), cells(cb)
        only_a, only_b = len(sa - dilate(sb)), len(sb - dilate(sa))
        if only_a or only_b:
            out.append(f'{role} {only_a * G:.2f}/{only_b * G:.2f} mm')
    if out:
        nl += 1
        if nl <= 30: print(f'layer z {la["z"]}: path length covered by one file only (A/B): ' + '; '.join(out))
print(f'{nl} layers with differently covered area')
