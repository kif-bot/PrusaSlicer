# zsupport.py TOOLS MASTER.gcode FIX.gcode : per-layer support lengths (mm) where master and fix differ, with the bridge infill of the layers above
import sys, math, collections
sys.path.insert(0, sys.argv[1]); import gcodeparse as gp
def per_z(p):
    d = collections.defaultdict(lambda: collections.defaultdict(float))
    for l in gp.parse(p):
        for r, t, w, x0, y0, x1, y1, e in l['segs']:
            if e: d[round(l['z'], 3)][r] += math.hypot(x1 - x0, y1 - y0)
    return d
m, f = per_z(sys.argv[2]), per_z(sys.argv[3])
zs = sorted(set(m) | set(f)); rows = []
for z in zs:
    dm = m[z]['Support material'] + m[z]['Support material interface']; df = f[z]['Support material'] + f[z]['Support material interface']
    if abs(df - dm) > 0.5: rows.append((z, dm, df))
print(f'  {len(rows)} layers differ, z {rows[0][0] if rows else "-"}..{rows[-1][0] if rows else "-"}')
for z, dm, df in sorted(rows, key=lambda r: -abs(r[2] - r[1]))[:6]:
    above = [zz for zz in zs if z < zz <= z + 1.0 and f[zz]['Bridge infill'] > 0]
    print(f'  z={z}: support master {dm:.1f} fix {df:.1f}; bridge infill above at z {above[:3]} ({[round(f[zz]["Bridge infill"],1) for zz in above[:3]]} mm)')
