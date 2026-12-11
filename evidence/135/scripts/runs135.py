import sys, numpy as np, xml.etree.ElementTree as ET, trimesh, shapely, math
sys.path.insert(0, sys.argv[1]); import gcodeparse as gp
ns = {'m': 'http://schemas.microsoft.com/3dmanufacturing/core/2015/02'}
root = ET.parse(sys.argv[3]).getroot(); ms=[]
for obj in root.iter('{%s}object' % ns['m']):
    mesh = obj.find('m:mesh', ns)
    if mesh is None: continue
    V = np.array([[float(v.get(a)) for a in 'xyz'] for v in mesh.find('m:vertices', ns)])
    F = np.array([[int(t.get(a)) for a in ('v1','v2','v3')] for t in mesh.find('m:triangles', ns)])
    ms.append(trimesh.Trimesh(V, F, process=False))
M = trimesh.util.concatenate(ms); z0 = M.bounds[0][2]; OX, OY = 44.57221, 45.2848733
def area(z):
    res = shapely.Polygon()
    for e in M.section([0,0,1],[0,0,z0+z]).discrete: res = res.symmetric_difference(shapely.Polygon(e[:,:2]+[OX,OY]).buffer(0))
    return res
z = float(sys.argv[4]); lower = area(z - 0.3)
L = gp.parse(sys.argv[2]); segs = gp.layer_at(L, z)[0]['segs']
# group contiguous extrusion runs
runs = []; cur = None
for s in segs:
    r,t,w,x0,y0,x1,y1,e = s
    if e:
        if cur is None or (cur['end'] != (x0,y0)): cur = dict(start=(x0,y0), segs=[]); runs.append(cur)
        cur['segs'].append(s); cur['end'] = (x1,y1)
    else: cur = None
tot_air = 0
for i, rn in enumerate(runs):
    roles = []
    for s in rn['segs']:
        if not roles or roles[-1] != s[0]: roles.append(s[0])
    if not any('Overhang' in (r or '') for r in roles): continue
    p = shapely.Point(rn['start']); d = lower.exterior.distance(p) if False else lower.boundary.distance(p)
    inside = lower.contains(p)
    # length of first unsupported stretch from start
    first = 0.0
    for s in rn['segs']:
        mid = shapely.Point((s[3]+s[5])/2, (s[4]+s[6])/2)
        if lower.contains(mid): break
        first += math.hypot(s[5]-s[3], s[6]-s[4])
    air = sum(math.hypot(s[5]-s[3], s[6]-s[4]) for s in rn['segs'] if not lower.contains(shapely.Point((s[3]+s[5])/2,(s[4]+s[6])/2)))
    tot_air += air
    pe = shapely.Point(rn["end"]); print(f"   end ({rn["end"][0]:.2f},{rn["end"][1]:.2f}) {'SUPPORTED' if lower.contains(pe) else 'IN AIR'} dist {lower.boundary.distance(pe):.2f}  len {sum(math.hypot(s[5]-s[3], s[6]-s[4]) for s in rn['segs']):.1f}")
    print(f"run {i}: start ({rn['start'][0]:.2f},{rn['start'][1]:.2f}) {'SUPPORTED' if inside else 'IN AIR'} dist-to-edge {d:.2f} first-unsupported {first:.2f} mm, unsupported total {air:.2f} mm, roles {' > '.join(roles)}")
print('total unsupported extrusion on layer', round(tot_air,1))
