"""usage: bdir.py base.gcode head.gcode z  - bridge infill direction (1 degree bins, mod 180) and line lengths"""
import sys,re,math,collections
def run(path,z):
    cz=None;x=y=None;role=None;H=collections.Counter();L=[]
    for line in open(path):
        if line.startswith(';Z:'): cz=float(line[3:])
        elif line.startswith(';TYPE:'): role=line[6:].strip()
        elif line.startswith('G1'):
            m=dict((k,float(v)) for k,v in re.findall(r'([XYE])(-?[\d.]+)',line.split(';')[0]))
            nx=m.get('X',x);ny=m.get('Y',y)
            if cz is not None and abs(cz-z)<1e-3 and role=='Bridge infill' and m.get('E',0)>0 and x is not None:
                l=math.hypot(nx-x,ny-y)
                if l>0:
                    H[int(round(math.degrees(math.atan2(ny-y,nx-x))))%180]+=l
                    if l>1.0: L.append(l)
            x,y=nx,ny
    L.sort(); tot=sum(H.values())
    top=', '.join('%d deg %.0f%%'%(d,100*v/tot) for d,v in H.most_common(6))
    return 'bridge %.0f mm; main directions: %s; lines over 1 mm: %d, mean %.1f, median %.1f mm'%(tot,top,len(L),sum(L)/len(L),L[len(L)//2])
z=float(sys.argv[3])
print('base:',run(sys.argv[1],z)); print('head:',run(sys.argv[2],z))
