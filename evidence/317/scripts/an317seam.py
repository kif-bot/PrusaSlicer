#!/usr/bin/env python3
"""#317 check: per layer, for each inner Perimeter loop, the distance between its seam (start point) and
the point of that loop nearest to the external perimeter seam of the layer. Open paths (Arachne centre lines,
which end away from their start) have no seam and are skipped. A loop ends a seam gap short of its start, so
the 1 mm closure tolerance keeps every closed loop. Large distance = the seam was
projected far along a corner normal (SeamPlacer project_to_extrusion_loop)."""
import math, os, sys
from collections import Counter
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gcode
def nearest_on_loop(loop, p):
    best = (1e9, None)
    for m in loop:
        ax, ay, bx, by = m.x0, m.y0, m.x1, m.y1
        dx, dy = bx - ax, by - ay
        L2 = dx * dx + dy * dy
        t = 0 if L2 == 0 else max(0, min(1, ((p[0] - ax) * dx + (p[1] - ay) * dy) / L2))
        q = (ax + t * dx, ay + t * dy)
        d = math.hypot(q[0] - p[0], q[1] - p[1])
        if d < best[0]: best = (d, q)
    return best
def main(path, zmin=0.0, zmax=1e9):
    moves = gcode.parse(path)
    layers = {}
    cur = []; prev = None
    def flush():
        if cur and cur[0].layer_z is not None:
            layers.setdefault(cur[0].layer_z, []).append(list(cur))
    for m in moves:
        if gcode.is_extrusion(m) and m.role in ("External perimeter", "Perimeter"):
            if prev is not None and (prev.role != m.role or abs(prev.x1 - m.x0) > 1e-3 or abs(prev.y1 - m.y0) > 1e-3):
                flush(); cur.clear()
            cur.append(m); prev = m
        elif gcode.is_extrusion(m) or math.hypot(m.x1 - m.x0, m.y1 - m.y0) > 1e-6:
            flush(); cur.clear(); prev = None
    flush()
    far = []; n = 0
    for z in sorted(layers):
        if not (zmin < z <= zmax): continue
        loops = layers[z]
        exts = [l for l in loops if l[0].role == "External perimeter"]
        if len(exts) != 1: continue
        es = (exts[0][0].x0, exts[0][0].y0)
        for l in loops:
            if l[0].role != "Perimeter": continue
            if math.hypot(l[-1].x1 - l[0].x0, l[-1].y1 - l[0].y0) > 1.0: continue  # open path (Arachne centre line), no seam
            n += 1
            d_ext, q = nearest_on_loop(l, es)
            s = (l[0].x0, l[0].y0)
            off = math.hypot(s[0] - q[0], s[1] - q[1])
            if off > 3.0:
                far.append((z, round(off, 2), round(d_ext, 2), tuple(round(v, 2) for v in s), tuple(round(v, 2) for v in q), tuple(round(v, 2) for v in es), l[0].lineno))
    print("%s: inner loops checked %d (layers with one external loop), seam > 3 mm from the loop point nearest the external seam: %d on %d layers" % (
        os.path.basename(path), n, len(far), len(set(f[0] for f in far))))
    for f in far[:5] + (["..."] if len(far) > 8 else []) + far[-3:] if len(far) > 8 else far:
        print("   ", f if isinstance(f, str) else "z=%.2f off=%.2f dist_to_ext_seam=%.2f seam=%s nearest=%s ext_seam=%s line %d" % f)
args = [a for a in sys.argv[1:] if a != "-v"]
main(args[0], *(float(a) for a in args[1:]))
