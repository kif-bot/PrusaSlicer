"""Writes a 20 mm cube as binary STL, used by the E04 reproducers."""
import struct, sys

def box(s):
    q = [((0,0,0),(0,1,0),(1,1,0),(1,0,0)), ((0,0,1),(1,0,1),(1,1,1),(0,1,1)),
         ((0,0,0),(1,0,0),(1,0,1),(0,0,1)), ((0,1,0),(0,1,1),(1,1,1),(1,1,0)),
         ((0,0,0),(0,0,1),(0,1,1),(0,1,0)), ((1,0,0),(1,1,0),(1,1,1),(1,0,1))]
    p = lambda v: tuple(c * s for c in v)
    tris = []
    for a, b, c, d in q:
        tris += [(p(a), p(b), p(c)), (p(a), p(c), p(d))]
    return tris

def write_stl(path, tris):
    with open(path, "wb") as f:
        f.write(b"synthetic cube".ljust(80, b" "))
        f.write(struct.pack("<I", len(tris)))
        for t in tris:
            f.write(struct.pack("<3f", 0, 0, 0))
            for v in t:
                f.write(struct.pack("<3f", *v))
            f.write(b"\0\0")

for path in sys.argv[1:]:
    write_stl(path, box(20.0))
