"""Generates isosceles triangle prisms (ASCII STL, 5 mm high, 30 mm legs) with apex angles 20, 30, 45, 60, 90 deg,
to check which corner angle the brim limit still leaves unchanged. usage: python3 -B gencorners.py <out dir>"""
import math, os, sys

def prism(poly, h):
    cx = sum(p[0] for p in poly) / len(poly); cy = sum(p[1] for p in poly) / len(poly)
    t = []
    for i in range(len(poly)):
        a = poly[i]; b = poly[(i + 1) % len(poly)]
        t.append(((cx, cy, 0), (b[0], b[1], 0), (a[0], a[1], 0)))
        t.append(((a[0], a[1], h), (b[0], b[1], h), (cx, cy, h)))
        t.append(((a[0], a[1], 0), (b[0], b[1], 0), (b[0], b[1], h)))
        t.append(((a[0], a[1], 0), (b[0], b[1], h), (a[0], a[1], h)))
    return t

out = sys.argv[1]; os.makedirs(out, exist_ok=True)
for deg in (20, 30, 45, 60, 90):
    a = math.radians(deg) / 2; L = 30.0
    poly = [(0, 0), (L * math.cos(a), -L * math.sin(a)), (L * math.cos(a), L * math.sin(a))]
    with open(os.path.join(out, 'tri%d.stl' % deg), 'w') as f:
        f.write('solid m\n')
        for tri in prism(poly, 5.0):
            f.write('facet normal 0 0 0\nouter loop\n')
            for p in tri: f.write('vertex %.6f %.6f %.6f\n' % p)
            f.write('endloop\nendfacet\n')
        f.write('endsolid m\n')
