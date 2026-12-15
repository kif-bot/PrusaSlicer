#!/usr/bin/env python3
"""Generated models for #970 (Bridge over infill slow on a plate with many round holes).

Usage: python3 -B gen970.py <out dir>

A square plate of n x n cells (pitch p) with one blind round hole of diameter d in each cell. The holes start
2 mm above the bed and are open at the top, like holes_<K> of evidence/284 (gen284.py). Each circle has K
segments with a vertex at angle 0, as Manifold.cylinder(). Pure Python, no dependencies; the mesh is checked to
be closed and consistently oriented before it is written (binary STL).

Series:
- holes_128: the plate of evidence/284 (24 x 24 holes, pitch 8, d 4, 20 mm high, 128 segments).
- seg_K (K = 16, 32, 64, 128, 256): the same plate, 6 mm high: the vertex count per hole.
- cnt_N (N = 12, 24, 48 holes per side, pitch 16 / 8 / 4, d 2, 32 segments, 6 mm high): the hole count at the
  same plate size.
"""
import json
import math
import os
import struct
import sys

FLOOR = 2.0


def plate(n, pitch, d, k, height):
    verts = []
    index = {}

    def v(x, y, z):
        key = (round(x, 6), round(y, 6), round(z, 6))
        if key not in index:
            index[key] = len(verts)
            verts.append(key)
        return index[key]

    tris = []

    def tri(a, b, c, up):
        # Orient (a, b, c) so that its normal points to +z (up) or -z.
        ax, ay, _ = verts[a]
        bx, by, _ = verts[b]
        cx, cy, _ = verts[c]
        cross = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax)
        if abs(cross) < 1e-12:
            raise ValueError("degenerate triangle")
        if (cross > 0) == up:
            tris.append((a, b, c))
        else:
            tris.append((a, c, b))

    size = n * pitch
    r = d / 2
    angles = [2 * math.pi * i / k for i in range(k)]
    for i in range(n):
        for j in range(n):
            x0, y0 = i * pitch, j * pitch
            cx, cy = x0 + pitch / 2, y0 + pitch / 2
            # Corners counterclockwise from bottom left; corner m sits at angle -135 + 90 m degrees.
            corners_xy = [(x0, y0), (x0 + pitch, y0), (x0 + pitch, y0 + pitch), (x0, y0 + pitch)]
            top_c = [v(x, y, height) for x, y in corners_xy]
            ring_t = [v(cx + r * math.cos(a), cy + r * math.sin(a), height) for a in angles]
            ring_b = [v(cx + r * math.cos(a), cy + r * math.sin(a), FLOOR) for a in angles]
            centre_b = v(cx, cy, FLOOR)

            # Top face of the cell: each circle edge fans to the corner of its 90 degree sector, the corners
            # are joined at the vertex where the sector changes.
            def corner_of(angle):
                deg = math.degrees(angle) % 360
                # sector of corner 2 (45 deg) is 0..90, corner 3 90..180, corner 0 180..270, corner 1 270..360
                return (int(deg // 90) + 2) % 4

            edge_corner = []
            for e in range(k):
                a0, a1 = angles[e], angles[e] + 2 * math.pi / k
                edge_corner.append(corner_of((a0 + a1) / 2))
            for e in range(k):
                tri(ring_t[e], ring_t[(e + 1) % k], top_c[edge_corner[e]], True)
            for e in range(k):
                c0, c1 = edge_corner[e - 1], edge_corner[e]
                if c0 != c1:
                    tri(top_c[c0], top_c[c1], ring_t[e], True)
            # Hole wall (normals into the hole) and hole bottom (facing up).
            for e in range(k):
                a, b = ring_t[e], ring_t[(e + 1) % k]
                c, dd = ring_b[e], ring_b[(e + 1) % k]
                tris.append((a, b, c))
                tris.append((b, dd, c))
                tri(centre_b, ring_b[e], ring_b[(e + 1) % k], True)
            # Bottom of the plate, cell by cell so that it shares the boundary vertices of the sides.
            b0, b1, b2, b3 = (v(x, y, 0.0) for x, y in corners_xy)
            tri(b0, b1, b2, False)
            tri(b0, b2, b3, False)

    # Outer sides: quads between consecutive boundary points.
    ring = []
    for t in range(n):
        ring.append((t * pitch, 0.0))
    for t in range(n):
        ring.append((size, t * pitch))
    for t in range(n):
        ring.append((size - t * pitch, size))
    for t in range(n):
        ring.append((0.0, size - t * pitch))
    for s in range(len(ring)):
        (xa, ya), (xb, yb) = ring[s], ring[(s + 1) % len(ring)]
        a, b = v(xa, ya, 0.0), v(xb, yb, 0.0)
        c, dd = v(xa, ya, height), v(xb, yb, height)
        # Boundary runs counterclockwise seen from above: outward normal = (dy, -dx).
        tris.append((a, b, dd))
        tris.append((a, dd, c))

    check_closed(tris)
    return [tuple(x - size / 2 if q < 2 else x for q, x in enumerate(p)) for p in verts], tris


def check_closed(tris):
    edges = {}
    for t in tris:
        for e in range(3):
            a, b = t[e], t[(e + 1) % 3]
            edges[(a, b)] = edges.get((a, b), 0) + 1
    for (a, b), c in edges.items():
        if c != 1 or edges.get((b, a), 0) != 1:
            raise ValueError(f"mesh not closed or not consistently oriented at edge {a}-{b}")


def write_stl(path, verts, tris):
    with open(path, "wb") as f:
        f.write(b"\0" * 80)
        f.write(struct.pack("<I", len(tris)))
        for a, b, c in tris:
            pa, pb, pc = verts[a], verts[b], verts[c]
            u = [pb[i] - pa[i] for i in range(3)]
            w = [pc[i] - pa[i] for i in range(3)]
            nx, ny, nz = u[1] * w[2] - u[2] * w[1], u[2] * w[0] - u[0] * w[2], u[0] * w[1] - u[1] * w[0]
            ln = math.sqrt(nx * nx + ny * ny + nz * nz) or 1.0
            f.write(struct.pack("<12fH", nx / ln, ny / ln, nz / ln, *pa, *pb, *pc, 0))


def main():
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    models = {"holes_128": (24, 8.0, 4.0, 128, 20.0)}
    for k in (16, 32, 64, 128, 256):
        models[f"seg_{k}"] = (24, 8.0, 4.0, k, 6.0)
    for n, p in ((12, 16.0), (24, 8.0), (48, 4.0)):
        models[f"cnt_{n}"] = (n, p, 2.0, 32, 6.0)
    index = {}
    for name, (n, p, d, k, h) in models.items():
        verts, tris = plate(n, p, d, k, h)
        write_stl(os.path.join(out, name + ".stl"), verts, tris)
        index[name] = {"holes": n * n, "pitch_mm": p, "diameter_mm": d, "segments": k, "height_mm": h,
                       "hole_vertices_per_layer": n * n * k, "triangles": len(tris)}
    with open(os.path.join(out, "index.json"), "w") as f:
        json.dump(index, f, indent=1, sort_keys=True)
    print(json.dumps(index, indent=1, sort_keys=True))


if __name__ == "__main__":
    main()
