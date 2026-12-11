# tails135.py TOOLS GCODE [Z...] : open extrusion runs ending in an overhang perimeter, per layer.
# A run is a chain of extruding moves, each starting where the previous one ended. For each end of an open run (its
# ends more than 0.1 mm apart) the overhang-perimeter tail at that end is measured, and the distance of the end from
# the extrusions of the layer below (their footprint, each move buffered by half its width). Ends farther than 0.3 mm
# from the layer below are "in air". Prints the totals, and the ends in air for the given layers (or all).
import sys, math, shapely
sys.path.insert(0, sys.argv[1]); import gcodeparse as gp
L = gp.parse(sys.argv[2]); only = [float(z) for z in sys.argv[3:]]
def length(s): return math.hypot(s[5] - s[3], s[6] - s[4])
# The parser may return several entries for one height: merge them into layers.
layers = {}
for entry in L: layers.setdefault(round(entry['z'], 4), []).extend(entry['segs'])
prev = None; n_ends = 0; tail_total = 0.0; worst = []
for z in sorted(layers):
    layer = dict(z=z, segs=layers[z]); segs = layer['segs']
    foot = shapely.union_all([shapely.LineString([(s[3], s[4]), (s[5], s[6])]).buffer((s[2] or .45) / 2, cap_style='flat')
                              for s in segs if s[7] and (s[3], s[4]) != (s[5], s[6])] or [shapely.Polygon()])
    if prev is not None and not prev.is_empty:
        runs = []; cur = None
        for s in segs:
            if s[7]:
                if cur is None or cur[-1][5:7] != s[3:5]: cur = []; runs.append(cur)
                cur.append(s)
            else: cur = None
        for rn in runs:
            if math.dist(rn[0][3:5], rn[-1][5:7]) < 0.1: continue  # a loop
            for end_segs, pt in ((rn[::-1], rn[-1][5:7]), (rn, rn[0][3:5])):
                tail = 0.0
                for s in end_segs:
                    if s[0] != 'Overhang perimeter': break
                    tail += length(s)
                if tail == 0.0 or tail >= sum(length(s) for s in rn) - 1e-6: continue  # no tail, or no supported part
                d = prev.distance(shapely.Point(pt))
                if d > 0.3:
                    n_ends += 1; tail_total += tail; worst.append((tail, d, layer['z'], pt))
                    if not only or any(abs(layer['z'] - z) < 1e-3 for z in only):
                        print(f'  z={layer["z"]}: end ({pt[0]:.2f},{pt[1]:.2f}) in air, {d:.2f} mm from the layer below, overhang tail {tail:.2f} mm')
    prev = foot
worst.sort(reverse=True)
print(f'open ends in air: {n_ends}, overhang tails at them {tail_total:.1f} mm; longest: ' +
      ', '.join(f'{t:.2f} mm at z {z}' for t, d, z, p in worst[:3]))
