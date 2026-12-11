# plot149.py TOOLS GCODE OUT box title  : object layer 10.2 over support layers 9.75/9.95 and object layer 10.0
import sys
sys.path.insert(0, sys.argv[1]); import gcodeparse as gp
import matplotlib; matplotlib.use('Agg'); import matplotlib.pyplot as plt
from matplotlib.collections import LineCollection
L = gp.parse(sys.argv[2]); out = sys.argv[3]; b = [float(v) for v in sys.argv[4].split(',')]; title = sys.argv[5]
ztop = float(sys.argv[6]) if len(sys.argv) > 6 else 10.2
zs = sorted({l['z'] for l in L}); below = [z for z in zs if ztop - 0.6 < z < ztop - 1e-6]
fig, ax = plt.subplots(figsize=(16, 16 * (b[3]-b[2]) / (b[1]-b[0]) + 1.5), dpi=100)
ppm = 16*100*0.72/(b[1]-b[0])
col = {'Support material interface':'#00b050', 'Support material':'#a0d8a0', 'External perimeter':'#ff7d38','Perimeter':'#e6c800','Overhang perimeter':'#0000ff','Bridge infill':'#4d80ba','Internal infill':'#b03029','Solid infill':'#9654cc','Top solid infill':'#f04040'}
for z in below:
    for l in gp.layer_at(L, z):
        by = {}
        for r,t,w,x0,y0,x1,y1,e in l['segs']:
            if e: by.setdefault((r, w), []).append(((x0,y0),(x1,y1)))
        for (r, w), s in by.items():
            ax.add_collection(LineCollection(s, colors=col.get(r, 'k') if 'Support' in r else '#bbbbbb', linewidths=(w or .45)*ppm, alpha=0.55, zorder=1, label=f'{r} z={z}'))
by = {}
for l in gp.layer_at(L, ztop):
    for r,t,w,x0,y0,x1,y1,e in l['segs']:
        if e: by.setdefault(r, []).append(((x0,y0),(x1,y1)))
for r, s in by.items():
    ax.add_collection(LineCollection(s, colors=col.get(r,'k'), linewidths=max(0.3*ppm, 0.7), zorder=3, label=f'{r} z={ztop}'))
ax.set_xlim(b[0], b[1]); ax.set_ylim(b[2], b[3]); ax.set_aspect('equal'); ax.grid(alpha=.3)
h, lab = ax.get_legend_handles_labels(); seen = {}; [seen.setdefault(l_, h_) for h_, l_ in zip(h, lab)]
ax.legend(list(seen.values()), list(seen.keys()), fontsize=8, loc='upper left', ncol=2)
ax.set_title(title, fontsize=11)
fig.savefig(out, bbox_inches='tight')
