#!/usr/bin/env python3
"""Write a 20 mm cube as an ASCII STL. Usage: cube.py <file>"""
import sys

v = [(x, y, z) for x in (0, 20) for y in (0, 20) for z in (0, 20)]
faces = [(0, 2, 3), (0, 3, 1), (4, 5, 7), (4, 7, 6), (0, 1, 5), (0, 5, 4),
         (2, 6, 7), (2, 7, 3), (0, 4, 6), (0, 6, 2), (1, 3, 7), (1, 7, 5)]
with open(sys.argv[1], "w") as f:
    f.write("solid cube\n")
    for a, b, c in faces:
        f.write(" facet normal 0 0 0\n  outer loop\n")
        for i in (a, b, c):
            f.write("   vertex %g %g %g\n" % v[i])
        f.write("  endloop\n endfacet\n")
    f.write("endsolid cube\n")
