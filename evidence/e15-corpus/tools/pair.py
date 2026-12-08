#!/usr/bin/env python3
"""Side-by-side render of one layer of two G-code files (base | head). usage: pair.py base.gcode head.gcode Z out.png [--bbox x0,y0,x1,y1] [--labels]"""
import sys, argparse
import matplotlib; matplotlib.use('Agg')
import matplotlib.pyplot as plt
from matplotlib.patches import Patch
from layer import layers, COL
ap=argparse.ArgumentParser(); ap.add_argument('a'); ap.add_argument('b'); ap.add_argument('z',type=float); ap.add_argument('png')
ap.add_argument('--bbox'); ap.add_argument('--labels',action='store_true'); ap.add_argument('--titles',default='base,head')
a=ap.parse_args()
fig,axs=plt.subplots(1,2,figsize=(18,9),dpi=100)
for ax,g,t in zip(axs,[a.a,a.b],a.titles.split(',')):
    L=layers(g); L.pop(None,None); zs=sorted(L); z=min(zs,key=lambda v:abs(v-a.z)); i=zs.index(z)
    ax.set_facecolor('#202020')
    if i>0:
        for r,x0,y0,x1,y1,s,st in L[zs[i-1]]: ax.plot([x0,x1],[y0,y1],color='#606060',lw=2.5,solid_capstyle='round')
    segs=L[z]; first=min(s for *_,s,_ in segs)
    for r,x0,y0,x1,y1,s,st in segs: ax.plot([x0,x1],[y0,y1],color=COL.get(r,'#00ffff'),lw=1.4,solid_capstyle='round')
    if a.labels:
        for r,x0,y0,x1,y1,s,st in segs:
            if st: ax.plot([x0],[y0],'o',color='w',ms=3); ax.annotate(str(s-first+1),(x0,y0),color='w',fontsize=7,xytext=(2,2),textcoords='offset points')
    if a.bbox:
        x0,y0,x1,y1=map(float,a.bbox.split(',')); ax.set_xlim(x0,x1); ax.set_ylim(y0,y1)
    ax.set_aspect('equal'); ax.set_title(f'{t}  z={z}')
    used=sorted({r for r,*_ in segs}); ax.legend(handles=[Patch(color=COL.get(r,'#00ffff'),label=r) for r in used],loc='upper right',fontsize=7)
fig.savefig(a.png,bbox_inches='tight'); print(a.png)
