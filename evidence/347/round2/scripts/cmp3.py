# Compares the G-code of three builds per case. usage: python3 -B cmp3.py <base dir> <old head dir> <r2 dir>
import os, sys, math
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'scripts'))  # gana.py of round 1
import gana
def load(p):
    if not os.path.exists(p): return None
    polys, _ = gana.parse(p)
    allx = sorted((q['layer'], str(q['type']), tuple((round(x, 3), round(y, 3)) for x, y in q['pts'])) for q in polys)
    brim = sum(gana.length(q) for q in polys if q['type'] == 'Skirt/Brim' and q['layer'] == 0)
    other = [a for a in allx if a[1] != 'Skirt/Brim']
    return allx, other, brim
base, old, new = sys.argv[1:4]
print('| case | base vs r2 | old head vs r2 | Skirt/Brim base / old head / r2 (mm) |')
print('|---|---|---|---|')
for f in sorted(os.listdir(new)):
    if not f.endswith('.gcode'): continue
    c = f[:-6]
    n = load(f'{new}/{f}'); b = load(f'{base}/{f}'); o = load(f'{old}/{f}')
    def rel(x):
        if x is None: return '-'
        if x[0] == n[0]: return 'identical'
        return 'Skirt/Brim only' if x[1] == n[1] else 'OTHER EXTRUSIONS DIFFER'
    fmt = lambda x: '-' if x is None else '%.1f' % x[2]
    print(f'| {c} | {rel(b)} | {rel(o)} | {fmt(b)} / {fmt(o)} / {fmt(n)} |')
