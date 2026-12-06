"""Writes an ASCII STL with a grid of separate 5 mm cubes: make_cube.py <file> [<cubes per row>]."""
import sys

def facet(out, a, b, c):
    out.write("facet normal 0 0 0\n outer loop\n")
    for v in (a, b, c):
        out.write("  vertex %g %g %g\n" % v)
    out.write(" endloop\nendfacet\n")

row = int(sys.argv[2]) if len(sys.argv) > 2 else 1
s = 20.0 if row == 1 else 5.0
faces = [(0, 2, 3, 1), (4, 5, 7, 6), (0, 1, 5, 4), (2, 6, 7, 3), (0, 4, 6, 2), (1, 3, 7, 5)]
with open(sys.argv[1], "w") as out:
    out.write("solid cube\n")
    for i in range(row):
        for j in range(row):
            ox, oy = i * (s + 1), j * (s + 1)
            v = [(ox + x, oy + y, z) for z in (0, s) for y in (0, s) for x in (0, s)]
            for a, b, c, d in faces:
                facet(out, v[a], v[b], v[c])
                facet(out, v[a], v[c], v[d])
    out.write("endsolid cube\n")
