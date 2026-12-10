#!/usr/bin/env python3
"""Dominant direction (degrees, 0-179) per layer and role of the straight extrusions in a G-code file,
weighted by length. G2/G3 arcs are skipped (they carry no single direction).
usage: dirs.py file.gcode role [role...]"""
import sys, re, math, collections
path, roles = sys.argv[1], sys.argv[2:]
z = None; role = None; x = y = None
hist = collections.defaultdict(lambda: collections.defaultdict(float))
for line in open(path, errors='replace'):
    if line.startswith(';Z:'): z = line[3:].strip(); continue
    if line.startswith(';TYPE:'): role = line[6:].strip(); continue
    code = line.split(';')[0].strip()
    if not code.startswith(('G0 ', 'G1 ', 'G2 ', 'G3 ')): continue
    m = dict((k, float(v)) for k, v in re.findall(r'([XYE])([-\d.]+)', code))
    nx, ny = m.get('X', x), m.get('Y', y)
    if code.startswith('G1 ') and m.get('E', 0) > 0 and role in roles and x is not None and nx is not None:
        d = math.hypot(nx - x, ny - y)
        if d > 0: hist[(z, role)][int(round(math.degrees(math.atan2(ny - y, nx - x)))) % 180] += d
    x, y = nx, ny
for (z, r), h in sorted(hist.items(), key=lambda kv: (float(kv[0][0]), kv[0][1])):
    print(f"{z}\t{r}\t{max(h, key=h.get)}")
