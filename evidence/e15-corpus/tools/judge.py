#!/usr/bin/env python3
"""Per layer with changed bridges: direction, span (length-weighted mean bridge segment length) and the
dominant sparse infill direction of the layer below, for base and head G-code."""
import sys, math, re, collections
def parse(path):
    z=None; x=y=None; cur=None
    br=collections.OrderedDict(); inf={}
    for line in open(path, errors='replace'):
        if line.startswith(';Z:'): z=float(line[3:]); continue
        if line.startswith(';TYPE:'): cur=line[6:].strip(); continue
        if not (line.startswith('G1 ') or line.startswith('G0 ')): continue
        m=dict((k,float(v)) for k,v in re.findall(r'([XYE])([-\d.]+)',line.split(';')[0]))
        nx,ny=m.get('X',x),m.get('Y',y)
        if 'E' in m and m['E']>0 and x is not None and (nx,ny)!=(x,y):
            dx,dy=nx-x,ny-y; L=math.hypot(dx,dy); a=round(math.degrees(math.atan2(dy,dx)))%180
            if cur=='Bridge infill':
                d=br.setdefault(z,[collections.Counter(),0.,0.]); d[0][a]+=L; d[1]+=L; d[2]+=L*L
            elif cur=='Internal infill':
                inf.setdefault(z,collections.Counter())[a]+=L
        x,y=nx,ny
    return br,inf
def dom(c): return c.most_common(1)[0][0]
def diff(a,b): d=abs(a-b)%180; return min(d,180-d)
def tv(x,y):
    f=lambda c:{i:sum(v for k,v in c.items() if (k+5)//10%18==i) for i in range(18)}
    bx,by=f(x),f(y); sx,sy=sum(bx.values()),sum(by.values())
    return 0.5*sum(abs(bx[i]/sx-by[i]/sy) for i in range(18))
def main():
  (ba,bi),(ha,hi)=parse(sys.argv[1]),parse(sys.argv[2])
  zs=sorted(set(ba)|set(ha))
  for z in zs:
      if z not in ba or z not in ha: print(f'  z={z:.2f} only in {"base" if z in ba else "head"}'); continue
      b,h=ba[z],ha[z]
      if diff(dom(b[0]),dom(h[0]))<=10 and tv(b[0],h[0])<=0.25: continue
      below=[k for k in bi if k<z-1e-6]; idir=dom(bi[below[-1]]) if below else None
      rel=lambda d: '' if idir is None else f' x{diff(d,idir):>2}'
      print(f'  z={z:6.2f} len {b[1]:5.0f}/{h[1]:5.0f}  base {dom(b[0]):3}d{rel(dom(b[0]))} span {b[2]/b[1]:5.1f}  -> head {dom(h[0]):3}d{rel(dom(h[0]))} span {h[2]/h[1]:5.1f}  tv={tv(b[0],h[0]):.2f}' + (f'  infill below {idir}d' if idir is not None else ''))

if __name__=='__main__': main()
