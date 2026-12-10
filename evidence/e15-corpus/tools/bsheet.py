import sys, re
import matplotlib; matplotlib.use('Agg')
import matplotlib.pyplot as plt
# usage: bsheet.py out.png label1 g1 label2 g2 z
out,l1,g1,l2,g2,z=sys.argv[1:7]; z=float(z)
def segs(path):
    res={}; cz=None; x=y=None; role=None
    for line in open(path):
        if line.startswith(';Z:'): cz=float(line[3:])
        elif line.startswith(';TYPE:'): role=line[6:].strip()
        elif line.startswith('G1') or line.startswith('G0'):
            m=dict((k,float(v)) for k,v in re.findall(r'([XYE])(-?[\d.]+)',line.split(';')[0]))
            nx=m.get('X',x); ny=m.get('Y',y)
            if cz is not None and abs(cz-z)<1e-3 and 'E' in m and m['E']>0 and x is not None:
                res.setdefault(role,[]).append(((x,y),(nx,ny)))
            x,y=nx,ny
    return res
fig,axs=plt.subplots(1,2,figsize=(14,7))
bb=None
data=[segs(g1),segs(g2)]
for d in data:
    for (a,b) in d.get('Bridge infill',[]):
        for p in (a,b):
            bb=[p[0],p[1],p[0],p[1]] if bb is None else [min(bb[0],p[0]),min(bb[1],p[1]),max(bb[2],p[0]),max(bb[3],p[1])]
m=3
for ax,d,l in zip(axs,data,(l1,l2)):
    for role,segl in d.items():
        c='tab:blue' if role=='Bridge infill' else ('0.6' if 'erimeter' in role else '0.85')
        for a,b in segl: ax.plot([a[0],b[0]],[a[1],b[1]],color=c,lw=0.6 if c!='tab:blue' else 0.9)
    ax.set_xlim(bb[0]-m,bb[2]+m); ax.set_ylim(bb[1]-m,bb[3]+m); ax.set_aspect('equal')
    ax.set_title(f'{l} z={z}\nblue: bridge infill, grey: perimeters and other infill',fontsize=9)
plt.tight_layout(); plt.savefig(out,dpi=90)
