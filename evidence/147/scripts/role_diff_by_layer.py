# Per-role extrusion length (mm) of G-code files, master (base) vs fix (head).
# usage: role_diff_by_layer.py <base-dir> <head-dir> [z_of_interest]
# Arc fitting is disabled in the slices, so only G0/G1 moves exist; a G2/G3 aborts.
import sys, os, re, math, collections
def lengths(path):
    tot = collections.Counter(); per_layer = collections.defaultdict(collections.Counter)
    x = y = z = 0.0; e = 0.0; rel = False; role = '?'
    for ln in open(path):
        if ln.startswith(';TYPE:'): role = ln[6:].strip(); continue
        if ln.startswith('M83'): rel = True
        elif ln.startswith('M82'): rel = False
        if ln.startswith(('G2 ', 'G3 ')): sys.exit('arc in ' + path)
        if not ln.startswith(('G1 ', 'G0 ')): continue
        d = dict((k, float(v)) for k, v in re.findall(r'([XYZE])(-?[\d.]+)', ln.split(';')[0]))
        nx, ny = d.get('X', x), d.get('Y', y); z = d.get('Z', z)
        de = d.get('E', 0.0) if rel else d.get('E', e) - e
        if not rel and 'E' in d: e = d['E']
        if de > 0:
            L = math.hypot(nx - x, ny - y)
            tot[role] += L; per_layer[round(z, 2)][role] += L
        x, y = nx, ny
    return tot, per_layer
base, head = sys.argv[1], sys.argv[2]
zi = float(sys.argv[3]) if len(sys.argv) > 3 else None
for f in sorted(os.listdir(base)):
    if not f.endswith('.gcode'): continue
    tb, lb = lengths(os.path.join(base, f)); th, lh = lengths(os.path.join(head, f))
    roles = sorted(set(tb) | set(th))
    changed = [r for r in roles if abs(tb[r] - th[r]) > 0.05]
    print(f"{f}: {'identical per role' if not changed else 'CHANGED'}")
    for r in changed:
        print(f"    {r:28s} base {tb[r]:10.2f}  head {th[r]:10.2f}  diff {th[r]-tb[r]:+9.2f}")
    if changed:
        zs = [z for z in sorted(set(lb) | set(lh)) if any(abs(lb[z][r] - lh[z][r]) > 0.05 for r in changed)]
        print(f"    layers with a difference: {len(zs)}: {zs[:12]}{' ...' if len(zs) > 12 else ''}")
    if zi is not None and f.startswith('duck'):
        print(f"    z {zi}: Top solid infill base {lb[zi]['Top solid infill']:.3f}  head {lh[zi]['Top solid infill']:.3f}")
