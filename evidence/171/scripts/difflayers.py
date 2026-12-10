#!/usr/bin/env python3
"""Compare two G-code files layer by layer: per layer and role, the multiset of undirected XY extrusion
segments (rounded to 0.01 mm) and their total length. G2/G3 arcs are kept as arcs (end points and
center) with their arc length. Prints the layers whose segment sets differ, and the total length per role.
usage: difflayers.py a.gcode b.gcode"""
import sys, re, math, collections
def arc_len(cmd, x, y, nx, ny, i, j):
    cx, cy = x + i, y + j; r = math.hypot(i, j)
    a0 = math.atan2(y - cy, x - cx); a1 = math.atan2(ny - cy, nx - cx)
    sweep = (a0 - a1) % (2 * math.pi) if cmd == 'G2' else (a1 - a0) % (2 * math.pi)
    return r * (sweep if sweep > 1e-9 else 2 * math.pi)
LEN = {}
def parse(p):
    layers = []; cur = None; role = '?'; x = y = None
    for line in open(p, errors='replace'):
        if line.startswith(';Z:'):
            cur = {'z': line[3:].strip(), 'roles': collections.defaultdict(collections.Counter)}; layers.append(cur); continue
        if line.startswith(';TYPE:'): role = line[6:].strip(); continue
        code = line.split(';')[0].strip()
        if not code or cur is None: continue
        if code.startswith(('G0 ', 'G1 ', 'G2 ', 'G3 ')):
            m = dict((k, float(v)) for k, v in re.findall(r'([XYEIJ])([-\d.]+)', code))
            nx, ny = m.get('X', x), m.get('Y', y)
            if 'E' in m and m['E'] > 0 and x is not None and nx is not None:
                a, b = (round(x, 2), round(y, 2)), (round(nx, 2), round(ny, 2))
                if code.startswith(('G2 ', 'G3 ')):
                    key = (min(a, b), max(a, b), (round(x + m.get('I', 0.), 2), round(y + m.get('J', 0.), 2)))
                    LEN[key] = arc_len(code[:2], x, y, nx, ny, m.get('I', 0.), m.get('J', 0.))
                else:
                    key = (min(a, b), max(a, b))
                cur['roles'][role][key] += 1
            x, y = nx, ny
    return layers
A, B = parse(sys.argv[1]), parse(sys.argv[2])
seglen = lambda s: LEN[s] if len(s) == 3 else math.dist(s[0], s[1])
L = lambda c: sum(n * seglen(s) for s, n in c.items())
print(f'layers {len(A)} vs {len(B)}')
nd = 0
for i, (la, lb) in enumerate(zip(A, B)):
    if la['z'] != lb['z']: print(f'layer {i}: z {la["z"]} vs {lb["z"]}'); nd += 1; continue
    diffs = []
    for role in sorted(set(la['roles']) | set(lb['roles'])):
        ca, cb = la['roles'].get(role, collections.Counter()), lb['roles'].get(role, collections.Counter())
        if ca != cb:
                        diffs.append(f'{role} {L(ca):.1f}->{L(cb):.1f}mm (-{sum((ca-cb).values())}/+{sum((cb-ca).values())} segs)')
    if diffs:
        nd += 1
        if nd <= 40: print(f'layer {i} z {la["z"]}: ' + '; '.join(diffs))
print(f'{nd} differing layers')
tot = collections.defaultdict(lambda: [0., 0.])
for la in A:
    for role, c in la['roles'].items(): tot[role][0] += L(c)
for lb in B:
    for role, c in lb['roles'].items(): tot[role][1] += L(c)
for role, (ta, tb) in sorted(tot.items()): print(f'total {role}: {ta / 1000:.3f} m -> {tb / 1000:.3f} m')
