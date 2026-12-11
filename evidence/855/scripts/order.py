#!/usr/bin/env python3
"""Compare the seams and the order of the extrusions per layer between two G-code files.

A run is a sequence of extrusion moves without a travel or a retract in between. Runs of a perimeter
role shorter than 0.5 mm (the separate seam gap stub of master) are left out. Per layer the script
compares:
  roles: the sequence of the roles of the runs (the print order of the roles);
  perimeter starts: the start points of the perimeter runs (the seams, or the scarf starts), in print order;
  other starts: the start points of the other runs (infill, ...).
usage: order.py A.gcode B.gcode  -> one line: layers, and the layers that differ in each item,
with the first differing layer of each."""
import math, re, sys

def val(code, k):
    m = re.search(r'(?:^|\s)' + k + r'(-?[\d.]+)', code)
    return float(m.group(1)) if m else None

def layers(path):
    out = {}
    x = y = 0.0; z = None; role = ''; run = None
    def end():
        nonlocal run
        if run is not None and not ('erimeter' in run[0] and run[2] < 0.5):
            out.setdefault(z, []).append((run[0], run[1]))
        run = None
    for l in open(path):
        if l.startswith(';Z:'):
            end(); z = l[3:].strip(); continue
        if l.startswith(';TYPE:'):
            role = l[6:].strip()
            if run is not None:
                end()
                run = [role, (round(x, 3), round(y, 3)), 0.0]
            continue
        code = l.split(';')[0]
        if not code.startswith(('G1', 'G2', 'G3')):
            continue
        nx, ny, e = val(code, 'X'), val(code, 'Y'), val(code, 'E')
        xy = nx is not None or ny is not None
        tx = x if nx is None else nx; ty = y if ny is None else ny
        if xy and e is not None and e >= 0:
            if run is None:
                run = [role, (round(x, 3), round(y, 3)), 0.0]
            run[2] += math.hypot(tx - x, ty - y)
        elif (e is not None and e < 0) or (xy and e is None):
            end()
        x, y = tx, ty
    end()
    return out

a = layers(sys.argv[1]); b = layers(sys.argv[2])
diff = {'roles': [], 'perimeter_starts': [], 'other_starts': []}
for k in sorted(set(a) | set(b), key=lambda v: float(v) if v else -1):
    ra, rb = a.get(k, []), b.get(k, [])
    if [r for r, _ in ra] != [r for r, _ in rb]:
        diff["roles"].append(k)
    if [p for r, p in ra if 'erimeter' in r] != [p for r, p in rb if 'erimeter' in r]:
        diff['perimeter_starts'].append(k)
    if [p for r, p in ra if 'erimeter' not in r] != [p for r, p in rb if 'erimeter' not in r]:
        diff['other_starts'].append(k)
print(sys.argv[1].split('/')[-1], 'layers=%d' % len(set(a) | set(b)),
      ' '.join('%s=%d%s' % (n, len(v), (' (first z %s)' % v[0]) if v else '') for n, v in diff.items()))
