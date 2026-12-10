import sys,re,math
def run(path,z):
    cz=None;x=y=None;role=None;L=[]
    for line in open(path):
        if line.startswith(';Z:'): cz=float(line[3:])
        elif line.startswith(';TYPE:'): role=line[6:].strip()
        elif line.startswith('G1'):
            m=dict((k,float(v)) for k,v in re.findall(r'([XYE])(-?[\d.]+)',line.split(';')[0]))
            nx=m.get('X',x);ny=m.get('Y',y)
            if cz is not None and abs(cz-z)<1e-3 and role=='Bridge infill' and m.get('E',0)>0 and x is not None:
                L.append(math.hypot(nx-x,ny-y))
            x,y=nx,ny
    L=[l for l in L if l>1.0]
    L.sort()
    return len(L), sum(L)/len(L), L[len(L)//2], L[int(len(L)*0.9)]
z=float(sys.argv[3])
for p in sys.argv[1:3]: print(p.split('/')[0], "lines>1mm %d mean %.1f median %.1f p90 %.1f"%run(p,z))
