#!/usr/bin/env python3
"""Contact sheet of bridge changes. usage: sheet.py out.png basedir headdir model:z [model:z ...]
Each row: base | head of one layer, cropped to its bridges. Bridge infill blue, other extrusions of the layer dim,
the infill of the nearest lower layer that has some under the bridges drawn on top in red."""
import sys, collections
import matplotlib; matplotlib.use('Agg')
import matplotlib.pyplot as plt
from matplotlib.collections import LineCollection
from layer import layers
cache={}
def L(p):
    if p not in cache:
        d=layers(p); d.pop(None,None); cache[p]=d
    return cache[p]
out,bd,hd=sys.argv[1:4]; items=[a.rsplit(':',1) for a in sys.argv[4:]]
fig,axs=plt.subplots(len(items),2,figsize=(14,6.5*len(items)),dpi=80,squeeze=False)
for row,(m,zs) in zip(axs,items):
    ls={k:L(f'{d}/{m}.gcode') for k,d in (('base',bd),('head',hd))}
    boxes=[]
    for k,d in ls.items():
        z=min(d,key=lambda v:abs(v-float(zs)))
        b=[s for s in d[z] if s[0]=='Bridge infill']
        if b: boxes.append((min(min(s[1],s[3]) for s in b),min(min(s[2],s[4]) for s in b),max(max(s[1],s[3]) for s in b),max(max(s[2],s[4]) for s in b)))
    x0=min(b[0] for b in boxes)-3; y0=min(b[1] for b in boxes)-3; x1=max(b[2] for b in boxes)+3; y1=max(b[3] for b in boxes)+3
    inside=lambda s: x0<=s[1]<=x1 and y0<=s[2]<=y1
    for ax,(k,d) in zip(row,ls.items()):
        zl=sorted(d); z=min(zl,key=lambda v:abs(v-float(zs))); i=zl.index(z)
        below=None
        for j in range(i-1,-1,-1):
            if any(s[0] in ('Internal infill','Solid infill','Bridge infill','Top solid infill') and inside(s) for s in d[zl[j]]): below=zl[j]; break
        ax.set_facecolor('#181818')
        seg=lambda f,zz:[((s[1],s[2]),(s[3],s[4])) for s in d[zz] if f(s)]
        ax.add_collection(LineCollection(seg(lambda s:s[0]!='Bridge infill',z),colors='#555555',lw=1))
        ax.add_collection(LineCollection(seg(lambda s:s[0]=='Bridge infill',z),colors='#5fa0ff',lw=1.2))
        if below is not None:
            ax.add_collection(LineCollection(seg(lambda s:s[0]=='Internal infill',below),colors='#ff4040',lw=0.9,alpha=0.8))
        ax.set_xlim(x0,x1); ax.set_ylim(y0,y1); ax.set_aspect('equal')
        ax.set_title(f'{k} {m} z={z}'+(f' (red: infill z={below})' if below is not None else ''),fontsize=9)
fig.tight_layout(); fig.savefig(out); print(out)
