import math
def dp_margins(poly, tol):
    """Replicates dp_closed; returns list of (kind, margin) along the actual path. distances in units."""
    pts=list(poly)+[poly[0]]
    res=[]
    anchor, floater=0,len(pts)-1; stack=[floater]
    while True:
        a,f=pts[anchor],pts[floater]
        if anchor+1==floater: take=True
        else:
            vx,vy=f[0]-a[0],f[1]-a[1]; l2=vx*vx+vy*vy
            ds=[]
            for i in range(anchor+1,floater):
                p=pts[i]; ax,ay=p[0]-a[0],p[1]-a[1]
                if l2==0: d=math.hypot(ax,ay)
                else:
                    t=(ax*vx+ay*vy)/l2
                    t=min(max(t,0),1)
                    d=math.hypot(ax-t*vx,ay-t*vy)
                ds.append((d,i))
            dmax,fi=max(ds,key=lambda x:(x[0],-x[1]))
            second=max([d for d,i in ds if i!=fi],default=-1e18)
            res.append(('tie',dmax-second, l2==0))
            res.append(('thr',abs(dmax-tol), l2==0))
            take=dmax<=tol
        if take:
            anchor=floater; stack.pop()
            if not stack: break
            floater=stack[-1]
        else:
            floater=fi; stack.append(fi)
    return res
