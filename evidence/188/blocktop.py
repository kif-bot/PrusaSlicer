# Sum extrusion length per role and Z for 3 < z < 5 (block top region) of the roof_on_block model.
import sys, re, math, collections
for f in sys.argv[1:]:
    z=0; role=None; x=y=None; acc=collections.defaultdict(float)
    for l in open(f, errors='replace'):
        if l.startswith(';Z:'): z=float(l[3:])
        elif l.startswith(';TYPE:'): role=l[6:].strip()
        elif l.startswith('G1') or l.startswith('G0'):
            m=dict(re.findall(r'([XYE])(-?[\d.]+)', l.split(';')[0]))
            nx=float(m['X']) if 'X' in m else x; ny=float(m['Y']) if 'Y' in m else y
            if 'E' in m and float(m['E'])>0 and x is not None and role and 'Support' in role and 3.0<z<5.0:
                acc[(role,round(z,2))]+=math.hypot(nx-x,ny-y)
            x,y=nx,ny
    print(f, {k:round(v) for k,v in sorted(acc.items(), key=lambda t:(t[0][1],t[0][0]))})
