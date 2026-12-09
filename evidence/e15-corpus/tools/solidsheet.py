#!/usr/bin/env python3
"""Contact sheet of solid infill above bridges. usage: solidsheet.py out.png basedir headdir model:zbridge:zsolid[:x0,y0,x1,y1] ...
Each row: base | head. Bridge infill of the layer zbridge in blue, solid infill of the layer zsolid in red,
cropped to the bridges (or to the given box)."""
import sys
import matplotlib; matplotlib.use('Agg')
import matplotlib.pyplot as plt
from matplotlib.collections import LineCollection
from layer import layers
out,bd,hd=sys.argv[1:4]; items=[a.split(':') for a in sys.argv[4:]]
fig,axs=plt.subplots(len(items),2,figsize=(14,6.2*len(items)),squeeze=False)
for row,it in zip(axs,items):
    m,zb,zs=it[0],float(it[1]),float(it[2]); box=list(map(float,it[3].split(','))) if len(it)>3 else None
    for ax,(k,d) in zip(row,(('base',bd),('head',hd))):
        L=layers(f'{d}/{m}.gcode')
        br=[s for s in L.get(zb,[]) if s[0]=='Bridge infill']; so=[s for s in L.get(zs,[]) if s[0]=='Solid infill']
        other=[s for s in L.get(zs,[]) if s[0] in ('External perimeter','Perimeter','Top solid infill','Internal infill')]
        ax.add_collection(LineCollection([((s[1],s[2]),(s[3],s[4])) for s in other],colors='#bbbbbb',linewidths=0.4))
        ax.add_collection(LineCollection([((s[1],s[2]),(s[3],s[4])) for s in br],colors='#4d80ba',linewidths=2.2,alpha=0.55))
        ax.add_collection(LineCollection([((s[1],s[2]),(s[3],s[4])) for s in so],colors='#d03030',linewidths=0.6))
        if box is None:
            xs=[v for s in br for v in (s[1],s[3])]; ys=[v for s in br for v in (s[2],s[4])]
            box=[min(xs)-3,min(ys)-3,max(xs)+3,max(ys)+3]
        ax.set_xlim(box[0],box[2]); ax.set_ylim(box[1],box[3]); ax.set_aspect('equal')
        ax.set_title(f'{k} {m}\nblue: bridge z={zb}, red: solid infill z={zs}',fontsize=9)
plt.tight_layout(); plt.savefig(out,dpi=80)
print(out)
