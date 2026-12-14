import seqsim as s, math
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
