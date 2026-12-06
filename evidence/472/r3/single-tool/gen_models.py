"""Writes the models of the single tool G-code comparison as binary STL files."""
import struct, sys

def write(path, tris):
    with open(path, "wb") as f:
        f.write(b"synthetic".ljust(80, b" "))
        f.write(struct.pack("<I", len(tris)))
        for t in tris:
            f.write(struct.pack("<3f", 0, 0, 0))
            for v in t:
                f.write(struct.pack("<3f", *v))
            f.write(b"\0\0")

def box(sx, sy, sz):
    p = lambda x, y, z: (x * sx, y * sy, z * sz)
    q = [((0,0,0),(0,1,0),(1,1,0),(1,0,0)), ((0,0,1),(1,0,1),(1,1,1),(0,1,1)),
         ((0,0,0),(1,0,0),(1,0,1),(0,0,1)), ((0,1,0),(0,1,1),(1,1,1),(1,1,0)),
         ((0,0,0),(0,0,1),(0,1,1),(0,1,0)), ((1,0,0),(1,1,0),(1,1,1),(1,0,1))]
    tris = []
    for a, b, c, d in q:
        tris += [(p(*a), p(*b), p(*c)), (p(*a), p(*c), p(*d))]
    return tris

def pyramid(size, height):
    apex = (size / 2, size / 2, height)
    b = [(0, 0, 0), (size, 0, 0), (size, size, 0), (0, size, 0)]
    tris = [(b[0], b[2], b[1]), (b[0], b[3], b[2])]
    for i in range(4):
        tris.append((b[i], b[(i + 1) % 4], apex))
    return tris

out = sys.argv[1]
write(out + "/cube.stl", box(20, 20, 10))
write(out + "/small_cube.stl", box(10, 10, 5))
write(out + "/pyramid.stl", pyramid(20, 10))
