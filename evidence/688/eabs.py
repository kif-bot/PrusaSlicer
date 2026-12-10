import sys,re
# Absolute E with firmware retraction: G10/G11 keep the E position. Sums the extruded length and counts backward extruding moves.
for p in sys.argv[1:]:
    e=0.;tot=0.;back=0;lines=0;fw=0
    rel=False
    for l in open(p):
        l=l.split(';')[0].strip()
        if not l: continue
        w=l.split(); c=w[0]
        if c=='M83': rel=True
        if c=='M82': rel=False
        if c=='G92':
            for t in w[1:]:
                if t[0]=='E': e=float(t[1:])
        elif c in ('G1','G0','G2','G3'):
            ev=[float(t[1:]) for t in w[1:] if t[0]=='E']
            xy=any(t[0] in 'XY' for t in w[1:])
            if ev:
                d=ev[0] if rel else ev[0]-e
                e=e+d if rel else ev[0]
                if xy:
                    lines+=1
                    if d<0: back+=1
                tot+=d
        elif c in ('G10','G11'): fw+=1
    print(p.split('/')[-2]+'/'+p.split('/')[-1], 'net_E=%.4f'%tot, 'xy_extrusions=%d'%lines, 'backward=%d'%back, 'G10+G11=%d'%fw)
