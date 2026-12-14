#!/usr/bin/env python3
"""Python port of ClipperUtils::clip_clipper_polygon_with_subject_bbox (#278).

The port follows the C++ loop line by line (3.0 and 2.9.7 are identical). It runs the
reporter's polygon from the upstream issue and a deterministic random sweep, and counts
results with 1 or 2 points (degenerate "polygons"). It also checks, by sampling 40 points
of the box with the non-zero winding rule (the fill rule of the callers), that clipping
never changes what lies inside the box.
Usage: python3 -B clip_bbox_port.py [n_random]
"""
import math, random, sys

def sides(p, mn, mx):
    return (p[0] < mn[0]) * 1 + (p[0] > mx[0]) * 2 + (p[1] < mn[1]) * 8 + (p[1] > mx[1]) * 4

def clip(src, mn, mx):
    out = []
    if len(src) < 3:
        return out
    sp = sides(src[-1], mn, mx); st = sides(src[0], mn, mx)
    for i in range(len(src) - 1):
        sn = sides(src[i + 1], mn, mx)
        if st == 0 or (sp & st & sn) == 0:
            out.append(src[i]); sp = st
        st = sn
    if out:
        sn = sides(out[0], mn, mx)
        if st == 0 or (sp & st & sn) == 0:
            out.append(src[-1])
    return out

REPORTER = [(-5253696,6941803),(-5390322,7004051),(-5529994,7112838),(-5642583,7262245),(-5708854,7426076),
            (-5731772,7600991),(-5710375,7774699),(-5643429,7942791),(-3001108,11534999),(-2782155,11687851),
            (-2602580,11739919),(-2335818,11727897),(-2161635,11659878),(-1955359,11486297),(-1830017,11244692),
            (-1806677,10973499),(-1888105,10716510),(-4515353,7139500),(-4638040,7031082),(-4773007,6958051),
            (-4924657,6915497),(-5069276,6907438)]
BOX = ((-1854941, 7335228), (4734351, 9668157))

def winding(pt, poly):
    w = 0; x, y = pt
    for i in range(len(poly)):
        x1, y1 = poly[i]; x2, y2 = poly[(i + 1) % len(poly)]
        cross = (x2 - x1) * (y - y1) - (x - x1) * (y2 - y1)
        if y1 <= y:
            if y2 > y and cross > 0: w += 1
        elif y2 <= y and cross < 0: w -= 1
    return w

def main():
    n = int(sys.argv[1]) if len(sys.argv) > 1 else 200000
    r = clip(REPORTER, *BOX)
    print(f"reporter polygon ({len(REPORTER)} points): result has {len(r)} point(s): {r}")
    rnd = random.Random(13356)
    hist = {}; bad_area = 0; disjoint_degenerate = 0
    for _ in range(n):
        k = rnd.randint(3, 24)
        cx, cy, rad = rnd.uniform(-10, 10), rnd.uniform(-10, 10), rnd.uniform(0.5, 8)
        angs = sorted(rnd.uniform(0, 2 * math.pi) for _ in range(k))
        poly = [(round((cx + rad * rnd.uniform(0.3, 1) * math.cos(a)) * 1e6), round((cy + rad * rnd.uniform(0.3, 1) * math.sin(a)) * 1e6)) for a in angs]
        x0, y0 = rnd.uniform(-10, 10), rnd.uniform(-10, 10)
        mn = (round(x0 * 1e6), round(y0 * 1e6)); mx = (round((x0 + rnd.uniform(0.2, 8)) * 1e6), round((y0 + rnd.uniform(0.2, 8)) * 1e6))
        out = clip(poly, mn, mx)
        c = len(out) if len(out) < 3 else 3
        hist[c] = hist.get(c, 0) + 1
        kept = out if len(out) >= 3 else []
        s = random.Random(k * 7919 + len(out))
        inside_any = False
        for _ in range(40):
            p = (s.uniform(mn[0], mx[0]), s.uniform(mn[1], mx[1]))
            a = winding(p, poly) != 0
            inside_any |= a
            if a != (bool(kept) and winding(p, kept) != 0):
                bad_area += 1
                break
        if c in (1, 2) and not inside_any:
            disjoint_degenerate += 1
    print(f"random sweep n={n}: results with 0 points {hist.get(0,0)}, 1 point {hist.get(1,0)}, 2 points {hist.get(2,0)}, >=3 points {hist.get(3,0)}")
    print(f"inside/outside differs from the unclipped polygon at a sample point: {bad_area}; "
          f"degenerate results with no sample point inside the polygon: {disjoint_degenerate}")

if __name__ == "__main__":
    main()
