import seqsim as s, random, math, collections, sys
MM=1000000
rng=random.Random(98)
def rand_hulls(n):
    out=[]
    for i in range(n):
        w=1+299*rng.random(); h=1+299*rng.random(); ox=300*rng.random()-150; oy=300*rng.random()-150
        pts=[]
        if i%2==0:
            for j in range(3+int(37*rng.random())):
                pts.append((int((ox+w*(rng.random()-.5))*MM),int((oy+h*(rng.random()-.5))*MM)))
        else:
            nv=5+int(124*rng.random()); rot=2*math.pi*rng.random()
            for j in range(nv):
                a=rot+2*math.pi*j/nv
                pts.append((int((ox+w/2*math.cos(a))*MM),int((oy+h/2*math.sin(a))*MM)))
        hh=s.hull(pts)
        if len(hh)>=3: out.append(s.ccw(hh))
    return out
amp=int(sys.argv[2]) if len(sys.argv)>2 else 100
N=int(sys.argv[1]) if len(sys.argv)>1 else 300
nrng=random.Random(707)
cls=collections.Counter(); tot=0; jumpy=0
def outside(outer,poly):
    m=0
    for p in poly:
        if s.contains(outer,p): continue
        d=min(abs(s.cross(outer[i],outer[(i+1)%len(outer)],p))/math.dist(outer[i],outer[(i+1)%len(outer)]) for i in range(len(outer)) if s.cross(outer[i],outer[(i+1)%len(outer)],p)<0)
        m=max(m,d)
    return m
for hl in rand_hulls(N):
    env=s.envelope(s.T,hl); d0,i0=s.decimate(hl,with_info=True); chk=s.hull_or_box(env+d0)
    S0=s.dp_closed(s.ccw(hl),s.T)
    for k in range(4):
        n=s.noisy(hl,nrng,amp); tot+=1
        d1,i1=s.decimate(n,with_info=True)
        o=outside(chk,d1)
        if o>1.5*amp+4:
            jumpy+=1
            S1=s.dp_closed(s.ccw(n),s.T)
            idx0=[hl.index(p) for p in S0]; 
            idx1=[n.index(p) for p in S1]
            if idx0!=idx1: c='dp'
            elif i0['fallback']!=i1['fallback']: c='fallback:%s->%s'%(i0['fallback'],i1['fallback'])
            elif i0['growths']!=i1['growths']: c='growth k %d->%d'%(min(i0['growths'],1000),i1['growths'])
            else: c='other'
            cls[c.split(' ')[0] if c.startswith('growth') else c]+=1
print('amp',amp,'tot',tot,'jumpy',jumpy,cls)
