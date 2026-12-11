# roles.py TOOLS MASTER.gcode FIX.gcode : extrusion length per role (mm, arcs as chords), master, fix, difference
import sys, math, collections
sys.path.insert(0, sys.argv[1]); import gcodeparse as gp
def roles(p):
    d = collections.defaultdict(float)
    for l in gp.parse(p):
        for r, t, w, x0, y0, x1, y1, e in l['segs']:
            if e: d[r] += math.hypot(x1 - x0, y1 - y0)
    return d
m, f = roles(sys.argv[2]), roles(sys.argv[3])
for r in sorted(set(m) | set(f)):
    dm, df = m.get(r, 0.0), f.get(r, 0.0)
    if abs(df - dm) > 0.05 or 'Support' in r:
        print(f'  {r:32s} master {dm:10.1f}  fix {df:10.1f}  diff {df - dm:+9.1f}')
