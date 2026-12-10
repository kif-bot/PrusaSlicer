import sys,collections,re
def layers(p):
    z=None;out=collections.defaultdict(lambda: collections.defaultdict(float));role=None;x=y=None
    for l in open(p,errors='replace'):
        if l.startswith(';Z:'): z=l[3:].strip();continue
        if l.startswith(';TYPE:'): role=l[6:].strip();continue
        if l.startswith('G1'):
            m=dict(re.findall(r'([XYE])([-\d.]+)',l.split(';')[0]))
            nx=float(m.get('X',x if x is not None else 0)); ny=float(m.get('Y',y if y is not None else 0))
            if 'E' in m and float(m['E'])>0 and x is not None: out[z][role]+=((nx-x)**2+(ny-y)**2)**.5
            x,y=nx,ny
    return out
a=layers(sys.argv[1]);b=layers(sys.argv[2])
for z in sorted((set(a)|set(b))-{None},key=lambda s:float(s)):
    d={r:(round(a[z].get(r,0)),round(b[z].get(r,0))) for r in set(a[z])|set(b[z]) if abs(a[z].get(r,0)-b[z].get(r,0))>0.5}
    if d: print(' z',z,d)
