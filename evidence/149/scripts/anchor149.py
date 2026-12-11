# anchor149.py TOOLS GCODE ZTOP : interface footprint, bridge-line anchor lengths
import sys, math, collections, shapely, shapely.ops, numpy as np
sys.path.insert(0, sys.argv[1]); import gcodeparse as gp
L = gp.parse(sys.argv[2]); zt = float(sys.argv[3])
zs = sorted({l['z'] for l in L}); below = [z for z in zs if zt - 0.6 < z < zt - 1e-6]
def foot(z, pred):
    g = [shapely.LineString([(x0,y0),(x1,y1)]).buffer((w or .45)/2, cap_style='flat') for l in gp.layer_at(L, z) for r,t,w,x0,y0,x1,y1,e in l['segs'] if e and pred(r) and (x0,y0)!=(x1,y1)]
    return shapely.union_all(g) if g else shapely.Polygon()
top = [s for l in gp.layer_at(L, zt) for s in l['segs'] if s[7]]
layer_area = shapely.union_all([shapely.LineString([(s[3],s[4]),(s[5],s[6])]).buffer((s[2] or .45)/2, cap_style='flat') for s in top if s[0] in ('Bridge infill','Overhang perimeter') and (s[3],s[4])!=(s[5],s[6])])
print(f'layer z={zt}: bridge+overhang-perimeter footprint area {layer_area.area:.1f} mm2, bbox {[round(v,2) for v in layer_area.bounds]}')
supp = shapely.Polygon()
for z in below:
    fi = foot(z, lambda r: r == 'Support material interface'); fb = foot(z, lambda r: r == 'Support material'); fo = foot(z, lambda r: 'Support' not in r and r != 'Wipe tower')
    print(f'  below z={z}: interface {fi.area:.1f} mm2 (under bridge layer: {fi.intersection(layer_area).area:.1f}), base support {fb.area:.1f}, object {fo.area:.1f}')
    if 'interface' and fi.area > 0: supp = supp.union(fi)
    obj_below = fo if fo.area > 0 else None
# use last object layer as object support
objz = max(z for z in below if foot(z, lambda r: 'Support' not in r).area > 0)
obj = foot(objz, lambda r: 'Support' not in r and r != 'Wipe tower')
held = supp.union(obj)
print(f'  union of interfaces under the bridge layer covers {supp.intersection(layer_area).area:.1f} of {layer_area.area:.1f} mm2 = {100*supp.intersection(layer_area).area/layer_area.area:.0f}%')
# bridge lines: contiguous runs
runs = []; prev = None
for r,t,w,x0,y0,x1,y1,e in top:
    if r != 'Bridge infill': prev=None; continue
    if prev == (x0,y0): runs[-1].append((x1,y1))
    else: runs.append([(x0,y0),(x1,y1)])
    prev = (x1,y1)
# split runs into straight lines (direction change)
lines = []
for pts in runs:
    for a, b in zip(pts, pts[1:]):
        if math.hypot(b[0]-a[0], b[1]-a[1]) > 2: lines.append(shapely.LineString([a, b]))
anch = []
for ln in lines:
    p0, p1 = shapely.Point(ln.coords[0]), shapely.Point(ln.coords[-1])
    for p, q in ((p0, p1), (p1, p0)):
        # anchor = length of the line, from its end, lying over the interface/object
        d = shapely.LineString([p, q])
        inside = d.intersection(held)
        first = 0.0
        if not inside.is_empty:
            segs = getattr(inside, 'geoms', [inside])
            for s in segs:
                if s.distance(p) < 1e-3: first = s.length
        anch.append((first, p.x, p.y))
a = np.array([x[0] for x in anch])
print(f'  bridge lines {len(lines)} (len mean {np.mean([l.length for l in lines]):.2f}), ends {len(a)}: anchor over interface/object from the end: min {a.min():.2f} median {np.median(a):.2f} max {a.max():.2f} mm; ends with < 0.5 mm anchor {int((a<0.5).sum())}, = 0 {int((a<1e-3).sum())}')
# distance from bridge ends to the interface edge
ends = [shapely.Point(x[1], x[2]) for x in anch]
dd = [supp.boundary.distance(p) * (1 if supp.contains(p) else -1) for p in ends]
print(f'  signed distance of bridge ends inside(+)/outside(-) the interface: min {min(dd):.2f} median {np.median(dd):.2f} max {max(dd):.2f}')
# coverage of the first 1.5 mm of each bridge line from each end
cov = []
for ln in lines:
    n = ln.length
    for a_, b_ in ((0, min(1.5, n)), (max(0, n - 1.5), n)):
        seg = shapely.ops.substring(ln, a_, b_)
        cov.append(seg.intersection(held).length / max(seg.length, 1e-9))
cov = np.array(cov)
print(f'  first 1.5 mm of each bridge end held by interface/object: mean {100*cov.mean():.0f}%, ends with 0% {int((cov<1e-3).sum())}/{len(cov)}, ends >= 80% {int((cov>=0.8).sum())}')
