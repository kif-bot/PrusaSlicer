#!/usr/bin/env python3
"""Per layer and role, the extruded length by line direction (degrees mod 180, rounded to 5).
usage: angles.py file.gcode role [role...]"""
import sys, re, math, collections
p, roles = sys.argv[1], set(sys.argv[2:])
z = None; role = None; x = y = None; out = collections.OrderedDict()
for line in open(p, errors='replace'):
    if line.startswith(';Z:'): z = float(line[3:]); continue
    if line.startswith(';TYPE:'): role = line[6:].strip(); continue
    c = line.split(';')[0].strip()
    if c.startswith(('G1 ', 'G0 ')):
        m = dict((k, float(w)) for k, w in re.findall(r'([XYE])([-\d.]+)', c)); nx, ny = m.get('X', x), m.get('Y', y)
        if 'E' in m and m['E'] > 0 and x is not None and role in roles:
            l = math.hypot(nx-x, ny-y)
            if l > 1: out.setdefault((z, role), collections.Counter())[int(round(math.degrees(math.atan2(ny-y, nx-x)) % 180 / 5) * 5) % 180] += l
        x, y = nx, ny
for (zz, r), c in out.items():
    print(f'{zz:7.3f} {r:18s} ' + '  '.join(f'{a}deg:{v:.0f}' for a, v in c.most_common(3)))
