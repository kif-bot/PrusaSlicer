# Per-role extrusion length (mm) of every G-code file in two directories, master vs fix.
# usage: role_table.py <master-dir> <fix-dir>. Arc fitting must be off (G2/G3 abort).
import sys, os, re, math, collections
def lengths(path):
    tot = collections.Counter(); x = y = 0.0; e = 0.0; rel = False; role = '?'
    for ln in open(path):
        if ln.startswith(';TYPE:'): role = ln[6:].strip(); continue
        if ln.startswith('M83'): rel = True
        elif ln.startswith('M82'): rel = False
        if ln.startswith(('G2 ', 'G3 ')): sys.exit('arc in ' + path)
        if not ln.startswith(('G1 ', 'G0 ')): continue
        d = dict((k, float(v)) for k, v in re.findall(r'([XYE])(-?[\d.]+)', ln.split(';')[0]))
        nx, ny = d.get('X', x), d.get('Y', y)
        de = d.get('E', 0.0) if rel else d.get('E', e) - e
        if not rel and 'E' in d: e = d['E']
        if de > 0: tot[role] += math.hypot(nx - x, ny - y)
        x, y = nx, ny
    return tot
a, b = sys.argv[1], sys.argv[2]
for f in sorted(x for x in os.listdir(a) if x.endswith('.gcode')):
    ta, tb = lengths(os.path.join(a, f)), lengths(os.path.join(b, f))
    print(f"## {f[:-6]}")
    print(f"{'role':30s} {'master':>12s} {'fix':>12s} {'diff':>9s}")
    for r in sorted(set(ta) | set(tb)):
        d = tb[r] - ta[r]
        print(f"{r:30s} {ta[r]:12.2f} {tb[r]:12.2f} {d:+9.2f}{'  <--' if abs(d) > 0.005 else ''}")
    print()
