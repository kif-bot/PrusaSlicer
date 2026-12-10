#!/usr/bin/env python3
"""Compare two G-code files layer by layer: per layer and role, the multiset of undirected XY extrusion
segments (rounded to 0.01 mm) and their total length. Prints the layers whose segment sets differ.
usage: difflayers.py a.gcode b.gcode"""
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
A, B = parse(sys.argv[1]), parse(sys.argv[2])
print(f'layers {len(A)} vs {len(B)}')
nd = 0
for i, (la, lb) in enumerate(zip(A, B)):
    if la['z'] != lb['z']: print(f'layer {i}: z {la["z"]} vs {lb["z"]}'); nd += 1; continue
    diffs = []
    for role in sorted(set(la['roles']) | set(lb['roles'])):
        ca, cb = la['roles'].get(role, collections.Counter()), lb['roles'].get(role, collections.Counter())
        if ca != cb:
            L = lambda c: sum(n * math.dist(*s) for s, n in c.items())
            diffs.append(f'{role} {L(ca):.1f}->{L(cb):.1f}mm (-{sum((ca-cb).values())}/+{sum((cb-ca).values())} segs)')
    if diffs:
        nd += 1
        if nd <= 40: print(f'layer {i} z {la["z"]}: ' + '; '.join(diffs))
print(f'{nd} differing layers')
