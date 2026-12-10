# Total extrusion length per support role and the Z of the first support interface layer: roletot.py file...
import sys,re,math,collections
for f in sys.argv[1:]:
    z=0;role=None;x=y=None;acc=collections.defaultdict(float);zs=collections.defaultdict(set)
    for l in open(f,errors='replace'):
        if l.startswith(';Z:'): z=float(l[3:])
        elif l.startswith(';TYPE:'): role=l[6:].strip()
        elif l[:3] in('G1 ','G0 '):
            m=dict(re.findall(r'([XYE])(-?[\d.]+)',l.split(';')[0]))
            nx=float(m.get('X',x or 0));ny=float(m.get('Y',y or 0))
            if 'E' in m and float(m['E'])>0 and x is not None and role and 'Support' in role: acc[role]+=math.hypot(nx-x,ny-y); zs[role].add(z)
            x,y=nx,ny
    print(f, {k:(round(v),len(zs[k])) for k,v in sorted(acc.items())})
