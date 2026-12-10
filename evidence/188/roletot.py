# Total extrusion length per support role and the number of layers with that role: roletot.py file...
# G2/G3 arcs are included (gmoves.py).
import sys, math, collections, gmoves
for f in sys.argv[1:]:
    acc = collections.defaultdict(float); zs = collections.defaultdict(set)
    for z, role, x0, y0, x1, y1, ext in gmoves.moves(f):
        if ext and role and 'Support' in role:
            acc[role] += math.hypot(x1 - x0, y1 - y0); zs[role].add(z)
    print(f, {k: (round(v), len(zs[k])) for k, v in sorted(acc.items())})
