import math, seqsim as s
def dp_branches(poly, tol, eps, cap=256):
    pts=list(poly)+[poly[0]]
    results=set(); overflow=[False]
    def dist(i,a,f):
        p=pts[i]; vx,vy=f[0]-a[0],f[1]-a[1]; l2=vx*vx+vy*vy; ax,ay=p[0]-a[0],p[1]-a[1]
        if l2==0: return math.hypot(ax,ay)
        t=min(max((ax*vx+ay*vy)/l2,0),1); return math.hypot(ax-t*vx,ay-t*vy)
    def run(anchor,stack,out):
        while True:
            if len(results)>=cap: overflow[0]=True; return
            floater=stack[-1]
            a,f=pts[anchor],pts[floater]
            if anchor+1==floater: opts=['take']
            else:
                ds=[(dist(i,a,f),i) for i in range(anchor+1,floater)]
                dmax=max(d for d,_ in ds)
                opts=[]
                if dmax<=tol+eps: opts.append('take')
                if dmax>tol-eps:
                    for d,i in ds:
                        if d>=dmax-eps and d>tol-eps: opts.append(i)
            if len(opts)>1:
                for o in opts[1:]:
                    if o=='take': run(floater,stack[:-1],out+[floater]) if len(stack)>1 else results.add(tuple(out+[floater]))
                    else: run(anchor,stack+[o],list(out))
            o=opts[0]
            if o=='take':
                out=out+[floater]; anchor=floater; stack=stack[:-1]
                if not stack: results.add(tuple(out)); return
            else:
                stack=stack+[o]
    run(0,[len(pts)-1],[0])
    return [ [pts[i] for i in r[:-1]] for r in results], overflow[0]

def decimate_S(poly, S):
    b=s.box(poly); cx,cy=s.cdiv2(b[0]+b[2]),s.cdiv2(b[1]+b[3])
    dec=list(S)
    if len(dec)>=4:
        ok=False; g=0
        while g<s.MAXG and not ok:
            if not s.can_grow(cx,cy,b,dec): break
            nxt=s.grow(cx,cy,dec); g+=1; ok=all(s.contains(nxt,p) for p in poly); dec=nxt
        if not ok: dec=s.hull_or_box(poly)
        else:
            # one more step as the k+1 alternative (cheap safety for growth boundary)
            pass
        return dec
    return [(b[0],b[1]),(b[2],b[1]),(b[2],b[3]),(b[0],b[3])]

def check_A(poly, tol=s.T, eps=100, cap=256):
    env=s.envelope(tol,poly)
    Ss,ov=dp_branches(s.ccw(list(poly)),tol,eps,cap)
    pts=list(env)+list(s.decimate(poly,tol))
    for S in Ss: pts+=decimate_S(poly,S)
    return s.hull_or_box(pts), len(Ss), ov
