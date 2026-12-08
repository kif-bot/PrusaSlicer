#!/usr/bin/env python3
"""Per layer, the length-weighted dominant direction (mod 180 deg) of 'Bridge infill' moves."""
import sys, math, re, collections
def analyse(path, role='Bridge infill'):
    z=None; x=y=None; cur=None; res=collections.OrderedDict()
    for line in open(path, errors='replace'):
        if line.startswith(';Z:'): z=float(line[3:]); continue
        if line.startswith(';TYPE:'): cur=line[6:].strip(); continue
        if not (line.startswith('G1 ') or line.startswith('G0 ')): continue
        m=dict((k,float(v)) for k,v in re.findall(r'([XYE])([-\d.]+)',line.split(';')[0]))
        nx,ny=m.get('X',x),m.get('Y',y)
        if cur==role and 'E' in m and m['E']>0 and x is not None and (nx,ny)!=(x,y):
            dx,dy=nx-x,ny-y; L=math.hypot(dx,dy); a=math.degrees(math.atan2(dy,dx))%180
            res.setdefault(z,collections.Counter())[round(a)%180]+=L
        x,y=nx,ny
    return res
if __name__=='__main__':
    for z,c in analyse(sys.argv[1]).items():
        tot=sum(c.values()); top=c.most_common(2)
        print(f'z={z:.2f} len={tot:.0f} dirs=' + ', '.join(f'{a}deg:{l/tot:.0%}' for a,l in top))
