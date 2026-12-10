# Sum extrusion length per support role and Z for 3 < z < 5 (block top region) of the roof_on_block model.
# G2/G3 arcs are included (gmoves.py).
import sys, math, collections, gmoves
for f in sys.argv[1:]:
    acc = collections.defaultdict(float)
    for z, role, x0, y0, x1, y1, ext in gmoves.moves(f):
        if ext and role and 'Support' in role and z is not None and 3.0 < z < 5.0:
            acc[(role, round(z, 2))] += math.hypot(x1 - x0, y1 - y0)
    print(f, {k: round(v) for k, v in sorted(acc.items(), key=lambda t: (t[0][1], t[0][0]))})
