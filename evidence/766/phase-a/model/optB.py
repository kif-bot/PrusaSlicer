import sys; sys.argv=['x','0']
import seqsim as s, classify, compare_shapes as cs, statistics as st, math, random
def outside(outer,poly):
    m=0
    for p in poly:
        if s.contains(outer,p): continue
        m=max(m,max(-s.cross(outer[i],outer[(i+1)%len(outer)],p)/math.dist(outer[i],outer[(i+1)%len(outer)]) for i in range(len(outer))))
    return m
def arrange_proxy(p, target):
    # decimation of p grown about its box center until it contains target (non-truncated model of extra safety)
    S=s.dp_closed(s.ccw(list(p)),s.T)
    if len(S)<4: return s.hull_or_box(target)
    b=s.box(p); cx,cy=s.cdiv2(b[0]+b[2]),s.cdiv2(b[1]+b[3]); d=S
    for g in range(1000):
        if not s.can_grow(cx,cy,b,d): return s.hull_or_box(target)
        d=s.grow(cx,cy,d)
        if all(s.contains(d,q) for q in target): return d
    return s.hull_or_box(target)
import branches as b
print('%-24s %9s %9s %9s | %8s %8s %8s'%('shape','chk cur','chk A','chk B','arr cur','arr A','arr B'))
for name,p in cs.shapes().items():
    p=s.ccw(p); cur,env,dec=s.check_polygon(p); A,_,_=b.check_A(p)
    a0=s.area2(p)
    print('%-24s %9.3f %9.3f %9.3f | %8.3f %8.3f %8.3f   D outside E by %.3f mm'%(name,s.area2(cur)/a0,s.area2(A)/a0,s.area2(env)/a0,
        s.area2(arrange_proxy(p,cur))/a0,s.area2(arrange_proxy(p,A))/a0,s.area2(arrange_proxy(p,env))/a0, outside(env,dec)/1e6))
hs=classify.rand_hulls(200); out=[]; rng=random.Random(5); sb=[]
for p in hs:
    env=s.envelope(s.T,p); dec=s.decimate(p); o=outside(env,dec)
    if o>0: out.append(o/1e6)
    m=0
    for k in range(4): m=max(m,s.hausdorff_support(env,s.envelope(s.T,s.noisy(p,rng,1))))
    sb.append(m/1e6)
out.sort()
print('B: random hulls %d, 2.9.7 polygon beyond envelope: %d, by median %.3f mm, 90%% %.3f, max %.3f'%(len(hs),len(out),st.median(out),out[int(.9*len(out))],out[-1]))
print('B: spread of the envelope under 1-unit noise: max %.6f mm'%max(sb))
