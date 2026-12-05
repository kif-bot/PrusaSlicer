"""Writes the self-made box models used by the #82 evidence (binary STL)."""
import struct
import sys


def box(path, sx, sy, sz, ox=0.0, oy=0.0):
    v = [(ox + x, oy + y, z) for x in (0, sx) for y in (0, sy) for z in (0, sz)]
    idx = lambda x, y, z: x * 4 + y * 2 + z
    quads = [
        (idx(0, 0, 0), idx(0, 1, 0), idx(1, 1, 0), idx(1, 0, 0)),  # bottom
        (idx(0, 0, 1), idx(1, 0, 1), idx(1, 1, 1), idx(0, 1, 1)),  # top
        (idx(0, 0, 0), idx(1, 0, 0), idx(1, 0, 1), idx(0, 0, 1)),  # front
        (idx(0, 1, 0), idx(0, 1, 1), idx(1, 1, 1), idx(1, 1, 0)),  # back
        (idx(0, 0, 0), idx(0, 0, 1), idx(0, 1, 1), idx(0, 1, 0)),  # left
        (idx(1, 0, 0), idx(1, 1, 0), idx(1, 1, 1), idx(1, 0, 1)),  # right
    ]
    tris = []
    for a, b, c, d in quads:
        tris += [(a, b, c), (a, c, d)]
    with open(path, "wb") as f:
        f.write(b"\0" * 80)
        f.write(struct.pack("<I", len(tris)))
        for t in tris:
            f.write(struct.pack("<3f", 0, 0, 0))
            for i in t:
                f.write(struct.pack("<3f", *v[i]))
            f.write(b"\0\0")


out = sys.argv[1]
box(f"{out}/plate_200x90.stl", 200, 90, 3)
box(f"{out}/cube_inside.stl", 20, 20, 10, 115, 95)
box(f"{out}/cube_outside.stl", 20, 20, 10, 400, 95)
box(f"{out}/bar_280x5.stl", 280, 5, 2)
box(f"{out}/cube_a.stl", 20, 20, 10)
box(f"{out}/cube_b.stl", 20, 20, 10)
