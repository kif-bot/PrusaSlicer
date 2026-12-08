#!/usr/bin/env python3
"""Render one layer of a G-code file: extrusions coloured by role, the layer below in grey,
and numbered markers at the start of each extrusion run in print order.
usage: layer.py file.gcode Z out.png [--bbox x0,y0,x1,y1] [--below]"""
import sys, re, math, argparse
import matplotlib; matplotlib.use('Agg')
import matplotlib.pyplot as plt
COL={'External perimeter':'#ff7d38','Perimeter':'#ffe64d','Overhang perimeter':'#1f1fff','Internal infill':'#b03029',
     'Solid infill':'#9654cc','Top solid infill':'#f04040','Bridge infill':'#4d80ba','Gap fill':'#ffffff','Skirt/Brim':'#00876e',
     'Support material':'#00ff00','Support material interface':'#008000','Ironing':'#ff8c69'}
def layers(path):
    z=None; x=y=None; role=None; out={}; seq=0; prev_ext=False
    for line in open(path,errors='replace'):
        if line.startswith(';Z:'): z=round(float(line[3:]),3); continue
        if line.startswith(';TYPE:'): role=line[6:].strip(); prev_ext=False; continue
        if not line.startswith(('G1 ','G0 ','G2 ','G3 ')): continue
        m=dict((k,float(v)) for k,v in re.findall(r'([XYEZ])([-\d.]+)',line.split(';')[0]))
        nx,ny=m.get('X',x),m.get('Y',y)
        ext='E' in m and m['E']>0 and x is not None and (nx,ny)!=(x,y)
        if ext:
            if not prev_ext: seq+=1
            out.setdefault(z,[]).append((role,x,y,nx,ny,seq,not prev_ext))
        prev_ext=ext if (nx,ny)!=(x,y) else prev_ext
        x,y=nx,ny
    return out
def main():
    ap=argparse.ArgumentParser(); ap.add_argument('g'); ap.add_argument('z',type=float); ap.add_argument('png')
    ap.add_argument('--bbox'); ap.add_argument('--nolabels',action='store_true'); ap.add_argument('--title',default='')
    a=ap.parse_args(); L=layers(a.g); L.pop(None,None); zs=sorted(L)
    z=min(zs,key=lambda v:abs(v-a.z)); i=zs.index(z)
    fig,ax=plt.subplots(figsize=(10,10),dpi=110); ax.set_facecolor('#202020')
    if i>0:
        for r,x0,y0,x1,y1,s,st in L[zs[i-1]]: ax.plot([x0,x1],[y0,y1],color='#606060',lw=2.5,solid_capstyle='round')
    segs=L[z]; first=min(s for *_,s,_ in segs)
    for r,x0,y0,x1,y1,s,st in segs:
        ax.plot([x0,x1],[y0,y1],color=COL.get(r,'#00ffff'),lw=1.6,solid_capstyle='round')
    if not a.nolabels:
        for r,x0,y0,x1,y1,s,st in segs:
            if st:
                ax.plot([x0],[y0],'o',color='w',ms=3)
                ax.annotate(str(s-first+1),(x0,y0),color='w',fontsize=7,xytext=(2,2),textcoords='offset points')
    if a.bbox:
        x0,y0,x1,y1=map(float,a.bbox.split(',')); ax.set_xlim(x0,x1); ax.set_ylim(y0,y1)
    ax.set_aspect('equal'); ax.set_title(f'{a.title} z={z}'.strip())
    from matplotlib.patches import Patch
    used=sorted({r for r,*_ in segs}); ax.legend(handles=[Patch(color=COL.get(r,'#00ffff'),label=r) for r in used],loc='upper right',fontsize=7)
    fig.savefig(a.png,bbox_inches='tight'); print(a.png, 'z', z, 'runs', len({s for *_,s,_ in segs}))
if __name__=='__main__': main()
