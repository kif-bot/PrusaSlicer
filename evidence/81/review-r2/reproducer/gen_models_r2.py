"""Generates the small synthetic STL models used by the E03 reproducers (review round 2)."""
import math, struct, sys, os

def write_stl(path, tris):
    with open(path, "wb") as f:
        f.write(b"synthetic".ljust(80, b" "))
        f.write(struct.pack("<I", len(tris)))
        for t in tris:
            f.write(struct.pack("<3f", 0, 0, 0))
            for v in t:
                f.write(struct.pack("<3f", *v))
            f.write(b"\0\0")

def box(sx, sy, sz, ox=0, oy=0, oz=0):
    p = lambda x, y, z: (ox + x * sx, oy + y * sy, oz + z * sz)
    q = [((0,0,0),(0,1,0),(1,1,0),(1,0,0)), ((0,0,1),(1,0,1),(1,1,1),(0,1,1)),
         ((0,0,0),(1,0,0),(1,0,1),(0,0,1)), ((0,1,0),(0,1,1),(1,1,1),(1,1,0)),
         ((0,0,0),(0,0,1),(0,1,1),(0,1,0)), ((1,0,0),(1,1,0),(1,1,1),(1,0,1))]
    tris = []
    for a, b, c, d in q:
        tris += [(p(*a), p(*b), p(*c)), (p(*a), p(*c), p(*d))]
    return tris

def moebius(n=24, r=20.0, w=6.0):
    pts = []
    for i in range(n):
        t = 2 * math.pi * i / n
        row = []
        for s in (-1, 1):
            h = s * w / 2
            row.append(((r + h * math.cos(t / 2)) * math.cos(t), (r + h * math.cos(t / 2)) * math.sin(t), 10 + h * math.sin(t / 2)))
        pts.append(row)
    tris = []
    for i in range(n):
        a0, a1 = pts[i]
        if i + 1 < n:
            b0, b1 = pts[i + 1]
        else:
            b1, b0 = pts[0]  # the half twist swaps the edges
        tris += [(a0, b0, b1), (a0, b1, a1)]
    return tris

def cube_with_sliver(eps=1e-3):
    """20 mm cube whose bottom face is damaged by overlapping triangles with a sliver."""
    tris = box(20, 20, 20)[2:]
    a, b, c, d = (0, 0, 0), (0, 20, 0), (20, 20, 0), (20, 0, 0)
    m, m2 = (10, 20, 0), (10, 20, -eps)
    return tris + [(a, b, m), (a, m2, c), (a, c, d), (m, m2, b), (m2, m, c)]

def reversed_triangle(tris, index):
    """Reverses the winding of one triangle."""
    tris = list(tris)
    a, b, c = tris[index]
    tris[index] = (a, c, b)
    return tris

def moved(tris, dx):
    return [tuple((v[0] + dx, v[1], v[2]) for v in t) for t in tris]

# Models for the second review round of epic #3.
out = sys.argv[1]
os.makedirs(out, exist_ok=True)
write_stl(os.path.join(out, "cube20.stl"), box(20, 20, 20))
write_stl(os.path.join(out, "moebius.stl"), moebius())
# triangle 12 (zero-based) of the Moebius strip with a reversed winding: still one connected surface
write_stl(os.path.join(out, "moebius_reversed12.stl"), reversed_triangle(moebius(), 12))
# the same strip plus a separate, damaged cube 100 mm away: two parts
write_stl(os.path.join(out, "moebius_reversed12_and_cube_with_sliver.stl"),
          reversed_triangle(moebius(), 12) + moved(cube_with_sliver(), 100))
with open(os.path.join(out, "invalid.stl"), "w") as f:
    f.write("not an STL file")
