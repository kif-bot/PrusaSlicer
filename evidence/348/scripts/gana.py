"""Small G-code analyser for the E44 triage (text G-code, arcs G2/G3 are sampled into points).
Library + CLI:  python3 -B gana.py <file.gcode> [summary]
Yields extrusion polylines: dict(layer, z, type, obj, pts=[(x,y)...], closed)
"""
import math, re, sys

TOK = re.compile(r'([A-Za-z])(-?\d*\.?\d+)')

def parse(path):
    x = y = z = e = 0.0
    absxy = True; abse = True
    layer = -1; typ = None; obj = None; tool = 0
    polys = []; cur = None
    zs = {}
    last_extruding = False
    with open(path, errors='replace') as f:
        for line in f:
            s = line.strip()
            if not s:
                continue
            if s.startswith(';'):
                if s.startswith(';LAYER_CHANGE'):
                    layer += 1
                elif s.startswith(';Z:'):
                    zs[layer] = float(s[3:])
                elif s.startswith(';TYPE:'):
                    typ = s[6:]
                elif s.startswith('; printing object'):
                    obj = s[len('; printing object'):].strip()
                elif s.startswith('; stop printing object'):
                    obj = None
                continue
            code = s.split(';', 1)[0].strip()
            if not code:
                continue
            w = code.split()
            c = w[0].upper()
            if c == 'G90': absxy = True; abse = True if False else abse
            elif c == 'G91': absxy = False
            elif c == 'M82': abse = True
            elif c == 'M83': abse = False
            elif c == 'G92':
                a = dict((k.upper(), float(v)) for k, v in TOK.findall(code[3:]))
                if 'E' in a: e = a['E']
                continue
            elif re.fullmatch(r'T\d+', c):
                tool = int(c[1:]); continue
            if c in ('G0', 'G1', 'G2', 'G3'):
                a = dict((k.upper(), float(v)) for k, v in TOK.findall(code[len(c):]))
                nx = a.get('X', x) if absxy else x + a.get('X', 0)
                ny = a.get('Y', y) if absxy else y + a.get('Y', 0)
                nz = a.get('Z', z)
                ne = a.get('E', e) if abse else e + a.get('E', 0)
                de = ne - e
                extruding = ('E' in a) and de > 1e-9 and (nx != x or ny != y)
                pts = [(nx, ny)]
                if c in ('G2', 'G3') and ('I' in a or 'J' in a):
                    cx = x + a.get('I', 0); cy = y + a.get('J', 0)
                    r = math.hypot(x - cx, y - cy)
                    a0 = math.atan2(y - cy, x - cx); a1 = math.atan2(ny - cy, nx - cx)
                    if c == 'G2':
                        while a1 >= a0: a1 -= 2 * math.pi
                    else:
                        while a1 <= a0: a1 += 2 * math.pi
                    n = max(2, int(abs(a1 - a0) * r / 0.2))
                    pts = [(cx + r * math.cos(a0 + (a1 - a0) * k / n), cy + r * math.sin(a0 + (a1 - a0) * k / n)) for k in range(1, n + 1)]
                    pts[-1] = (nx, ny)
                if extruding:
                    if cur is None or not last_extruding or cur['type'] != typ or cur['layer'] != layer:
                        cur = dict(layer=layer, z=z if nz == z else nz, type=typ, obj=obj, tool=tool, pts=[(x, y)])
                        polys.append(cur)
                    cur['pts'].extend(pts)
                    last_extruding = True
                else:
                    last_extruding = False
                    cur = None
                x, y, z, e = nx, ny, nz, ne
    for p in polys:
        p['closed'] = len(p['pts']) > 3 and math.hypot(p['pts'][0][0] - p['pts'][-1][0], p['pts'][0][1] - p['pts'][-1][1]) < 0.02
        p['z'] = zs.get(p['layer'], p['z'])
    return polys, zs

def extents(polys):
    xs = [p[0] for q in polys for p in q['pts']]; ys = [p[1] for q in polys for p in q['pts']]
    if not xs: return None
    return (min(xs), min(ys), max(xs), max(ys))

def length(q):
    return sum(math.hypot(b[0] - a[0], b[1] - a[1]) for a, b in zip(q['pts'], q['pts'][1:]))

def summary(path):
    polys, zs = parse(path)
    out = {}
    for q in polys:
        k = (q['layer'], q['type'])
        out.setdefault(k, []).append(q)
    return polys, zs, out

if __name__ == '__main__':
    polys, zs, out = summary(sys.argv[1])
    maxl = int(sys.argv[2]) if len(sys.argv) > 2 else 3
    for (layer, typ), qs in sorted(out.items(), key=lambda kv: (kv[0][0], str(kv[0][1]))):
        if layer > maxl: continue
        ex = extents(qs)
        print('layer %d z=%.3f %-24s paths=%3d closed=%3d len=%8.1f ext=(%.2f,%.2f)-(%.2f,%.2f)' % (
            layer, zs.get(layer, -1), typ, len(qs), sum(q['closed'] for q in qs), sum(length(q) for q in qs), *ex))
