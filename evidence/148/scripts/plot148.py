# plot148.py TOOLS GCODE Z OUT box1;box2 title  (box = xmin,xmax,ymin,ymax)
import sys
sys.path.insert(0, sys.argv[1]); import gcodeparse as gp
import matplotlib; matplotlib.use('Agg'); import matplotlib.pyplot as plt
from matplotlib.collections import LineCollection
L = gp.parse(sys.argv[2]); z = float(sys.argv[3]); out = sys.argv[4]
boxes = [[float(v) for v in b.split(',')] for b in sys.argv[5].split(';')]
title = sys.argv[6]
zs = sorted({l['z'] for l in L}); zl = max(v for v in zs if v < z - 1e-6)
tc = {0:'#1f77b4',1:'#555555',2:'#d62728',3:'#2ca02c',4:'#ff7f0e'}
fig, axs = plt.subplots(1, len(boxes), figsize=(9*len(boxes), 9), dpi=100)
axs = axs if len(boxes) > 1 else [axs]
for ax, b in zip(axs, boxes):
    pts_per_mm = 9*100*0.72/(b[1]-b[0])  # approx points per mm
    low = {}
    for l in gp.layer_at(L, zl):
        for r,t,w,x0,y0,x1,y1,e in l['segs']:
            if e and r != 'Wipe tower': low.setdefault((r, w), []).append(((x0,y0),(x1,y1)))
    for (r, w), s in low.items():
        ax.add_collection(LineCollection(s, colors='#9ecae1' if 'infill' in r.lower() else '#c6dbef', linewidths=(w or .45)*pts_per_mm, zorder=1))
    cur = {}
    for l in gp.layer_at(L, z):
        for r,t,w,x0,y0,x1,y1,e in l['segs']:
            if e and r != 'Wipe tower': cur.setdefault((r, t), []).append(((x0,y0),(x1,y1)))
    for (r, t), s in cur.items():
        ls = '-' if 'perimeter' in r.lower() else ':'
        ax.add_collection(LineCollection(s, colors=tc.get(t,'k'), linewidths=max(0.45*pts_per_mm*0.45, 0.6), linestyles=ls, zorder=2, label=f'{r} T{t+1}'))
    ax.set_xlim(b[0], b[1]); ax.set_ylim(b[2], b[3]); ax.set_aspect('equal'); ax.grid(alpha=.3)
    h, lab = ax.get_legend_handles_labels(); ax.legend(h, lab, fontsize=7, loc='upper right')
    ax.set_title(f'z={z}; blue = layer z={zl} (all extruders, true width)', fontsize=9)
fig.suptitle(title, fontsize=11)
fig.savefig(out, bbox_inches='tight')
