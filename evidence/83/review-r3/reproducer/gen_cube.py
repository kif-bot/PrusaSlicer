"""Writes a 20 mm cube as a binary STL (the model used by the E03 reproducers)."""
import struct, sys

def box(s):
    p = lambda x, y, z: (x * s, y * s, z * s)
    q = [((0,0,0),(0,1,0),(1,1,0),(1,0,0)), ((0,0,1),(1,0,1),(1,1,1),(0,1,1)),
         ((0,0,0),(1,0,0),(1,0,1),(0,0,1)), ((0,1,0),(0,1,1),(1,1,1),(1,1,0)),
         ((0,0,0),(0,0,1),(0,1,1),(0,1,0)), ((1,0,0),(1,1,0),(1,1,1),(1,0,1))]
    tris = []
    for a, b, c, d in q:
        tris += [(p(*a), p(*b), p(*c)), (p(*a), p(*c), p(*d))]
    return tris

tris = box(20.0)
with open(sys.argv[1], "wb") as f:
    f.write(b"synthetic".ljust(80, b" "))
    f.write(struct.pack("<I", len(tris)))
    for t in tris:
        f.write(struct.pack("<3f", 0, 0, 0))
        for v in t:
            f.write(struct.pack("<3f", *v))
        f.write(b"\0\0")
