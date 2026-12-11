#!/usr/bin/env python3
"""Generate the synthetic test models for the E19 (Arachne) triage.

Every model is generated from scratch; no third-party geometry is used.
Most models are prisms: a 2D cross-section (shapely polygon) extruded to a
height. The cross-section is written next to the STL (``<name>.json``, WKT in
model coordinates) so that the G-code analysis can compare the printed beads
with the ideal layer outline.

Usage: python3 -B gen_models.py <out_dir> [175 | 175v5]
  With "175", only the #175 v4 models (fins on a curved, sloped wall) are written, as binary STL;
  with "175v5", only the #175 v5 variants (near-parallel, off-axis and tipped fins).
Needs: numpy, shapely >= 2.1
"""
import json
import math
import sys
from pathlib import Path

import numpy as np
import shapely
from shapely import affinity
from shapely.geometry import MultiPolygon, Point, Polygon, box
from shapely.ops import unary_union


# ---------------------------------------------------------------- mesh output
def write_stl(path, tris):
    """ASCII STL; tris is an (N, 3, 3) array."""
    with open(path, "w") as f:
        f.write("solid e19\n")
        for t in tris:
            n = np.cross(t[1] - t[0], t[2] - t[0])
            ln = np.linalg.norm(n)
            n = n / ln if ln > 0 else n
            f.write(f" facet normal {n[0]:.6e} {n[1]:.6e} {n[2]:.6e}\n  outer loop\n")
            for v in t:
                f.write(f"   vertex {v[0]:.6f} {v[1]:.6f} {v[2]:.6f}\n")
            f.write("  endloop\n endfacet\n")
        f.write("endsolid e19\n")


def polys_of(geom):
    if isinstance(geom, Polygon):
        return [geom]
    return list(geom.geoms)


def prism(geom, height):
    """Triangles of a prism over a (multi)polygon with holes."""
    geom = shapely.make_valid(geom)
    tris = []
    for poly in polys_of(geom):
        poly = shapely.geometry.polygon.orient(poly, 1.0)  # exterior CCW, holes CW
        caps = shapely.constrained_delaunay_triangles(poly)
        for t in caps.geoms:
            c = np.array(t.exterior.coords[:3])
            # make the triangle CCW
            if (c[1, 0] - c[0, 0]) * (c[2, 1] - c[0, 1]) - (c[1, 1] - c[0, 1]) * (c[2, 0] - c[0, 0]) < 0:
                c = c[::-1]
            top = np.column_stack([c, np.full(3, height)])
            bot = np.column_stack([c[::-1], np.zeros(3)])
            tris += [top, bot]
        for ring in [poly.exterior, *poly.interiors]:
            pts = np.array(ring.coords)[:-1]
            n = len(pts)
            for i in range(n):
                a, b = pts[i], pts[(i + 1) % n]
                a0, b0 = [*a, 0.0], [*b, 0.0]
                a1, b1 = [*a, height], [*b, height]
                tris += [np.array([a0, b0, b1]), np.array([a0, b1, a1])]
    return np.array(tris)


def loft(bottom, top, height):
    """Closed solid between two polygons (no holes) with the same vertex count and order."""
    b = np.array(shapely.geometry.polygon.orient(bottom, 1.0).exterior.coords)[:-1]
    t = np.array(shapely.geometry.polygon.orient(top, 1.0).exterior.coords)[:-1]
    assert len(b) == len(t)
    tris = []
    for poly, z, flip in ((bottom, 0.0, True), (top, height, False)):
        for tri in shapely.constrained_delaunay_triangles(shapely.geometry.polygon.orient(poly, 1.0)).geoms:
            c = np.array(tri.exterior.coords[:3])
            if (c[1, 0] - c[0, 0]) * (c[2, 1] - c[0, 1]) - (c[1, 1] - c[0, 1]) * (c[2, 0] - c[0, 0]) < 0:
                c = c[::-1]
            if flip:
                c = c[::-1]
            tris.append(np.column_stack([c, np.full(3, z)]))
    n = len(b)
    for i in range(n):
        j = (i + 1) % n
        a0, b0 = [*b[i], 0.0], [*b[j], 0.0]
        a1, b1 = [*t[i], height], [*t[j], height]
        tris += [np.array([a0, b0, b1]), np.array([a0, b1, a1])]
    return np.array(tris)


def slab_stack(section, height, dz=0.2):
    """A solid whose cross-section changes with z, as a stack of prisms dz thick. The slab between k*dz and
    (k+1)*dz has the section at its middle, (k+0.5)*dz, which is where a slicer with dz layers cuts it, so every
    layer sees exactly section(z) of the continuous solid. Other layer heights cut some slabs at their faces."""
    tris = []
    for k in range(int(round(height / dz))):
        geom = section((k + 0.5) * dz)
        if geom.is_empty:
            continue
        t = prism(geom, dz)
        t[:, :, 2] += k * dz
        tris.append(t)
    return np.concatenate(tris)


def write_stl_binary(path, tris):
    """Binary STL, for the large slab stacks."""
    tris = np.asarray(tris, dtype=np.float64)
    n = np.cross(tris[:, 1] - tris[:, 0], tris[:, 2] - tris[:, 0])
    ln = np.linalg.norm(n, axis=1)
    n[ln > 0] /= ln[ln > 0, None]
    rec = np.zeros(len(tris), dtype=[("n", "<f4", 3), ("v", "<f4", (3, 3)), ("a", "<u2")])
    rec["n"], rec["v"] = n, tris
    with open(path, "wb") as f:
        f.write(b"e19 binary".ljust(80, b" "))
        f.write(np.uint32(len(tris)).tobytes())
        f.write(rec.tobytes())


def save(out, name, geom, height, note, tris=None, binary=False):
    if tris is None:
        tris = prism(geom, height)
    (write_stl_binary if binary else write_stl)(out / f"{name}.stl", tris)
    minx, miny, maxx, maxy = geom.bounds
    meta = {
        "name": name,
        "height": height,
        "note": note,
        "bbox": [minx, miny, maxx, maxy],
        "section_wkt": geom.wkt,
    }
    (out / f"{name}.json").write_text(json.dumps(meta))
    print(f"{name}: {len(tris)} triangles, bbox {maxx - minx:.2f} x {maxy - miny:.2f}, area {geom.area:.2f}")


# ---------------------------------------------------------------- shapes
def circle(r, n, cx=0.0, cy=0.0):
    a = np.linspace(0, 2 * math.pi, n, endpoint=False)
    return Polygon(np.column_stack([cx + r * np.cos(a), cy + r * np.sin(a)]))


def annulus(r_out, wall, n):
    return circle(r_out, n).difference(circle(r_out - wall, n))


def square_frame(size, wall):
    h = size / 2
    return box(-h, -h, h, h).difference(box(-h + wall, -h + wall, h - wall, h - wall))


# #175 v4: 0 deg fins branching off a curved, sloped wall.
FIN175_HEIGHT = 10.0
FIN175_WALL = 1.6
FIN175_OUTER = ((-16.0, 5.0, 1.15), (-8.0, 8.0, 1.18), (0.0, 11.0, 1.20), (8.0, 14.0, 1.22), (16.0, 17.0, 1.25))
FIN175_INNER = ((-12.0, 6.0, 1.25), (-4.0, 9.0, 1.20), (4.0, 12.0, 1.18), (12.0, 15.0, 1.15))


def fin175_section(radius, slope, taper, z, skew=0.0, rot=0.0, tip="square", length=None):
    """Section at height z of the #175 models.

    The wall is an arc band FIN175_WALL thick around the origin. Its centre line has the radius `radius` at z = 0 and
    grows by tan(slope) per mm of height, so the wall leans outwards like a cone. It spans +-24 mm of arc around +x.
    The fins are horizontal (0 deg) bars. Each starts on the wall's centre line at a fixed y, the root position
    s (arc length at z = 0), and ends at a fixed x, L mm from the wall at z = 0: outer fins point +x, inner fins -x.
    As the wall leans, outer fins get shorter and inner fins longer with z, so the fin length sweeps over the layers.
    taper: "c" constant width w; "z" width 1.35 -> 1.05 mm from bottom to top; "l" 1.35 mm at the root,
    1.05 mm at the tip; "zl" both: the root width goes 1.35 -> 1.05 mm with height and the tip is 0.3 mm narrower.
    Variants (v5): skew, the angle in degrees between the two sides of a fin (one side stays on the fin axis);
    rot, the angle in degrees of the fin axis to the x axis; tip, "square", "round" or "point";
    length, the same length L for every fin instead of the per-fin lengths."""
    rm = radius + z * math.tan(math.radians(slope))
    half = 24.0 / radius
    n = max(16, int(math.ceil(2 * half * (rm + FIN175_WALL / 2) / 0.5)))
    a = np.linspace(-half, half, n + 1)
    ro, ri = rm + FIN175_WALL / 2, rm - FIN175_WALL / 2
    parts = [Polygon(np.vstack([np.column_stack([ro * np.cos(a), ro * np.sin(a)]),
                                np.column_stack([ri * np.cos(a[::-1]), ri * np.sin(a[::-1])])]))]
    r = math.radians(rot)
    for fins, sign in ((FIN175_OUTER, 1.0), (FIN175_INNER, -1.0)):
        for s, fin_length, w in fins:
            if length is not None:
                fin_length = length
            y = radius * math.sin(s / radius)
            x_root = math.sqrt(rm * rm - y * y)
            x_tip = radius * math.cos(s / radius) + sign * fin_length
            if sign * (x_tip - x_root) <= 0.5:
                continue  # the fin is inside the wall at this height
            if taper == "c":
                w_root = w_tip = w
            elif taper == "z":
                w_root = w_tip = 1.35 - 0.30 * z / FIN175_HEIGHT
            elif taper == "l":
                w_root, w_tip = 1.35, 1.05
            else:  # "zl"
                w_root = 1.35 - 0.30 * z / FIN175_HEIGHT
                w_tip = w_root - 0.30
            # Fin axis and its normal; for rot = 0 the points are those of an axis-parallel bar.
            d = np.array([sign * math.cos(r), math.sin(r)])
            nrm = np.array([-sign * math.sin(r), math.cos(r)])
            root = np.array([x_root, y])
            ln = sign * (x_tip - x_root) / math.cos(r)
            end = root + d * ln
            extra = ln * math.tan(math.radians(skew))
            pts = [root - nrm * w_root / 2, end - nrm * w_tip / 2, end + nrm * (w_tip / 2 + extra), root + nrm * w_root / 2]
            fin = Polygon([tuple(p) for p in pts])
            centre = end + nrm * extra / 2
            if tip == "round":
                fin = fin.union(Point(*centre).buffer((w_tip + extra) / 2, 8))
            elif tip == "point":
                fin = fin.union(Polygon([tuple(pts[1]), tuple(centre + d * (w_tip + extra)), tuple(pts[2])]))
            parts.append(fin)
    return unary_union(parts)


def models_175(out):
    for radius in (15.0, 40.0, 100.0):
        for slope in (0.0, 20.0, 45.0):
            for taper in ("c", "z", "l"):
                name = f"fin175_R{radius:g}_s{slope:g}_{taper}"
                tris = slab_stack(lambda z: fin175_section(radius, slope, taper, z), FIN175_HEIGHT)
                save(out, name, fin175_section(radius, slope, taper, FIN175_HEIGHT / 2), FIN175_HEIGHT,
                     f"#175 v4: wall R={radius:g} mm at z=0, {FIN175_WALL} mm thick, leaning {slope:g} deg; 0 deg fins, "
                     f"taper {taper}; built from 0.2 mm slabs (section = mid height)", tris=tris, binary=True)


FIN175_V5_NEAR_PARALLEL = ((0.05, 0.0), (0.3, 0.0), (0.0, 0.05), (0.0, 0.2), (0.1, 0.1))  # (skew, rot) in degrees


def models_175_v5(out):
    """#175 v5: near-parallel and slightly off-axis fins (fin175n), and round or pointed tips on 9.5 mm fins that
    taper with both height and length (fin175t)."""
    for radius in (15.0, 40.0):
        for slope in (0.0, 20.0):
            for skew, rot in FIN175_V5_NEAR_PARALLEL:
                name = f"fin175n_R{radius:g}_s{slope:g}_k{skew:g}_a{rot:g}"
                section = lambda z, skew=skew, rot=rot: fin175_section(radius, slope, "c", z, skew=skew, rot=rot)
                save(out, name, section(FIN175_HEIGHT / 2), FIN175_HEIGHT,
                     f"#175 v5: wall R={radius:g} mm leaning {slope:g} deg; fins with sides {skew:g} deg apart, axis at "
                     f"{rot:g} deg; 0.2 mm slabs (section = mid height)", tris=slab_stack(section, FIN175_HEIGHT), binary=True)
            for tip in ("round", "point"):
                name = f"fin175t_R{radius:g}_s{slope:g}_{tip}"
                section = lambda z, tip=tip: fin175_section(radius, slope, "zl", z, tip=tip, length=9.5)
                save(out, name, section(FIN175_HEIGHT / 2), FIN175_HEIGHT,
                     f"#175 v5: wall R={radius:g} mm leaning {slope:g} deg; 9.5 mm fins tapering with height and length, "
                     f"{tip} tips; 0.2 mm slabs (section = mid height)", tris=slab_stack(section, FIN175_HEIGHT), binary=True)


def main():
    out = Path(sys.argv[1])
    out.mkdir(parents=True, exist_ok=True)
    if sys.argv[2:] == ["175"]:
        models_175(out)  # only the #175 v4 models; without the argument, the models below as before
        return
    if sys.argv[2:] == ["175v5"]:
        models_175_v5(out)  # only the #175 v5 variants
        return

    # #174: ring whose wall is "exactly" 7 perimeters (upstream formula), and neighbours.
    for t in ("2.89248", "2.90", "2.91"):
        save(out, f"ring_t{t}", annulus(15.0, float(t), 720), 5.0,
             "#174 annulus R=15, 720 facets, wall " + t)
    save(out, "sqframe_t2.89248", square_frame(30.0, 2.89248), 5.0, "#174 control: square frame")

    # #175: straight walls with thickness 0.50..2.50 mm (step 0.05), 15 mm long, at several rotations.
    walls = []
    for i in range(41):
        t = 0.5 + 0.05 * i
        col, row = i % 7, i // 7
        x0, y0 = col * 5.0, row * 18.0
        walls.append(box(x0, y0, x0 + t, y0 + 15.0))
    walls = unary_union(walls)
    for ang in (0.0, 0.5, 5.0, 45.0):
        g = affinity.rotate(walls, ang, origin="centroid")
        save(out, f"walls_r{ang:g}", g, 4.0, f"#175 41 straight walls t=0.50..2.50 step 0.05, rotated {ang} deg")
    # rectangular tubes (closed thin walls), t = 0.8..2.4 step 0.1
    tubes = []
    for i in range(17):
        t = 0.8 + 0.1 * i
        col, row = i % 6, i // 6
        x0, y0 = col * 16.0, row * 12.0
        tubes.append(box(x0, y0, x0 + 12.0, y0 + 8.0).difference(box(x0 + t, y0 + t, x0 + 12.0 - t, y0 + 8.0 - t)))
    tubes = unary_union(tubes)
    for ang in (0.0, 5.0):
        save(out, f"tubes_r{ang:g}", affinity.rotate(tubes, ang, origin="centroid"), 4.0,
             f"#175 17 rectangular tubes 12x8, wall 0.8..2.4 step 0.1, rotated {ang} deg")

    # #175: a fin tapering in Z (2.4 mm at the bottom to 0.6 mm at the top over 36 mm), attached to a block,
    # so that every layer has one constant fin width and the widths are swept in 0.01 mm steps.
    def finpoly(t):
        return Polygon([(-12, -6), (0, -6), (0, -t / 2), (30, -t / 2), (30, t / 2), (0, t / 2), (0, 6), (-12, 6)])
    for ang in (0.0, 5.0):
        bot = affinity.rotate(finpoly(2.4), ang, origin=(0, 0))
        top = affinity.rotate(finpoly(0.6), ang, origin=(0, 0))
        save(out, f"taperfin_r{ang:g}", affinity.rotate(finpoly(1.5), ang, origin=(0, 0)), 36.0,
             f"#175 block with a fin tapering 2.4->0.6 mm over 36 mm height, rotated {ang} deg (section = mid height)",
             tris=loft(bot, top, 36.0))

    # #175: "half wedge": one long edge exactly along X, the other sloped (thickness 2.4 -> 0.4 mm over 40 mm),
    # i.e. a thin wall whose middle bead narrows and ends along an axis-parallel edge.
    hw = Polygon([(0, 0), (40, 0), (40, 0.4), (0, 2.4)])
    for ang in (0.0, 0.5, 5.0):
        save(out, f"halfwedge_r{ang:g}", affinity.rotate(hw, ang, origin="centroid"), 4.0,
             f"#175 half wedge, one edge along X, 2.4->0.4 mm over 40 mm, rotated {ang} deg")
    hw2 = unary_union([affinity.translate(Polygon([(0, 0), (40, 0), (40, t1), (0, t0)]), 0, 6.0 * i)
                       for i, (t0, t1) in enumerate(((1.6, 0.6), (2.0, 1.0), (3.0, 1.2), (1.2, 0.8)))])
    for ang in (0.0, 5.0):
        save(out, f"halfwedges_r{ang:g}", affinity.rotate(hw2, ang, origin="centroid"), 4.0,
             f"#175 four half wedges with other tapers, rotated {ang} deg")

    # #175: a sloped wall (1.6 mm, 70 deg) with 21 horizontal fins of width 1.00..1.40 mm (step 0.02),
    # 10 mm long: thin straight walls at exactly 0 deg branching off a wall at another angle.
    import shapely.geometry as sg
    a70 = math.radians(70)
    d = np.array([math.cos(a70), math.sin(a70)])
    wall = sg.LineString([(0, 0), tuple(d * 90)]).buffer(0.8, cap_style="flat")
    fins = []
    for i in range(21):
        w = 1.0 + 0.02 * i
        c = d * (4.0 + 4.0 * i)
        fins.append(box(c[0] - 10.0, c[1] - w / 2, c[0], c[1] + w / 2))
    finwall = unary_union([wall] + fins)
    for ang in (0.0, 5.0):
        save(out, f"finwall_r{ang:g}", affinity.rotate(finwall, ang, origin="centroid"), 4.0,
             f"#175 sloped 1.6 mm wall with 21 horizontal fins 1.00..1.40 mm wide, rotated {ang} deg")

    # #176: nested square frames for a 0.8 mm nozzle, wall 3.0..6.0 mm (step 0.5), 3 mm apart.
    frames, inner = [], 10.0
    for i in range(7):
        t = 3.0 + 0.5 * i
        frames.append(square_frame(inner + 2 * t, t))
        inner = inner + 2 * t + 6.0
    frames = unary_union(frames)
    save(out, "frames08", frames, 6.0, "#176 nested square frames, wall 3.0..6.0 step 0.5 (0.8 nozzle)")
    save(out, "frames08_r30", affinity.rotate(frames, 30.0, origin="centroid"), 6.0, "#176 same, rotated 30 deg")

    # #177: thin wedge 0 -> 3 mm over 40 mm; box with sinusoidally bulging walls; triangle lattice.
    save(out, "wedge", Polygon([(0, 0), (40, -1.5), (40, 1.5)]), 4.0, "#177 wedge 0..3 mm over 40 mm")
    n = 800
    s = np.linspace(0, 1, n, endpoint=False)
    # rounded-rectangle-ish outline: superellipse 40 x 30, wall 1.0 + 0.6*|sin(8 pi s)|
    a = 2 * math.pi * s
    ex, ey = 20.0, 15.0
    cx = np.sign(np.cos(a)) * np.abs(np.cos(a)) ** 0.25 * ex
    cy = np.sign(np.sin(a)) * np.abs(np.sin(a)) ** 0.25 * ey
    outer = Polygon(np.column_stack([cx, cy]))
    thick = 1.0 + 0.6 * np.abs(np.sin(12 * math.pi * s))
    inner_pts = []
    for k in range(n):
        p = np.array([cx[k], cy[k]])
        q = np.array([cx[(k + 1) % n], cy[(k + 1) % n]]) - np.array([cx[k - 1], cy[k - 1]])
        nrm = np.array([q[1], -q[0]]) / np.linalg.norm(q)
        inner_pts.append(p - nrm * thick[k])
    bulge = outer.difference(Polygon(inner_pts).buffer(0))
    save(out, "bulgebox", bulge, 4.0, "#177 superellipse box 40x30, wall 1.0..1.6 mm varying sinusoidally")
    holes = []
    side0 = 3.0
    for row in range(7):
        for col in range(12):
            side = side0 + 0.04 * col  # struts get thinner towards +x
            x = col * 4.0 + (2.0 if row % 2 else 0.0)
            y = row * 3.6
            up = (row + col) % 2 == 0
            h = side * math.sqrt(3) / 2
            tri = Polygon([(x - side / 2, y - h / 3), (x + side / 2, y - h / 3), (x, y + 2 * h / 3)])
            if not up:
                tri = affinity.rotate(tri, 180, origin=(x, y))
            holes.append(tri)
    lat = box(-3, -3, 50, 25).difference(unary_union(holes))
    save(out, "trilattice", lat, 3.0, "#177/#183 plate with a triangle-hole lattice, struts thinning along +x")

    # #178: long bar, one long side a shallow arc (sagitta 1.5 mm over 150 mm), 0.3 mm facets.
    L, sag = 150.0, 1.5
    R = (L * L / 4 + sag * sag) / (2 * sag)
    xs = np.linspace(-L / 2, L / 2, 501)
    ys = 8.0 + (np.sqrt(R * R - xs * xs) - (R - sag))
    longcurve = Polygon([(-L / 2, 0.0), (L / 2, 0.0), *zip(xs[::-1], ys[::-1])])
    save(out, "longcurve", longcurve, 4.0, "#178 150 mm bar, top side shallow arc R=%.0f mm" % R)

    # #179: plate with circular holes placed close to the straight edge and to each other:
    # necks 0.5..2.1 mm between a circle (arc) and a straight edge, i.e. fillet-like gaps.
    plate = box(0, 0, 60, 24)
    hs = []
    for i, neck in enumerate(np.arange(0.5, 2.2, 0.2)):
        x = 4.0 + i * 6.5
        hs.append(circle(2.5, 180, x, 2.5 + neck))         # neck to the bottom edge
        hs.append(circle(2.5, 180, x, 24 - 2.5 - neck))    # neck to the top edge
    plate = plate.difference(unary_union(hs))
    save(out, "necks", plate, 3.0, "#179 plate with holes, arc-to-edge necks 0.5..2.1 mm")

    # #182/#183: finely tessellated cylinder and a fine gear.
    save(out, "cyl_fine", circle(20.0, 2048), 3.0, "#182/#183 cylinder D=40, 2048 facets (chord 0.061 mm)")
    teeth, rr, amp = 60, 15.0, 0.6
    a = np.linspace(0, 2 * math.pi, teeth * 32, endpoint=False)
    r = rr + amp * np.clip(2.2 * np.sin(teeth * a), -1, 1)
    gear = Polygon(np.column_stack([r * np.cos(a), r * np.sin(a)])).difference(circle(5.0, 256))
    save(out, "gear", gear, 3.0, "#182 gear, 60 teeth, tooth height 1.2 mm, 32 points per tooth")
    save(out, "cyl_seam", circle(10.0, 360), 4.0, "#181 cylinder D=20, 360 facets")

    # #180: post with a curved horizontal arm (round section r=2) hanging off it;
    # the arm's lowest layers are thin unsupported islands/slivers.
    post = box(-5, -5, 5, 5)
    tris = list(prism(post, 9.0))
    ring_r, tube_r, zc = 14.0, 2.0, 6.0
    nu, nv = 120, 48
    us = np.linspace(math.radians(-10), math.radians(150), nu)
    vs = np.linspace(0, 2 * math.pi, nv, endpoint=False)
    centre = np.array([-ring_r + 4.0, 0.0])  # arc starts inside the post
    def pt(u, v):
        d = ring_r + tube_r * math.cos(v)
        rise = 1.5 * (u - us[0]) / (us[-1] - us[0])  # the arm rises 1.5 mm along its arc
        return np.array([centre[0] + d * math.cos(u), centre[1] + d * math.sin(u), zc + rise + tube_r * math.sin(v)])
    for i in range(nu - 1):
        for j in range(nv):
            p00, p01 = pt(us[i], vs[j]), pt(us[i], vs[(j + 1) % nv])
            p10, p11 = pt(us[i + 1], vs[j]), pt(us[i + 1], vs[(j + 1) % nv])
            tris += [np.array([p00, p10, p11]), np.array([p00, p11, p01])]
    for u, flip in ((us[0], True), (us[-1], False)):  # end caps
        c = (pt(u, 0.0) + pt(u, math.pi)) / 2
        for j in range(nv):
            a_, b_ = pt(u, vs[j]), pt(u, vs[(j + 1) % nv])
            tris.append(np.array([c, b_, a_]) if flip else np.array([c, a_, b_]))
    # #175 v2: a curved wall that turns sharply into a straight fin (an "L" hook), fin width swept.
    from shapely.geometry import LineString
    t = np.linspace(0.0, 1.0, 40)
    P0, P1, P2 = np.array([4.5, -8.0]), np.array([1.2, -3.0]), np.array([0.0, 0.0])
    arc = LineString(((1 - t) ** 2)[:, None] * P0 + (2 * (1 - t) * t)[:, None] * P1 + (t ** 2)[:, None] * P2)
    for ww in (1.5, 1.8):
        hooks = []
        for k, wf in enumerate(np.arange(1.10, 1.301, 0.02)):
            wall = arc.buffer(ww / 2, cap_style="flat")
            fin = box(-10.0, -wf, 0.5, 0.0)
            h = unary_union([wall, fin]).intersection(box(-20, -20, 20, 0.0))
            hooks.append(affinity.translate(h, 0.0, 11.0 * k))
        hooks = unary_union(hooks)
        save(out, f"hooks_w{ww:g}", hooks, 4.0,
             f"#175 curved wall {ww:g} mm turning into a 0 deg fin 10 mm long, fin width 1.10..1.30 step 0.02 (bottom to top)")
        save(out, f"hooks_w{ww:g}_r5", affinity.rotate(hooks, 5.0, origin="centroid"), 4.0, "#175 same, rotated 5 deg")
    # #175 v3: dense sweep, 41 hooks per model, fin width 1.100..1.300 step 0.005 (row-major, 4 columns).
    for ww in (1.5, 1.65):
        hooks = []
        for k, wf in enumerate(np.arange(1.100, 1.3001, 0.005)):
            wall = arc.buffer(ww / 2, cap_style="flat")
            fin = box(-10.0, -wf, 0.5, 0.0)
            h = unary_union([wall, fin]).intersection(box(-20, -20, 20, 0.0))
            hooks.append(affinity.translate(h, 17.0 * (k % 4), 10.5 * (k // 4)))
        save(out, f"hooksd_w{ww:g}", unary_union(hooks), 4.0,
             f"#175 dense: curved wall {ww:g} mm into a 0 deg fin, 41 fins 1.100..1.300 step 0.005 (row-major, 4 per row)")
    # the analysis does not need an exact section for #180 (it uses the previous layer's beads)
    save(out, "hangarm", post, 9.0, "#180 10x10x9 post with a curved round arm (r=2) hanging off it, rising 1.5 mm along the arc",
         tris=np.array(tris))


if __name__ == "__main__":
    main()
