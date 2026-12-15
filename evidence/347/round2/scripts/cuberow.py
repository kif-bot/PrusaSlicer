# Brim of the ordinary models per factor against the factor 1000 run. usage: python3 -B cuberow.py <results dir> <factor dirs...>
import os, sys, math, hashlib
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'scripts'))  # gana.py of round 1
import gana
R = sys.argv[1]
cases = ['cube-brim','cube-brim-classic','cube-brim-skirt','cube-nobrim-skirt','cube-x3','mush-support','tt-inner','tt-inner-classic','tt-inner-x2','duplo-n3','oo-n2','duplo-n1-classic']
def brim(path):
    polys, _ = gana.parse(path)
    L = 0.0; n = 0
    sig = []
    for p in polys:
        if p['type'] == 'Skirt/Brim':
            n += 1
            pts = p['pts']
            L += sum(math.dist(a, b) for a, b in zip(pts, pts[1:]))
            sig.append(tuple((round(x, 3), round(y, 3)) for x, y in pts))
    return L, n, hashlib.sha1(repr(sig).encode()).hexdigest()
print('| case | ' + ' | '.join(sys.argv[2:]) + ' |')
print('|---' * (len(sys.argv) - 1) + '|')
for c in cases:
    ref = brim(f'{R}/k1000/{c}.gcode')
    row = []
    for k in sys.argv[2:]:
        b = brim(f'{R}/{k}/{c}.gcode')
        row.append('same' if b[2] == ref[2] else f'changed ({b[0]-ref[0]:+.1f} mm brim)')
    print(f'| {c} | ' + ' | '.join(row) + ' |')
