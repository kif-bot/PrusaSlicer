import sys, math, collections
sys.path.insert(0, sys.argv[1]); import gcodeparse as gp
L = gp.parse(sys.argv[2])
zs = [float(z) for z in sys.argv[3].split(',')]
for z in zs:
    for l in gp.layer_at(L, z):
        d = collections.defaultdict(float)
        for r, t, w, x0, y0, x1, y1, e in l['segs']:
            if e: d[(r, t)] += math.hypot(x1 - x0, y1 - y0)
        print(f"z={z}:", {f"{k[0]}/T{k[1]}": round(v, 1) for k, v in sorted(d.items())})
