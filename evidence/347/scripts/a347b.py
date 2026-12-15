"""#347 metrics for G-code files (text G-code, arcs sampled by gana.py). Needs shapely:
uvx --with shapely python -B a347b.py <case> <base.gcode> <head.gcode> [...more head files]
Printed footprint = union of all layer-0 extrusions that are not Skirt/Brim, each buffered by 0.2 mm
(half of a 0.4 mm line; the metric is the same for base and head).
Columns: toolpaths identical to base (all non-comment lines and ;TYPE lines equal); Skirt/Brim length on
layer 0; innermost brim path: farthest point from the footprint (stand-off) and its length farther than
1 mm from the footprint; farthest Skirt/Brim point; x/y extents of the layer-0 Skirt/Brim."""
import math, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gana
from shapely.geometry import LineString, Point
from shapely.ops import unary_union

def toolpath_lines(path):
    with open(path, errors='replace') as f:
        return [l for l in (s.strip() for s in f) if l and (not l.startswith(';') or l.startswith(';TYPE:'))]

def metrics(path):
    polys, zs = gana.parse(path)
    l0 = [q for q in polys if q['layer'] == 0 and q['type'] and q['type'] != 'Custom']
    printed = [q for q in l0 if q['type'] != 'Skirt/Brim']
    brim = [q for q in l0 if q['type'] == 'Skirt/Brim' and len(q['pts']) > 1]
    length = sum(gana.length(q) for q in brim)
    if not brim:
        return dict(length=0.0, inner_max=float('nan'), far=0.0, farthest=float('nan'), ext=None)
    fp = unary_union([LineString(q['pts']).buffer(0.2) for q in printed if len(q['pts']) > 1])
    best = None; farthest = 0.0
    for q in brim:
        ds = [fp.distance(Point(p)) for p in q['pts']]
        farthest = max(farthest, max(ds))
        if best is None or min(ds) < best[0]:
            best = (min(ds), max(ds), q['pts'], ds)
    _, mx, pts, ds = best
    far = sum(math.hypot(b[0] - a[0], b[1] - a[1]) for (a, b), d1, d2 in zip(zip(pts, pts[1:]), ds, ds[1:]) if min(d1, d2) > 1.0)
    return dict(length=length, inner_max=mx, far=far, farthest=farthest, ext=gana.extents(brim))

def fmt_ext(e):
    return '-' if e is None else 'x %.2f..%.2f y %.2f..%.2f' % (e[0], e[2], e[1], e[3])

if __name__ == '__main__':
    case, base, heads = sys.argv[1], sys.argv[2], sys.argv[3:]
    bl = toolpath_lines(base); bm = metrics(base)
    print('| %s | base | - | %.1f | %.2f | %.1f | %.2f | %s |' % (case, bm['length'], bm['inner_max'], bm['far'], bm['farthest'], fmt_ext(bm['ext'])))
    for h in heads:
        same = toolpath_lines(h) == bl
        m = bm if same else metrics(h)
        label = os.path.basename(os.path.dirname(h))
        print('| %s | %s | %s | %.1f | %.2f | %.1f | %.2f | %s |' % (case, label, 'identical' if same else 'CHANGED', m['length'], m['inner_max'], m['far'], m['farthest'], fmt_ext(m['ext'])))
