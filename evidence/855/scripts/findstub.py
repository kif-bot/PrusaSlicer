#!/usr/bin/env python3
"""Print the line numbers of perimeter extrusion runs shorter than 0.5 mm (see stubs.py)."""
import math, re, sys
def val(code, k):
    m = re.search(r'(?:^|\s)' + k + r'(-?[\d.]+)', code)
    return float(m.group(1)) if m else None
x = y = 0.0; role = ''; start = None; ln = 0.0; rrole = ''
def end(i):
    global start
    if start is not None and 'erimeter' in rrole and ln < 0.5:
        print('stub lines %d-%d length %.3f role %s' % (start, i - 1, ln, rrole))
    start = None
for i, l in enumerate(open(sys.argv[1]), 1):
    if l.startswith(';TYPE:'):
        end(i); role = l[6:].strip(); continue
    code = l.split(';')[0]
    if not code.startswith(('G1', 'G2', 'G3')):
        continue
    nx, ny, e = val(code, 'X'), val(code, 'Y'), val(code, 'E')
    xy = nx is not None or ny is not None
    tx = x if nx is None else nx; ty = y if ny is None else ny
    if xy and e is not None and e >= 0:
        if start is None:
            start = i; ln = 0.0; rrole = role
        ln += math.hypot(tx - x, ty - y)
    elif (e is not None and e < 0) or (xy and e is None):
        end(i)
    x, y = tx, ty
end(i + 1)
