#!/usr/bin/env python3
"""Generated models for the #285 GUI reproducer (standard library only).

Usage: gen285.py <out dir>
- box_flat.stl: a 60 x 20 x 10 mm box lying on the bed (z 0..10).
- box_tilt30.stl: the same box turned 30 degrees about X, resting on its lowest edge, so that
  lay-flat has a face to put down.
Writes index.json with the dimensions and the heights expected after a 45 degree turn.
"""
import json, math, os, sys

L, W, H = 60.0, 20.0, 10.0
TRIS = [(0, 2, 3), (0, 3, 1), (4, 5, 7), (4, 7, 6), (0, 1, 5), (0, 5, 4),
        (2, 6, 7), (2, 7, 3), (0, 4, 6), (0, 6, 2), (1, 3, 7), (1, 7, 5)]


def box():
    return [(x, y, z) for x in (-L / 2, L / 2) for y in (-W / 2, W / 2) for z in (-H / 2, H / 2)]


def rot_x(p, deg):
    a = math.radians(deg)
    x, y, z = p
    return (x, y * math.cos(a) - z * math.sin(a), y * math.sin(a) + z * math.cos(a))


def write_stl(path, verts):
    zmin = min(v[2] for v in verts)
    verts = [(x, y, z - zmin) for x, y, z in verts]
    with open(path, "w") as o:
        o.write("solid box\n")
        for t in TRIS:
            a, b, c = (verts[i] for i in t)
            u = [b[k] - a[k] for k in range(3)]
            v = [c[k] - a[k] for k in range(3)]
            n = [u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]]
            ln = math.sqrt(sum(k * k for k in n)) or 1.0
            o.write(" facet normal %g %g %g\n  outer loop\n" % tuple(k / ln for k in n))
            for p in (a, b, c):
                o.write("   vertex %.6f %.6f %.6f\n" % p)
            o.write("  endloop\n endfacet\n")
        o.write("endsolid box\n")


def main():
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    # The winding of TRIS is outward for this vertex order: check by the signed volume.
    v = box()
    vol = sum(
        (v[a][0] * (v[b][1] * v[c][2] - v[b][2] * v[c][1]) - v[a][1] * (v[b][0] * v[c][2] - v[b][2] * v[c][0])
         + v[a][2] * (v[b][0] * v[c][1] - v[b][1] * v[c][0])) / 6.0 for a, b, c in TRIS)
    assert abs(abs(vol) - L * W * H) < 1e-6, vol
    if vol < 0:
        TRIS[:] = [(a, c, b) for a, b, c in TRIS]
    write_stl(os.path.join(out, "box_flat.stl"), v)
    write_stl(os.path.join(out, "box_tilt30.stl"), [rot_x(p, 30.0) for p in v])
    s = math.sqrt(0.5)
    index = {
        "box": [L, W, H],
        "box_flat.stl": {"height": H, "after_x45": (W + H) * s, "after_y45": (L + H) * s,
                         "sink_x45_about_centre": (W + H) * s / 2 - H / 2,
                         "sink_y45_about_centre": (L + H) * s / 2 - H / 2},
        "box_tilt30.stl": {"height": W * math.sin(math.radians(30)) + H * math.cos(math.radians(30)),
                           "after_lay_flat_on_big_face": H, "after_lay_flat_then_x45": (W + H) * s},
    }
    json.dump(index, open(os.path.join(out, "index.json"), "w"), indent=1)
    print(json.dumps(index, indent=1))


if __name__ == "__main__":
    main()
