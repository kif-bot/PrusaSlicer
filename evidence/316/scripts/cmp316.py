#!/usr/bin/env python3
"""#316 corpus check: compares a master and a head G-code of the same model.
Per role: total extruded length and E (arcs counted along the arc), relative difference.
Per layer: how many loop starts of each perimeter role moved, and how far (median / max).
usage: cmp316.py master.gcode head.gcode"""
import math, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gcode
from an315 import loop_starts

def totals(moves):
    t = {}
    for m in moves:
        if gcode.is_extrusion(m):
            a = t.setdefault(m.role, [0.0, 0.0])
            a[0] += m.length
            a[1] += m.e
    return t

def moved(a, b):
    """Loop starts per layer: count of starts in b not within 0.01 mm of a start in a, and their distances."""
    n = tot = 0
    ds = []
    for z in sorted(set(a) | set(b)):
        sa, sb = a.get(z, []), b.get(z, [])
        for (x, y, _) in sb:
            tot += 1
            d = min((math.hypot(x - u, y - v) for (u, v, _) in sa), default=1e9)
            if d > 0.01:
                n += 1
                ds.append(d)
    ds.sort()
    return n, tot, (ds[len(ds) // 2] if ds else 0.0), (ds[-1] if ds else 0.0)

ma, he = gcode.parse(sys.argv[1]), gcode.parse(sys.argv[2])
ta, tb = totals(ma), totals(he)
worst = max((abs(tb.get(r, [0, 0])[k] - ta.get(r, [0, 0])[k]) / max(ta.get(r, [1e-9, 1e-9])[k], 1e-9)
             for r in set(ta) | set(tb) for k in (0, 1)), default=0.0)
out = ["%s:" % os.path.basename(sys.argv[2]), "max rel diff of length/E per role %.4f%%" % (100 * worst)]
for role in ("External perimeter", "Perimeter"):
    n, tot, med, mx = moved(loop_starts(ma, role), loop_starts(he, role))
    out.append("%s starts moved %d/%d (median %.2f, max %.2f mm)" % (role.split()[0].lower(), n, tot, med, mx))
print(", ".join(out))
