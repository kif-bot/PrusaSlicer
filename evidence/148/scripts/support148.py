# support148.py TOOLS GCODE Z TOOL -> for extrusions of TOOL at Z: length over the lower layer's extrusion footprint, by role of what lies below
import sys, math, collections, shapely
from shapely.strtree import STRtree
sys.path.insert(0, sys.argv[1]); import gcodeparse as gp
L = gp.parse(sys.argv[2]); z = float(sys.argv[3]); tool = int(sys.argv[4])
zs = sorted({l['z'] for l in L}); zl = max(v for v in zs if v < z - 1e-6)
low = [s for l in gp.layer_at(L, zl) for s in l['segs'] if s[7] and s[0] != 'Wipe tower']
up  = [s for l in gp.layer_at(L, z) for s in l['segs'] if s[7] and s[1] == tool and s[0] != 'Wipe tower']
byrole = collections.defaultdict(list)
for r,t,w,x0,y0,x1,y1,e in low: byrole[(r,t)].append(shapely.LineString([(x0,y0),(x1,y1)]).buffer((w or 0.45)/2, cap_style='flat'))
foot = {k: shapely.union_all(v) for k, v in byrole.items()}
allfoot = shapely.union_all(list(foot.values()))
print(f'layer z={z} tool T{tool}; lower layer z={zl}; lower roles:', {f'{k[0]}/T{k[1]}': round(v.area,1) for k,v in foot.items()})
res = collections.defaultdict(lambda: collections.defaultdict(float))
spans = []
# contiguous runs per role for span measurement
runs=[]; prev=None
for r,t,w,x0,y0,x1,y1,e in up:
    if prev and prev[0]==r and prev[1]==(x0,y0): runs[-1].append((x1,y1))
    else: runs.append([(x0,y0),(x1,y1)])
    prev=(r,(x1,y1))
for pts in runs:
    ls=shapely.LineString(pts); air=ls.difference(allfoot)
    for g in getattr(air,'geoms',[air]):
        if g.length>0: spans.append(g.length)
for r,t,w,x0,y0,x1,y1,e in up:
    ls = shapely.LineString([(x0,y0),(x1,y1)])
    if ls.length == 0: continue
    tot = ls.length; res[r]['total'] += tot
    air = ls.difference(allfoot); res[r]['air'] += air.length
    for k, f in foot.items(): res[r]['on ' + f'{k[0]}/T{k[1]}'] += ls.intersection(f).length
for r, d in res.items():
    print(f'  {r}: ' + ', '.join(f'{k} {v:.1f}' for k, v in sorted(d.items())) + f'  -> {100*d["air"]/d["total"]:.0f}% over air')
spans.sort(reverse=True)
print('  unsupported spans (mm): n', len(spans), 'max', [round(s,2) for s in spans[:10]], 'mean', round(sum(spans)/max(1,len(spans)),2))
