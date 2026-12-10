#!/usr/bin/env python3
"""Per layer, the extruded XY length (mm) of each role, optionally of one object and a z range.
usage: layertab.py file.gcode [zmin zmax] [--obj substring]"""
import sys, re, collections
args = [a for a in sys.argv[1:]]; obj_f = ''
if '--obj' in args: i = args.index('--obj'); obj_f = args[i+1]; del args[i:i+2]
p = args[0]; zmin, zmax = (float(args[1]), float(args[2])) if len(args) > 2 else (-1, 1e9)
z = None; role = None; x = y = None; obj = ''; L = collections.OrderedDict(); roles = []
for line in open(p, errors='replace'):
    if line.startswith(';Z:'): z = float(line[3:]); L.setdefault(z, collections.Counter()); continue
    if line.startswith(';TYPE:'): role = line[6:].strip(); continue
    if line.startswith('; printing object '): obj = line[18:].strip(); continue
    if line.startswith('; stop printing object'): obj = ''; continue
    c = line.split(';')[0].strip()
    if c.startswith(('G1 ', 'G0 ')):
        m = dict((k, float(w)) for k, w in re.findall(r'([XYE])([-\d.]+)', c)); nx, ny = m.get('X', x), m.get('Y', y)
        if 'E' in m and m['E'] > 0 and x is not None and z is not None and (not obj_f or obj_f in obj):
            L[z][role] += ((nx-x)**2 + (ny-y)**2) ** .5
            if role not in roles: roles.append(role)
        x, y = nx, ny
roles = [r for r in roles if r not in ('Skirt/Brim', 'Custom', 'Wipe tower')]
print('z       ' + ' '.join(f'{r[:10]:>10s}' for r in roles))
for zz, c in L.items():
    if zmin <= zz <= zmax: print(f'{zz:7.3f} ' + ' '.join(f'{c[r]:10.0f}' for r in roles))
