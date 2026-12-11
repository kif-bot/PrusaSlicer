#!/usr/bin/env python3
"""Generate the E39 triage models (STL / 3MF) into the directory given as argv[1]."""
import math
import os
import struct
import sys
import zipfile

OUT = sys.argv[1] if __name__ == "__main__" else None
if OUT: os.makedirs(OUT, exist_ok=True)


# ---------- mesh helpers ----------
class Mesh:
    def __init__(self):
        self.v = []
        self.f = []

    def vert(self, p):
        self.v.append(tuple(float(c) for c in p))
        return len(self.v) - 1

    def tri(self, a, b, c):
        self.f.append((a, b, c))

    def quad(self, a, b, c, d):  # counter-clockwise seen from outside
        self.tri(a, b, c)
        self.tri(a, c, d)


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def sub(a, b):
    return tuple(x - y for x, y in zip(a, b))


def write_stl(mesh, path):
    with open(path, "wb") as fh:
        fh.write(b"\0" * 80)
        fh.write(struct.pack("<I", len(mesh.f)))
        for a, b, c in mesh.f:
            pa, pb, pc = mesh.v[a], mesh.v[b], mesh.v[c]
            n = cross(sub(pb, pa), sub(pc, pa))
            ln = math.sqrt(sum(x * x for x in n)) or 1.0
            fh.write(struct.pack("<3f", *(x / ln for x in n)))
            for p in (pa, pb, pc):
                fh.write(struct.pack("<3f", *p))
            fh.write(b"\0\0")


def area2(poly):
    return sum(poly[i][0] * poly[(i + 1) % len(poly)][1] - poly[(i + 1) % len(poly)][0] * poly[i][1] for i in range(len(poly)))


def ear_clip(poly):
    """Triangulate a simple CCW polygon, returns index triples."""
    idx = list(range(len(poly)))
    tris = []

    def inside(p, a, b, c):
        def s(p1, p2, p3):
            return (p1[0] - p3[0]) * (p2[1] - p3[1]) - (p2[0] - p3[0]) * (p1[1] - p3[1])
        d1, d2, d3 = s(p, a, b), s(p, b, c), s(p, c, a)
        return not ((d1 < 0 or d2 < 0 or d3 < 0) and (d1 > 0 or d2 > 0 or d3 > 0))

    while len(idx) > 3:
        for k in range(len(idx)):
            i0, i1, i2 = idx[k - 1], idx[k], idx[(k + 1) % len(idx)]
            a, b, c = poly[i0], poly[i1], poly[i2]
            if (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]) <= 1e-12:
                continue
            if any(inside(poly[j], a, b, c) for j in idx if j not in (i0, i1, i2)):
                continue
            tris.append((i0, i1, i2))
            idx.pop(k)
            break
        else:
            raise RuntimeError("ear clipping failed")
    tris.append(tuple(idx))
    return tris


def prism_xz(poly_xz, y0, y1):
    """Extrude a CCW polygon given in the XZ plane along Y from y0 to y1."""
    assert area2(poly_xz) > 0
    m = Mesh()
    n = len(poly_xz)
    front = [m.vert((x, y0, z)) for x, z in poly_xz]
    back = [m.vert((x, y1, z)) for x, z in poly_xz]
    for a, b, c in ear_clip(poly_xz):
        # polygon CCW in (x,z); the face normal of (x,z) CCW points to -Y. So front (y0, normal -Y) keeps order.
        m.tri(front[a], front[b], front[c])
        m.tri(back[a], back[c], back[b])
    for i in range(n):
        j = (i + 1) % n
        m.quad(front[i], back[i], back[j], front[j])
    return m


def prism_xy(poly_xy, z0, z1, m=None):
    assert area2(poly_xy) > 0
    m = m or Mesh()
    n = len(poly_xy)
    bot = [m.vert((x, y, z0)) for x, y in poly_xy]
    top = [m.vert((x, y, z1)) for x, y in poly_xy]
    for a, b, c in ear_clip(poly_xy):
        m.tri(bot[a], bot[c], bot[b])
        m.tri(top[a], top[b], top[c])
    for i in range(n):
        j = (i + 1) % n
        m.quad(bot[i], bot[j], top[j], top[i])
    return m


def merge(*meshes):
    out = Mesh()
    for mm in meshes:
        off = len(out.v)
        out.v += mm.v
        out.f += [(a + off, b + off, c + off) for a, b, c in mm.f]
    return out


def circle(cx, cy, r, n, phase=0.0):
    return [(cx + r * math.cos(phase + 2 * math.pi * i / n), cy + r * math.sin(phase + 2 * math.pi * i / n)) for i in range(n)]


def open_box(cx, cy, sx, sy, h, wall, floor):
    """Manifold open-top rectangular container."""
    m = Mesh()
    x0, x1, y0, y1 = cx - sx / 2, cx + sx / 2, cy - sy / 2, cy + sy / 2
    a0, a1, b0, b1 = x0 + wall, x1 - wall, y0 + wall, y1 - wall
    O = [m.vert(p) for p in [(x0, y0, 0), (x1, y0, 0), (x1, y1, 0), (x0, y1, 0)]]
    OT = [m.vert(p) for p in [(x0, y0, h), (x1, y0, h), (x1, y1, h), (x0, y1, h)]]
    IT = [m.vert(p) for p in [(a0, b0, h), (a1, b0, h), (a1, b1, h), (a0, b1, h)]]
    IB = [m.vert(p) for p in [(a0, b0, floor), (a1, b0, floor), (a1, b1, floor), (a0, b1, floor)]]
    m.quad(O[0], O[3], O[2], O[1])  # bottom, normal -Z
    for i in range(4):
        j = (i + 1) % 4
        m.quad(O[i], O[j], OT[j], OT[i])  # outer wall
        m.quad(OT[i], OT[j], IT[j], IT[i])  # rim, normal +Z
        m.quad(IT[i], IT[j], IB[j], IB[i])  # inner wall, normal inwards
    m.quad(IB[0], IB[1], IB[2], IB[3])  # inner floor, normal +Z
    return m


def open_cylinder(cx, cy, r, h, wall, floor, n=96):
    m = Mesh()
    oc = circle(cx, cy, r, n)
    ic = circle(cx, cy, r - wall, n)
    O = [m.vert((x, y, 0)) for x, y in oc]
    OT = [m.vert((x, y, h)) for x, y in oc]
    IT = [m.vert((x, y, h)) for x, y in ic]
    IB = [m.vert((x, y, floor)) for x, y in ic]
    cb = m.vert((cx, cy, 0))
    ci = m.vert((cx, cy, floor))
    for i in range(n):
        j = (i + 1) % n
        m.tri(cb, O[j], O[i])
        m.quad(O[i], O[j], OT[j], OT[i])
        m.quad(OT[i], OT[j], IT[j], IT[i])
        m.quad(IT[i], IT[j], IB[j], IB[i])
        m.tri(ci, IB[i], IB[j])
    return m


# ---------- 3MF writer with optional seam paint ----------
def write_3mf(mesh, path, seam=None):
    """seam: list (per triangle) of '' / '4' (enforcer) / '8' (blocker)."""
    verts = "".join('<vertex x="%.6f" y="%.6f" z="%.6f"/>' % v for v in mesh.v)
    tris = []
    for i, (a, b, c) in enumerate(mesh.f):
        attr = ""
        if seam and seam[i]:
            attr = ' slic3rpe:custom_seam="%s"' % seam[i]
        tris.append('<triangle v1="%d" v2="%d" v3="%d"%s/>' % (a, b, c, attr))
    model = (
        '<?xml version="1.0" encoding="UTF-8"?>\n'
        '<model unit="millimeter" xml:lang="en-US" xmlns="http://schemas.microsoft.com/3dmanufacturing/core/2015/02" '
        'xmlns:slic3rpe="http://schemas.slic3r.org/3mf/2017/06">\n'
        '<metadata name="slic3rpe:Version3mf">1</metadata>\n'
        '<metadata name="slic3rpe:SeamPaintingVersion">1</metadata>\n'
        '<resources><object id="1" type="model"><mesh><vertices>%s</vertices><triangles>%s</triangles></mesh></object></resources>\n'
        '<build><item objectid="1" transform="1 0 0 0 1 0 0 0 1 0 0 0" printable="1"/></build>\n'
        '</model>\n' % (verts, "".join(tris))
    )
    ct = ('<?xml version="1.0" encoding="UTF-8"?>\n<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">'
          '<Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/>'
          '<Default Extension="model" ContentType="application/vnd.ms-package.3dmanufacturing-3dmodel+xml"/></Types>')
    rels = ('<?xml version="1.0" encoding="UTF-8"?>\n<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">'
            '<Relationship Target="/3D/3dmodel.model" Id="rel0" Type="http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel"/></Relationships>')
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("[Content_Types].xml", ct)
        z.writestr("_rels/.rels", rels)
        z.writestr("3D/3dmodel.model", model)


def main():
    # #315 bridge arch: two 10x10 pillars, 20 mm bridge span at z 15..20 (5 mm thick), depth 10 mm.
    arch = [(0, 0), (10, 0), (10, 15), (30, 15), (30, 0), (40, 0), (40, 20), (0, 20)]
    write_stl(prism_xz(arch, 0, 10), os.path.join(OUT, "bridge_arch.stl"))
    # #315 variant: two cylinders r=6 joined by a 6 mm wide slab at z 15..20 (one closed outline per layer
    # above z=15 made from overlapping shells; slicing unions them).
    cyl_a = prism_xy(circle(0, 0, 6, 64), 0, 25)
    cyl_b = prism_xy(circle(30, 0, 6, 64), 0, 25)
    slab = prism_xy([(0, -3), (30, -3), (30, 3), (0, 3)], 15, 20)
    write_stl(merge(cyl_a, cyl_b, slab), os.path.join(OUT, "bridge_cyl.stl"))

    # #316 painted cylinder r=10 h=10, 64 facets; enforcer on the two side facets centred at angle 0 (+X).
    n = 64
    m = prism_xy(circle(0, 0, 10, n, phase=-math.pi / n * 2), 0, 10)
    seam = [""] * len(m.f)
    # side faces were added after caps: caps are (n-2)*2 triangles, then 2 triangles per side i.
    caps = (n - 2) * 2
    for i in (0, 1):  # sides spanning angles [-2*pi/n*1 .. +2*pi/n*1]
        seam[caps + 2 * i] = "4"
        seam[caps + 2 * i + 1] = "4"
    write_3mf(m, os.path.join(OUT, "painted_cyl.3mf"), seam)
    write_3mf(m, os.path.join(OUT, "unpainted_cyl.3mf"), None)

    # #317 containers 100 x 80, wall 2 mm, floor 2 mm.
    for h in (20, 25, 30, 35, 40, 50):
        write_stl(open_box(0, 0, 100, 80, h, 2.0, 2.0), os.path.join(OUT, "box_h%d.stl" % h))
    for h in (20, 30, 40):
        write_stl(open_box(0, 0, 100, 80, h, 2.1, 2.0), os.path.join(OUT, "box_w21_h%d.stl" % h))
        write_stl(open_cylinder(0, 0, 40, h, 2.0, 2.0), os.path.join(OUT, "cup_h%d.stl" % h))

    # #318 scarf: cylinder r=15 h=10 and a box 30x30x10.
    write_stl(prism_xy(circle(0, 0, 15, 128), 0, 10), os.path.join(OUT, "scarf_cyl.stl"))
    write_stl(prism_xy([(0, 0), (30, 0), (30, 30), (0, 30)], 0, 10), os.path.join(OUT, "scarf_box.stl"))


if __name__ == "__main__":
    main()
