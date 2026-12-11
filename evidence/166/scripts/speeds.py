#!/usr/bin/env python3
"""Per role: extruded length (G2/G3 aware) and the part of it printed at given speeds.
usage: speeds.py a.gcode b.gcode mm_per_s... -> table rows: role, length a/b, length at each speed a/b"""
import sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from compare import per_layer
from collections import defaultdict
def roles(path):
    out = defaultdict(lambda: [0.0, defaultdict(float)])
    for (layer, role), r in per_layer(path).items():
        out[role][0] += r['length']
        for f, l in r['speeds'].items(): out[role][1][round(f / 60, 3)] += l
    return out
A, B = roles(sys.argv[1]), roles(sys.argv[2]); speeds = [float(s) for s in sys.argv[3:]]
print('| role | length base | length head | ' + ' | '.join('at %g mm/s base / head' % s for s in speeds) + ' |')
print('|---' * (3 + len(speeds)) + '|')
for role in sorted(set(A) | set(B)):
    a, b = A.get(role, [0, {}]), B.get(role, [0, {}])
    cells = ['%.0f / %.0f' % (a[1].get(s, 0), b[1].get(s, 0)) for s in speeds]
    print('| %s | %.0f | %.0f | %s |' % (role, a[0], b[0], ' | '.join(cells)))
