# plot135.py TOOLS GCODE MODEL OUT [BUILD]
import sys, numpy as np, xml.etree.ElementTree as ET, trimesh, shapely, math
sys.path.insert(0, sys.argv[1]); import gcodeparse as gp
import matplotlib; matplotlib.use('Agg'); import matplotlib.pyplot as plt
from matplotlib.collections import LineCollection
ns = {'m': 'http://schemas.microsoft.com/3dmanufacturing/core/2015/02'}
root = ET.parse(sys.argv[3]).getroot(); ms=[]
for obj in root.iter('{%s}object' % ns['m']):
    mesh = obj.find('m:mesh', ns)
    if mesh is None: continue
    V = np.array([[float(v.get(a)) for a in 'xyz'] for v in mesh.find('m:vertices', ns)])
    F = np.array([[int(t.get(a)) for a in ('v1','v2','v3')] for t in mesh.find('m:triangles', ns)])
    ms.append(trimesh.Trimesh(V, F, process=False))
M = trimesh.util.concatenate(ms); z0 = M.bounds[0][2]; OX, OY = 44.57221, 45.2848733
def sec(z): return [e[:, :2] + [OX, OY] for e in M.section([0,0,1],[0,0,z0+z]).discrete]
L = gp.parse(sys.argv[2])
col = {'External perimeter':'#ff7d38','Perimeter':'#e6c800','Overhang perimeter':'#0000ff','Internal infill':'#b03029','Solid infill':'#9654cc','Top solid infill':'#f04040','Bridge infill':'#4d80ba'}
boxes = [(53.0, 65.1), (27.0, 52.8)]
fig, axs = plt.subplots(2, 2, figsize=(16, 16), dpi=100)
for row, (cx, cy) in enumerate(boxes):
    for colm, (z, zsl, zlo) in enumerate([(3.4, 3.3, 3.1), (3.6, 3.5, 3.3)]):
        ax = axs[row][colm]
        for e in sec(zlo): ax.fill(e[:,0], e[:,1], color='#dddddd', zorder=0)
        for e in sec(zlo): ax.plot(e[:,0], e[:,1], color='#888888', lw=1, zorder=0)
        for e in sec(zsl): ax.plot(e[:,0], e[:,1], 'k--', lw=1, zorder=4)
        by = {}
        for l in gp.layer_at(L, z):
            for r,t,w,x0,y0,x1,y1,ex in l['segs']:
                if ex: by.setdefault(r, []).append(((x0,y0),(x1,y1)))
        for r, s in by.items(): ax.add_collection(LineCollection(s, colors=col.get(r,'k'), linewidths=4.5 if 'perimeter' in r.lower() else 5.5, alpha=0.85, zorder=2, label=r))
        ax.set_xlim(cx-6, cx+6); ax.set_ylim(cy-6, cy+6); ax.set_aspect('equal'); ax.grid(alpha=.3)
        ax.set_title(f'layer z={z}: G-code; grey fill = model slice of layer below (z {zlo}); dashed = this layer outline (z {zsl})', fontsize=9)
        ax.legend(fontsize=8, loc='lower left')
build = sys.argv[5] if len(sys.argv) > 5 else 'master'
fig.suptitle(f'#135 Bridges_fail on {build} (one filament): two ring gaps, layers 17 and 18', fontsize=12)
fig.savefig(sys.argv[4], bbox_inches='tight')
