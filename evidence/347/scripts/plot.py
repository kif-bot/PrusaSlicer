"""Plots one layer of a G-code file by extrusion role (arcs sampled). Needs matplotlib:
uvx --with matplotlib python -B plot.py <in.gcode> <out.png> [layer] [xmin,ymin,xmax,ymax]"""
import sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gana
import matplotlib; matplotlib.use('Agg')
import matplotlib.pyplot as plt

COL = {'Skirt/Brim': '#d62728', 'External perimeter': '#1f77b4', 'Perimeter': '#17becf', 'Solid infill': '#bbbbbb',
       'Internal infill': '#cccccc', 'Top solid infill': '#aaaaaa', 'Overhang perimeter': '#9467bd', 'Support material': '#2ca02c'}
src, dst = sys.argv[1], sys.argv[2]
layer = int(sys.argv[3]) if len(sys.argv) > 3 else 0
box = [float(v) for v in sys.argv[4].split(',')] if len(sys.argv) > 4 else None
polys, zs = gana.parse(src)
fig, ax = plt.subplots(figsize=(9, 9), dpi=110)
seen = set()
for q in polys:
    if q['layer'] != layer: continue
    xs = [p[0] for p in q['pts']]; ys = [p[1] for p in q['pts']]
    t = q['type']; c = COL.get(t, '#888888')
    ax.plot(xs, ys, color=c, lw=1.0 if t == 'Skirt/Brim' else 0.8, label=None if t in seen else t); seen.add(t)
ax.set_aspect('equal'); ax.legend(loc='upper right', fontsize=8)
if box: ax.set_xlim(box[0], box[2]); ax.set_ylim(box[1], box[3])
ax.set_title(os.path.basename(src) + ' layer %d z=%.2f' % (layer, zs.get(layer, -1)), fontsize=9)
fig.savefig(dst, bbox_inches='tight'); print('wrote', dst)
