#!/usr/bin/env python3
"""Per layer and ;TYPE: role, compare the multiset of extrusion moves (G1/G2/G3 with E, X/Y/E/I/J words only).
Equal multisets mean the same extrusions in another order. usage: linesets.py a.gcode b.gcode"""
import sys, re
from collections import Counter, defaultdict
W = re.compile(r'([XYEIJ])(-?[0-9.]+)')
def sets(p):
    out = defaultdict(Counter); role = 'none'; layer = 0
    for line in open(p, errors='replace'):
        if line.startswith(';TYPE:'): role = line[6:].strip(); continue
        if line.startswith(';LAYER_CHANGE'): layer += 1; continue
        s = line.split(';')[0].split()
        if not s or s[0] not in ('G1', 'G2', 'G3') or 'E' not in ''.join(w[0] for w in s[1:]): continue
        out[(layer, role)][(s[0],) + tuple(W.findall(' '.join(s[1:])))] += 1
    return out
A, B = sets(sys.argv[1]), sets(sys.argv[2])
bad = [k for k in set(A) | set(B) if A.get(k) != B.get(k)]
print(('SAME' if not bad else 'DIFFERENT'), 'extrusion move multisets per layer and role:', len(set(A) | set(B)), 'keys,', len(bad), 'differ', sorted(bad)[:5])
