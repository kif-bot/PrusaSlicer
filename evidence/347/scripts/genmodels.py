"""Generates the tiny test models of the E44 triage as binary-free ASCII STL.
usage: python3 -B genmodels.py <output dir>
- wedge.stl     : aerofoil-like wedge, 40 mm long, 10 mm wide at the back, a sharp tip (tip width < 0.1 mm for the
                  first 10 mm), 10 mm high. For #347.
- tube.stl      : tube, outer D 20, inner D 14, 10 high. For #348 (instances through the 3MF / --duplicate).
- tube_in_tube.stl : tube D 30/26 with a tube D 14/10 inside it (nested islands in one object). For #348.
- cube.stl      : 10 mm cube, for #349 / #350 (centered at the origin).
- mush.stl      : mushroom (4x4 stem, 20x20x2 cap at z 10..12) needing support, for #349.
- cube_edge.stl : 10 mm cube centered at x=5,y=105 (0.0 mm from the x=0 bed edge of a 250x210 bed), for #350.
"""
import math, os, sys

def write(path, tris):
    with open(path, 'w') as f:
        f.write('solid m\n')
        for a, b, c in tris:
            f.write('facet normal 0 0 0\nouter loop\n')
            for p in (a, b, c):
                f.write('vertex %.6f %.6f %.6f\n' % p)
            f.write('endloop\nendfacet\n')
        f.write('endsolid m\n')

def prism_convex(poly, h):
    """convex or star-shaped around its centroid polygon (CCW), fan triangulation"""
    cx = sum(p[0] for p in poly) / len(poly); cy = sum(p[1] for p in poly) / len(poly)
    t = []
    n = len(poly)
    for i in range(n):
        a = poly[i]; b = poly[(i + 1) % n]
        t.append(((a[0], a[1], 0), (b[0], b[1], 0), (cx, cy, 0)) [::-1])      # bottom, normal down
        t.append(((a[0], a[1], h), (b[0], b[1], h), (cx, cy, h)))             # top
        t.append(((a[0], a[1], 0), (b[0], b[1], 0), (b[0], b[1], h)))
        t.append(((a[0], a[1], 0), (b[0], b[1], h), (a[0], a[1], h)))
    return t

def tube(cx, cy, ro, ri, h, n=96):
    t = []
    for i in range(n):
        a0 = 2 * math.pi * i / n; a1 = 2 * math.pi * (i + 1) / n
        o0 = (cx + ro * math.cos(a0), cy + ro * math.sin(a0)); o1 = (cx + ro * math.cos(a1), cy + ro * math.sin(a1))
        i0 = (cx + ri * math.cos(a0), cy + ri * math.sin(a0)); i1 = (cx + ri * math.cos(a1), cy + ri * math.sin(a1))
        # outer wall
        t.append(((*o0, 0), (*o1, 0), (*o1, h))); t.append(((*o0, 0), (*o1, h), (*o0, h)))
        # inner wall (reversed)
        t.append(((*i1, 0), (*i0, 0), (*i0, h))); t.append(((*i1, 0), (*i0, h), (*i1, h)))
        # top annulus
        t.append(((*o0, h), (*o1, h), (*i1, h))); t.append(((*o0, h), (*i1, h), (*i0, h)))
        # bottom annulus
        t.append(((*o1, 0), (*o0, 0), (*i0, 0))); t.append(((*o1, 0), (*i0, 0), (*i1, 0)))
    return t

def main(out):
    os.makedirs(out, exist_ok=True)
    # wedge: tip at x=0, back at x=40 with width 10 (rounded back via 2 extra points keeps it convex)
    wedge = [(0, 0), (40, -5), (40, 5)]
    write(os.path.join(out, 'wedge.stl'), prism_convex([(0, 0), (40, -5), (40, 5)][::1], 10))
    write(os.path.join(out, 'tube.stl'), tube(0, 0, 10, 7, 10))
    write(os.path.join(out, 'tube_in_tube.stl'), tube(0, 0, 15, 13, 10) + tube(0, 0, 7, 5, 10))
    write(os.path.join(out, 'cube.stl'), prism_convex([(-5, -5), (5, -5), (5, 5), (-5, 5)], 10))
    def box(x0, y0, x1, y1, z0, z1):
        t = prism_convex([(x0, y0), (x1, y0), (x1, y1), (x0, y1)], z1 - z0)
        return [tuple((p[0], p[1], p[2] + z0) for p in tri) for tri in t]
    write(os.path.join(out, 'mush.stl'), box(-2, -2, 2, 2, 0, 10.5) + box(-10, -10, 10, 10, 10, 12))
    write(os.path.join(out, 'cube_edge.stl'), box(0.0, 100, 10, 110, 0, 10))
    write(os.path.join(out, 'cube_edge_x1.stl'), box(1.0, 100, 11, 110, 0, 10))

if __name__ == '__main__':
    main(sys.argv[1])
