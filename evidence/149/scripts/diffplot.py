# diffplot.py TOOLS MASTER.gcode FIX.gcode ZTOP BOX OUT TITLE : support interface just below layer ZTOP, master (grey) and added by the fix (red), under the bridge infill of ZTOP (blue lines)
import sys
sys.path.insert(0, sys.argv[1]); import gcodeparse as gp
import shapely, matplotlib; matplotlib.use('Agg'); import matplotlib.pyplot as plt
from matplotlib.collections import LineCollection
from shapely.plotting import plot_polygon
Lm, Lf = gp.parse(sys.argv[2]), gp.parse(sys.argv[3]); zt = float(sys.argv[4]); b = [float(v) for v in sys.argv[5].split(',')]
def foot(L, pred):
    zs = sorted({l['z'] for l in L}); below = [z for z in zs if zt - 0.6 < z < zt - 1e-6]
    g = [shapely.LineString([(x0, y0), (x1, y1)]).buffer((w or .45) / 2, cap_style='flat') for z in below for l in gp.layer_at(L, z)
         for r, t, w, x0, y0, x1, y1, e in l['segs'] if e and pred(r) and (x0, y0) != (x1, y1)]
    return shapely.union_all(g) if g else shapely.Polygon()
im, i_f = foot(Lm, lambda r: r == 'Support material interface'), foot(Lf, lambda r: r == 'Support material interface')
fig, ax = plt.subplots(figsize=(14, 14 * (b[3] - b[2]) / (b[1] - b[0]) + 1.2), dpi=100)
if not im.is_empty: plot_polygon(im, ax=ax, add_points=False, facecolor='#b0b0b0', edgecolor='none', label='interface, master and fix')
add = i_f.difference(im)
if not add.is_empty: plot_polygon(add, ax=ax, add_points=False, facecolor='#e03030', edgecolor='none', label='interface added by the fix')
segs = [((x0, y0), (x1, y1)) for l in gp.layer_at(Lf, zt) for r, t, w, x0, y0, x1, y1, e in l['segs'] if e and r == 'Bridge infill']
ax.add_collection(LineCollection(segs, colors='#2050c0', linewidths=0.6, label=f'bridge infill z={zt}'))
segs = [((x0, y0), (x1, y1)) for l in gp.layer_at(Lf, zt) for r, t, w, x0, y0, x1, y1, e in l['segs'] if e and 'erimeter' in r]
ax.add_collection(LineCollection(segs, colors='#ff9020', linewidths=0.6, label=f'perimeters z={zt}'))
ax.set_xlim(b[0], b[1]); ax.set_ylim(b[2], b[3]); ax.set_aspect('equal'); ax.grid(alpha=.3); ax.legend(loc='upper left', fontsize=8)
ax.set_title(sys.argv[7], fontsize=11); fig.savefig(sys.argv[6], bbox_inches='tight')
print(f'interface below z={zt}: master {im.area:.1f} mm2, fix {i_f.area:.1f} mm2, added {add.area:.1f}, removed {im.difference(i_f).area:.1f}')
