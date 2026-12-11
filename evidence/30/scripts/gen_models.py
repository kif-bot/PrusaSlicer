#!/usr/bin/env python3
"""Write small box models as ASCII STL files at absolute bed positions.

Usage: python3 -B gen_models.py <out_dir>

Writes:
  cube_a.stl, cube_b.stl, cube_c.stl : 10 x 10 x 5 mm boxes for the
      simultaneous (complete_objects=0) runs, close together near the bed center.
  seq_a.stl, seq_b.stl, seq_c.stl : 10 x 10 x 5 mm boxes far apart for the
      sequential (complete_objects=1) runs.
The slicer is run with --dont-arrange so the XY positions are kept.
"""
import os
import sys


def box(x0, y0, sx, sy, sz):
    v = [(x0 + dx * sx, y0 + dy * sy, dz * sz) for dz in (0, 1) for dy in (0, 1) for dx in (0, 1)]
    # vertex index = dz*4 + dy*2 + dx
    quads = [
        (0, 2, 3, 1),  # bottom (z=0), normal -z
        (4, 5, 7, 6),  # top, normal +z
        (0, 1, 5, 4),  # y=0, normal -y
        (2, 6, 7, 3),  # y=1, normal +y
        (0, 4, 6, 2),  # x=0, normal -x
        (1, 3, 7, 5),  # x=1, normal +x
    ]
    tris = []
    for a, b, c, d in quads:
        tris.append((v[a], v[b], v[c]))
        tris.append((v[a], v[c], v[d]))
    return tris


def write_stl(path, name, tris):
    with open(path, "w", encoding="ascii") as f:
        f.write(f"solid {name}\n")
        for t in tris:
            f.write("  facet normal 0 0 0\n    outer loop\n")
            for p in t:
                f.write(f"      vertex {p[0]:.4f} {p[1]:.4f} {p[2]:.4f}\n")
            f.write("    endloop\n  endfacet\n")
        f.write(f"endsolid {name}\n")


def main():
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    simultaneous = {"cube_a": (85, 85), "cube_b": (125, 85), "cube_c": (105, 120)}
    sequential = {"seq_a": (30, 30), "seq_b": (120, 100), "seq_c": (200, 170)}
    for name, (x, y) in {**simultaneous, **sequential}.items():
        write_stl(os.path.join(out, name + ".stl"), name, box(x, y, 10, 10, 5))


if __name__ == "__main__":
    main()
