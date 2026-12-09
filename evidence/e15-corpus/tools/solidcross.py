#!/usr/bin/env python3
"""For each layer with solid infill above bridge infill of the layer below: the length of solid infill
within 1 mm of a bridge line below, and how much of it crosses that bridge line at 60 degrees or more,
in base and head G-code. Only layers where the solid infill changes are printed.
usage: solidcross.py base.gcode head.gcode"""
import sys, math, re, collections
def parse(path):
    z=None; x=y=None; role=None; out=collections.defaultdict(lambda: collections.defaultdict(list))
    for line in open(path, errors='replace'):
        if line.startswith(';Z:'): z=round(float(line[3:]),3); continue
        if line.startswith(';TYPE:'): role=line[6:].strip(); continue
        if not line.startswith(('G1 ','G0 ')): continue
        m=dict((k,float(v)) for k,v in re.findall(r'([XYE])([-\d.]+)', line.split(';')[0]))
        nx,ny=m.get('X',x),m.get('Y',y)
        if 'E' in m and m['E']>0 and x is not None and (nx,ny)!=(x,y) and z is not None:
            out[z][role].append((x,y,nx,ny))
        x,y=nx,ny
    return out
def ang(s): return math.degrees(math.atan2(s[3]-s[1],s[2]-s[0]))%180
def samples(s, step):
    L=math.hypot(s[2]-s[0],s[3]-s[1]); n=max(1,int(L/step))
    for i in range(n):
        t=(i+0.5)/n; yield s[0]+t*(s[2]-s[0]), s[1]+t*(s[3]-s[1]), L/n
def grid(segs):
    g=collections.defaultdict(list)
    for s in segs:
        a=ang(s)
        for px,py,_ in samples(s,0.5): g[(int(px//1),int(py//1))].append((px,py,a))
    return g
def cross(solid, bridges):
    g=grid(bridges); total=crossing=0.
    for s in solid:
        a=ang(s)
        for px,py,w in samples(s,0.5):
            best=None
            for dx in (-1,0,1):
                for dy in (-1,0,1):
                    for qx,qy,qa in g.get((int(px//1)+dx,int(py//1)+dy),()):
                        d=(qx-px)**2+(qy-py)**2
                        if d<=1 and (best is None or d<best[0]): best=(d,qa)
            if best:
                total+=w; dd=abs(a-best[1])%180; dd=min(dd,180-dd)
                if dd>=60: crossing+=w
    return total, crossing
B,H=parse(sys.argv[1]),parse(sys.argv[2])
for P in (B,H): P.pop(None,None)
zs=sorted(set(B)|set(H))
for i,z in enumerate(zs[1:],1):
    j=i-1
    while j>0 and not any(B.get(zs[j],{}).values()) and not any(H.get(zs[j],{}).values()): j-=1
    zb=zs[j]
    sb,sh=B.get(z,{}).get('Solid infill',[]),H.get(z,{}).get('Solid infill',[])
    if sorted(sb)==sorted(sh): continue
    bb,bh=B.get(zb,{}).get('Bridge infill',[]),H.get(zb,{}).get('Bridge infill',[])
    (tb,cb),(th,ch)=cross(sb,bb),cross(sh,bh)
    print(f'  z={z:7.3f} solid {sum(math.hypot(s[2]-s[0],s[3]-s[1]) for s in sb):7.0f}/{sum(math.hypot(s[2]-s[0],s[3]-s[1]) for s in sh):7.0f} mm; over bridges {tb:6.0f}/{th:6.0f} mm, crossing them: base {100*cb/tb if tb else 0:3.0f}% -> head {100*ch/th if th else 0:3.0f}%')
