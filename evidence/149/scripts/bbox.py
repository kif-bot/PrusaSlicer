# bbox.py TOOLS GCODE Z : bounding box (x0,x1,y0,y1) of the bridge infill at layer Z, 3 mm margin
import sys; sys.path.insert(0, sys.argv[1]); import gcodeparse as gp
z = float(sys.argv[3]); xs = []; ys = []
for l in gp.layer_at(gp.parse(sys.argv[2]), z):
    for r, t, w, x0, y0, x1, y1, e in l['segs']:
        if e and r == 'Bridge infill': xs += [x0, x1]; ys += [y0, y1]
print(f'{min(xs)-3:.1f},{max(xs)+3:.1f},{min(ys)-3:.1f},{max(ys)+3:.1f}')
