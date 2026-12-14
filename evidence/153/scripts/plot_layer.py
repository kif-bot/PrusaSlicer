"""plot_layer.py SCRIPTS GCODE[.gz] Z OUT.png TITLE [x0,y0,x1,y1]: the layer below in grey, the layer at Z coloured by print
order (dark = early, yellow = late), the start of each run as a dot, red ring = start not on the layer below."""
import sys, shapely, matplotlib; matplotlib.use('Agg')
import matplotlib.pyplot as plt
sys.path.insert(0, sys.argv[1]); import gcodeparse as gp
from e17metrics import open_gcode, runs_of
L = [l for l in gp.parse(open_gcode(sys.argv[2])) if any(s[7] for s in l['segs'])]
z = float(sys.argv[3]); i = next(k for k, l in enumerate(L) if abs(l['z'] - z) < 1e-4)
h = L[i].get('h') or 0.2
below = [s for l in L[:i] if l['z'] >= z - h - 0.011 for s in l['segs'] if s[7]]
bl = [shapely.LineString([(s[3], s[4]), (s[5], s[6])]) for s in below]; bw = [s[2] or 0.45 for s in below]
tree = shapely.STRtree(bl)
fig, ax = plt.subplots(figsize=(7, 7), dpi=110)
for s in below: ax.plot([s[3], s[5]], [s[4], s[6]], color='0.8', lw=2.5, solid_capstyle='round')
runs = runs_of([s for s in L[i]['segs'] if s[7]]); cm = plt.get_cmap('viridis'); n = max(1, len(runs) - 1)
for k, rn in enumerate(runs):
    c = cm(k / n)
    for s in rn['segs']: ax.plot([s[3], s[5]], [s[4], s[6]], color=c, lw=1.2)
    p = shapely.Point(rn['start'])
    held = any(shapely.distance(p, bl[j]) <= bw[j] / 2 + 0.01 for j in tree.query(p, predicate='dwithin', distance=1))
    ax.plot(*rn['start'], 'o', color=c, ms=4)
    if not held: ax.plot(*rn['start'], 'o', mfc='none', mec='red', ms=11, mew=2)
    if k < 12 or not held: ax.annotate(str(k), rn['start'], fontsize=7, xytext=(3, 3), textcoords='offset points')
if len(sys.argv) > 6:
    x0, y0, x1, y1 = map(float, sys.argv[6].split(',')); ax.set_xlim(x0, x1); ax.set_ylim(y0, y1)
ax.set_aspect('equal'); ax.set_title(sys.argv[5], fontsize=9)
ax.set_xlabel('grey: layer below; colour: print order (dark first); red ring: start not on the layer below', fontsize=7)
fig.tight_layout(); fig.savefig(sys.argv[4], metadata={'Software': None})
