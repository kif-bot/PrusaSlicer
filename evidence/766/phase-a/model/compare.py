import sys; sys.argv=['x','0']
import seqsim as s, branches as b, classify, math, statistics as st, random
def ext(h, poly):
    hb=s.box(h); pb=s.box(poly)
    return max(hb[0]-pb[0],hb[1]-pb[1],pb[2]-hb[2],pb[3]-hb[3])
def shapes():
    MM=1000000; out={}
    out['hexagon #766']=s.HEX
    out['regular hexagon 20mm']=[(int(10*MM*math.cos(math.pi/3*k)),int(10*MM*math.sin(math.pi/3*k))) for k in range(6)]
    out['ellipse 60x20 128v']=[(int(30*MM*math.cos(2*math.pi*k/128)),int(10*MM*math.sin(2*math.pi*k/128))) for k in range(128)]
    out['cylinder 30mm 128v']=[(int(15*MM*math.cos(2*math.pi*k/128)),int(15*MM*math.sin(2*math.pi*k/128))) for k in range(128)]
    rr=[]
    for cx,cy,a0 in [(40,10,0),(-40,10,90),(-40,-10,180),(40,-10,270)]:
        for k in range(9):
            a=math.radians(a0+90*k/8); rr.append((int((cx+5*math.cos(a))*MM),int((cy+5*math.sin(a))*MM)))
    out['rounded rect 90x30 r5']=s.ccw(s.hull(rr))
    out['tip 40x4']=[(-20*MM,-2*MM),(20*MM,0),(-20*MM,2*MM)]
    out['tip 40x4 + mid']=[(-20*MM,-2*MM),(0,-1*MM),(20*MM,0),(0,1*MM),(-20*MM,2*MM)]
    out['rect 100x2']=[(-50*MM,-MM),(50*MM,-MM),(50*MM,MM),(-50*MM,MM)]
    return out
rows=[]
for name,p in shapes().items():
    p=s.ccw(p)
    cur,env,dec=s.check_polygon(p); A,n,ov=b.check_A(p)
    rows.append((name, ext(env,p)/1e6, ext(dec,p)/1e6, ext(cur,p)/1e6, ext(A,p)/1e6, s.area2(cur)/s.area2(p), s.area2(A)/s.area2(p), n))
print('%-24s %8s %8s %8s %8s %7s %7s %4s'%('shape','E ext','D ext','cur ext','A ext','cur/A0','A/A0','br'))
for r in rows: print('%-24s %8.3f %8.3f %8.3f %8.3f %7.3f %7.3f %4d'%r)
hs=classify.rand_hulls(int(sys.argv[1]) if len(sys.argv)>1 and sys.argv[1]!='0' else 200)
ratio=[]; grew=0; maxn=0; ovs=0; gm=[]
for p in hs:
    cur,_,_=s.check_polygon(p); A,n,ov=b.check_A(p)
    r=s.area2(A)/s.area2(cur); ratio.append(r); maxn=max(maxn,n); ovs+=ov
    sz=max(s.box(p)[2]-s.box(p)[0],s.box(p)[3]-s.box(p)[1])
    g=(ext(A,p)-ext(cur,p))/sz
    if r>1.0001: grew+=1; gm.append(g)
ratio.sort(); gm.sort()
print('random hulls',len(hs),'A area > current:',grew,'median area ratio of those',st.median([x for x in ratio if x>1.0001] or [1]),'max',ratio[-1],'max branches',maxn,'overflow',ovs)
if gm: print('extension growth / size: median %.4f 90%% %.4f max %.4f'%(st.median(gm),gm[int(.9*len(gm))],gm[-1]))
