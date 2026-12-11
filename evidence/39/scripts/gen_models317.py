#!/usr/bin/env python3
"""#317 extra containers: rounded-corner open boxes 100x80, wall W, floor 2 mm, corner radius R."""
import math, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gen_models import Mesh, write_stl, ear_clip


def rrect(sx, sy, r, n=12):
    pts = []
    for cx, cy, a0 in ((sx / 2 - r, -sy / 2 + r, -90), (sx / 2 - r, sy / 2 - r, 0), (-sx / 2 + r, sy / 2 - r, 90), (-sx / 2 + r, -sy / 2 + r, 180)):
        for i in range(n + 1):
            a = math.radians(a0 + 90 * i / n)
            pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    return pts


def open_container(outer, inner, h, floor):
    m = Mesh()
    n = len(outer)
    O = [m.vert((x, y, 0)) for x, y in outer]
    OT = [m.vert((x, y, h)) for x, y in outer]
    IT = [m.vert((x, y, h)) for x, y in inner]
    IB = [m.vert((x, y, floor)) for x, y in inner]
    for a, b, c in ear_clip(outer):
        m.tri(O[a], O[c], O[b])
    for a, b, c in ear_clip(inner):
        m.tri(IB[a], IB[b], IB[c])
    for i in range(n):
        j = (i + 1) % n
        m.quad(O[i], O[j], OT[j], OT[i])
        m.quad(OT[i], OT[j], IT[j], IT[i])
        m.quad(IT[i], IT[j], IB[j], IB[i])
    return m


out = sys.argv[1]
for r in (3, 6):
    for w in (2.0,):
        for h in (20, 25, 30, 35, 40, 50):
            write_stl(open_container(rrect(100, 80, r), rrect(100 - 2 * w, 80 - 2 * w, r - w), h, 2.0),
                      os.path.join(out, "rbox_r%d_h%d.stl" % (r, h)))
