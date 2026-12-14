#!/usr/bin/env python3
"""Generated models for the E33 triage (geometry kernels).

Every model is generated here; no reporter file is used. Needs numpy, trimesh and
manifold3d (booleans). Writes binary STL (and plain 3MF for the two-part model) to
models/, plus models/index.json with what each model is meant to show.

Usage: python3 -B gen_models.py [outdir]
"""
import json
import math
import os
import sys
import zipfile

import numpy as np
import manifold3d
import trimesh
from manifold3d import Manifold

OUT = sys.argv[1] if len(sys.argv) > 1 else "models"
INDEX = {}


def save(name, mesh, note):
    path = os.path.join(OUT, name + ".stl")
    mesh.export(path)
    INDEX[name] = {"file": name + ".stl", "triangles": int(len(mesh.faces)), "note": note}


def to_trimesh(m):
    mm = m.to_mesh()
    return trimesh.Trimesh(vertices=np.asarray(mm.vert_properties)[:, :3], faces=np.asarray(mm.tri_verts), process=False)


def box(x0, y0, z0, x1, y1, z1):
    return trimesh.creation.box(bounds=[[x0, y0, z0], [x1, y1, z1]])


def concat(meshes):
    return trimesh.util.concatenate(meshes)


# ---------------------------------------------------------------- #279 dense touching grids
def grid_posts(count, pitch=1.5, width=0.5, rot_deg=0.0):
    """Posts under a slotted plate, as separate touching closed boxes (no boolean).
    The bottom surface of the plate is (plate minus posts): a dense grid of squares whose
    edges touch exactly, the 3D form of the upstream Clipper dense-grid case."""
    margin = 1.0
    extent = (count - 1) * pitch + width
    parts = [box(-margin, -margin, 0, extent + margin, extent + margin, 0.6)]  # base plate
    for x in range(count):  # posts, z 0.6 .. 2.0
        for y in range(count - 1):
            parts.append(box(x * pitch, y * pitch + width, 0.6, x * pitch + width, (y + 1) * pitch, 2.0))
    # slotted plate z 2.0 .. 3.0: frame + bars between the slots
    parts.append(box(-margin, -margin, 2.0, extent + margin, 0, 3.0))
    parts.append(box(-margin, extent, 2.0, extent + margin, extent + margin, 3.0))
    parts.append(box(-margin, 0, 2.0, 0, extent, 3.0))
    parts.append(box(extent, 0, 2.0, extent + margin, extent, 3.0))
    for x in range(count):
        parts.append(box(x * pitch, 0, 2.0, x * pitch + width, extent, 3.0))
    m = concat(parts)
    if rot_deg:
        m.apply_transform(trimesh.transformations.rotation_matrix(math.radians(rot_deg), [0, 0, 1]))
    return m


def logpile(count, levels=8, pitch=1.5, width=0.5, h=0.6):
    """A manifold "sand filter": crossing bar layers (log pile) on a base plate.
    Every level change makes top and bottom surfaces that are dense grids of touching squares."""
    extent = (count - 1) * pitch + width
    m = Manifold.cube([extent + 2, extent + 2, 0.6]).translate([-1, -1, 0])
    for lv in range(levels):
        z = 0.6 + lv * h
        for i in range(count):
            if lv % 2 == 0:
                bar = Manifold.cube([width, extent, h]).translate([i * pitch, 0, z])
            else:
                bar = Manifold.cube([extent, width, h]).translate([0, i * pitch, z])
            m = m + bar
    return to_trimesh(m)


# ---------------------------------------------------------------- #280 honeycomb panel
def hsw_panel(cols=5, rows=4, pitch=25.0, rot_deg=0.0, dx=0.0, dy=0.0, overlap_parts=False, wall=3.6):
    """Honeycomb panel with hexagonal holes (flat-to-flat hole width A(z)) and the wall
    profile of a typical honeycomb storage wall panel: wall 2.9 mm at z=0, chamfer to
    3.6 mm at z=0.5, straight to z=5, 45 deg taper to 1.8 mm at z=6, straight to z=8.
    overlap_parts=True writes the panel as two overlapping halves in one mesh (as after a
    "merge" of two parts), which tests the self-overlap hypothesis."""
    prof = [(0.0, wall - 0.7), (0.5, wall), (5.0, wall), (6.0, wall / 2), (8.0, wall / 2)]
    w = cols * pitch * math.sqrt(3) / 2 + pitch
    hgt = rows * pitch + pitch / 2
    plate = Manifold.cube([w, hgt, 8.0])

    def hexagon(a, z):
        r = a / math.sqrt(3)  # circumradius for flat-to-flat a
        return [(r * math.cos(math.radians(60 * k)), r * math.sin(math.radians(60 * k)), z) for k in range(6)]

    holes = []
    for c in range(cols):
        for r in range(rows):
            cx = pitch * 0.5 + c * pitch * math.sqrt(3) / 2 + pitch / 2
            cy = pitch * 0.5 + r * pitch + (pitch / 2 if c % 2 else 0) + pitch / 4
            segs = []
            for (z0, w0), (z1, w1) in zip(prof, prof[1:]):
                za, zb = (z0 - 0.001 if z0 == 0 else z0), (z1 + 0.001 if z1 == 8.0 else z1)
                pts = hexagon(pitch - w0, za) + hexagon(pitch - w1, zb)
                segs.append(Manifold.hull_points([(cx + p[0], cy + p[1], p[2]) for p in pts]))
            holes.append(Manifold.batch_boolean(segs, manifold3d.OpType.Add))
    m = plate - Manifold.batch_boolean(holes, manifold3d.OpType.Add)
    if overlap_parts:
        left = m ^ Manifold.cube([w * 0.55, hgt, 8.0])
        right = m ^ Manifold.cube([w * 0.55, hgt, 8.0]).translate([w * 0.45, 0, 0])
        tm = concat([to_trimesh(left), to_trimesh(right)])
    else:
        tm = to_trimesh(m)
    tm.apply_translation([-w / 2, -hgt / 2, 0])
    if rot_deg:
        tm.apply_transform(trimesh.transformations.rotation_matrix(math.radians(rot_deg), [0, 0, 1]))
    tm.apply_translation([dx, dy, 0])
    return tm


# ---------------------------------------------------------------- #281 two-part inlay with gaps
def write_3mf_two_parts(name, a, b, extruder_a, extruder_b, note):
    """2.x-style PrusaSlicer 3MF: one object, two ModelPart volumes with their own extruders."""
    verts = np.vstack([a.vertices, b.vertices])
    faces = np.vstack([a.faces, b.faces + len(a.vertices)])
    vx = "\n".join(f'<vertex x="{v[0]:.6f}" y="{v[1]:.6f}" z="{v[2]:.6f}"/>' for v in verts)
    tx = "\n".join(f'<triangle v1="{f[0]}" v2="{f[1]}" v3="{f[2]}"/>' for f in faces)
    model = ('<?xml version="1.0" encoding="UTF-8"?>\n'
             '<model unit="millimeter" xml:lang="en-US" xmlns="http://schemas.microsoft.com/3dmanufacturing/core/2015/02" '
             'xmlns:slic3rpe="http://schemas.slic3r.org/3mf/2017/06">\n'
             '<metadata name="slic3rpe:Version3mf">1</metadata>\n'
             f'<resources><object id="1" type="model"><mesh><vertices>\n{vx}\n</vertices><triangles>\n{tx}\n</triangles></mesh></object></resources>\n'
             '<build><item objectid="1" transform="1 0 0 0 1 0 0 0 1 125 105 0" printable="1"/></build>\n</model>\n')
    na = len(a.faces)
    cfg = ('<?xml version="1.0" encoding="UTF-8"?>\n<config>\n<object id="1" instances_count="1">\n'
           f'<metadata type="object" key="name" value="{name}"/>\n'
           f'<volume firstid="0" lastid="{na - 1}"><metadata type="volume" key="name" value="body"/>'
           f'<metadata type="volume" key="volume_type" value="ModelPart"/><metadata type="volume" key="extruder" value="{extruder_a}"/></volume>\n'
           f'<volume firstid="{na}" lastid="{len(faces) - 1}"><metadata type="volume" key="name" value="inlay"/>'
           f'<metadata type="volume" key="volume_type" value="ModelPart"/><metadata type="volume" key="extruder" value="{extruder_b}"/></volume>\n'
           '</object>\n</config>\n')
    ct = ('<?xml version="1.0" encoding="UTF-8"?>\n<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">'
          '<Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/>'
          '<Default Extension="model" ContentType="application/vnd.ms-package.3dmanufacturing-3dmodel+xml"/></Types>\n')
    rels = ('<?xml version="1.0" encoding="UTF-8"?>\n<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">'
            '<Relationship Target="/3D/3dmodel.model" Id="rel-1" Type="http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel"/></Relationships>\n')
    path = os.path.join(OUT, name + ".3mf")
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
        for fn, data in (("[Content_Types].xml", ct), ("_rels/.rels", rels), ("3D/3dmodel.model", model),
                         ("Metadata/Slic3r_PE_model.config", cfg)):
            zi = zipfile.ZipInfo(fn, date_time=(2026, 1, 1, 0, 0, 0))
            zi.compress_type = zipfile.ZIP_DEFLATED
            z.writestr(zi, data)
    INDEX[name] = {"file": name + ".3mf", "triangles": int(len(faces)), "note": note}


def inlay(n_pins=24, hole_facets=128, pin_facets=8, r=2.5):
    """Wheel-hub-like disc D70 x 6 with 24 holes (fine facets) and 24 pins (coarse facets,
    inscribed): the faceting leaves a crescent gap of up to r*(1-cos(pi/pin_facets))."""
    body = Manifold.cylinder(6.0, 35.0, 35.0, 256)
    pins = []
    for k in range(n_pins):
        a = 2 * math.pi * k / n_pins
        c = (24 * math.cos(a), 24 * math.sin(a))
        body = body - Manifold.cylinder(6.2, r, r, hole_facets).translate([c[0], c[1], -0.1])
        pins.append(Manifold.cylinder(6.0, r, r, pin_facets).translate([c[0], c[1], 0]))
    return to_trimesh(body), to_trimesh(Manifold.batch_boolean(pins, manifold3d.OpType.Add))


# ---------------------------------------------------------------- #282 CSG T-junctions / zero-area triangles
def tjunction_step(degenerate=False, n=40):
    """A 40 x 20 x 10 block with a row of n small steps on top, whose top face is triangulated
    WITHOUT the step footprint vertices: the step walls end on the long top-face edges
    (T-junctions), as CSG kernels output. degenerate=True closes every T-junction with a
    zero-area triangle instead (collinear vertices), which keeps the edge graph closed."""
    L, W, H, sh = 40.0, 20.0, 10.0, 2.0
    V = []
    F = []

    def v(p):
        V.append(p)
        return len(V) - 1

    # block: bottom and sides as usual; top face split along y=W/2 into two long strips
    b = [v((0, 0, 0)), v((L, 0, 0)), v((L, W, 0)), v((0, W, 0))]
    t = [v((0, 0, H)), v((L, 0, H)), v((L, W, H)), v((0, W, H))]
    F += [(b[0], b[2], b[1]), (b[0], b[3], b[2])]
    for i in range(4):
        j = (i + 1) % 4
        F += [(b[i], b[j], t[j]), (b[i], t[j], t[i])]
    # top face: strip y in [0, y0] and strip y in [y1, W]; between them a band y0..y1 carrying the steps
    y0, y1 = W / 2 - 2, W / 2 + 2
    m0, m1 = v((0, y0, H)), v((L, y0, H))
    n0, n1 = v((0, y1, H)), v((L, y1, H))
    F += [(t[0], t[1], m1), (t[0], m1, m0)]          # strip 1 (long edge m0-m1, no step vertices on it)
    F += [(n0, n1, t[2]), (n0, t[2], t[3])]          # strip 2 (long edge n0-n1)
    # the band: steps of width s with gaps, each step a box sitting on the band; the band's top
    # is triangulated per step/gap using the step vertices (so it is conforming), but the strips
    # are not: their long edges carry no step vertices -> T-junctions along y=y0 and y=y1.
    xs = np.linspace(0, L, 2 * n + 1)
    lo = [v((x, y0, H)) if 0 < i < 2 * n else (m0 if i == 0 else m1) for i, x in enumerate(xs)]
    hi = [v((x, y1, H)) if 0 < i < 2 * n else (n0 if i == 0 else n1) for i, x in enumerate(xs)]
    for i in range(2 * n):
        if i % 2 == 1:  # gap: flat band
            F += [(lo[i], lo[i + 1], hi[i + 1]), (lo[i], hi[i + 1], hi[i])]
        else:  # step: walls and lid
            a, bb_, c, d = lo[i], lo[i + 1], hi[i + 1], hi[i]
            A, B, C, D = (v((V[k][0], V[k][1], H + sh)) for k in (a, bb_, c, d))
            F += [(A, B, C), (A, C, D)]
            F += [(a, bb_, B), (a, B, A), (bb_, c, C), (bb_, C, B), (c, d, D), (c, D, C), (d, a, A), (d, A, D)]
    if degenerate:
        # Close every T-junction with zero-area triangles (three collinear vertices): a fan from
        # the strip edge's start vertex over the band vertices lying on that edge. The edge graph
        # is then closed, but the mesh contains 2 * (2n - 1) degenerate facets.
        for i in range(1, 2 * n):
            F.append((m0, lo[i + 1], lo[i]))
            F.append((n0, hi[i], hi[i + 1]))
    return trimesh.Trimesh(vertices=np.array(V, dtype=float), faces=np.array(F), process=False)


# ---------------------------------------------------------------- #283 touching boxes (skyline-like)
def skyline(nx=26, ny=7, cell=2.0, seed=6159, gap=0.0, drop_facets=0):
    """A contribution-graph-like skyline: nx x ny columns of random height on a base, each a
    separate closed box touching its neighbours face to face (coincident, non-shared
    vertices), as exported by the reporter's generator. gap>0 shrinks every column so
    neighbours do not touch; drop_facets>0 removes facets to make open edges."""
    rng = np.random.default_rng(seed)
    parts = [box(-2, -2, 0, nx * cell + 2, ny * cell + 2, 2.0)]
    for i in range(nx):
        for j in range(ny):
            h = float(rng.integers(0, 12)) * 0.75
            if h > 0:
                parts.append(box(i * cell + gap, j * cell + gap, 2.0, (i + 1) * cell - gap, (j + 1) * cell - gap, 2.0 + h))
    m = concat(parts)
    if drop_facets:
        keep = np.ones(len(m.faces), bool)
        keep[rng.choice(np.arange(12, len(m.faces)), drop_facets, replace=False)] = False
        m = trimesh.Trimesh(vertices=m.vertices, faces=m.faces[keep], process=False)
    return m


# ---------------------------------------------------------------- #284 dense bin
def chip_bin(cells=5, slots_per_cell=12, slot_w=0.9, slot_l=30.0, pitch=42.0, height=20.0):
    """A 5 x 5 storage bin (42 mm cells) with rows of narrow slots in every cell: many thin
    walls and many small islands, the kind of model that makes large G-code."""
    size = cells * pitch - 0.5
    m = Manifold.cube([size, size, height])
    cuts = []
    for cx in range(cells):
        for cy in range(cells):
            x0, y0 = cx * pitch + 4, cy * pitch + 6
            for k in range(slots_per_cell):
                for half in (0, 1):
                    cuts.append(Manifold.cube([slot_w, slot_l / 2 - 1, height]).translate(
                        [x0 + k * (pitch - 8) / slots_per_cell, y0 + half * (slot_l / 2 + 1), 2.0]))
    m = m - Manifold.batch_boolean(cuts, manifold3d.OpType.Add)
    tm = to_trimesh(m)
    tm.apply_translation([-size / 2, -size / 2, 0])
    return tm


# ---------------------------------------------------------------- #285 long part rotated in the volume
def write_3mf_rotated(name, mesh, angle_deg, note):
    """2.x-style 3MF with the rotation (about X) stored in the VOLUME matrix and an identity
    instance, like the reporter's 3.0 project. The instance z is chosen so the lowest edge
    touches the bed. As in files written by PrusaSlicer, the stored vertices are already
    transformed by the volume matrix; the loader uses the matrix to recover the volume."""
    rot = trimesh.transformations.rotation_matrix(math.radians(angle_deg), [1, 0, 0])
    tmp = mesh.copy()
    tmp.apply_transform(rot)
    zmin = tmp.bounds[0][2]
    vx = "\n".join(f'<vertex x="{v[0]:.6f}" y="{v[1]:.6f}" z="{v[2]:.6f}"/>' for v in tmp.vertices)
    tx = "\n".join(f'<triangle v1="{f[0]}" v2="{f[1]}" v3="{f[2]}"/>' for f in mesh.faces)
    r = rot[:3, :3]
    vm = " ".join(f"{x:.12g}" for x in [r[0, 0], r[0, 1], r[0, 2], 0, r[1, 0], r[1, 1], r[1, 2], 0, r[2, 0], r[2, 1], r[2, 2], 0, 0, 0, 0, 1])
    model = ('<?xml version="1.0" encoding="UTF-8"?>\n'
             '<model unit="millimeter" xml:lang="en-US" xmlns="http://schemas.microsoft.com/3dmanufacturing/core/2015/02" '
             'xmlns:slic3rpe="http://schemas.slic3r.org/3mf/2017/06">\n<metadata name="slic3rpe:Version3mf">1</metadata>\n'
             f'<resources><object id="1" type="model"><mesh><vertices>\n{vx}\n</vertices><triangles>\n{tx}\n</triangles></mesh></object></resources>\n'
             f'<build><item objectid="1" transform="1 0 0 0 1 0 0 0 1 125 105 {-zmin:.6f}" printable="1"/></build>\n</model>\n')
    cfg = ('<?xml version="1.0" encoding="UTF-8"?>\n<config>\n<object id="1" instances_count="1">\n'
           f'<metadata type="object" key="name" value="{name}"/>\n'
           f'<volume firstid="0" lastid="{len(mesh.faces) - 1}"><metadata type="volume" key="name" value="part"/>'
           f'<metadata type="volume" key="volume_type" value="ModelPart"/><metadata type="volume" key="matrix" value="{vm}"/></volume>\n'
           '</object>\n</config>\n')
    ct = ('<?xml version="1.0" encoding="UTF-8"?>\n<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">'
          '<Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/>'
          '<Default Extension="model" ContentType="application/vnd.ms-package.3dmanufacturing-3dmodel+xml"/></Types>\n')
    rels = ('<?xml version="1.0" encoding="UTF-8"?>\n<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">'
            '<Relationship Target="/3D/3dmodel.model" Id="rel-1" Type="http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel"/></Relationships>\n')
    with zipfile.ZipFile(os.path.join(OUT, name + ".3mf"), "w", zipfile.ZIP_DEFLATED) as z:
        for fn, data in (("[Content_Types].xml", ct), ("_rels/.rels", rels), ("3D/3dmodel.model", model),
                         ("Metadata/Slic3r_PE_model.config", cfg)):
            zi = zipfile.ZipInfo(fn, date_time=(2026, 1, 1, 0, 0, 0))
            zi.compress_type = zipfile.ZIP_DEFLATED
            z.writestr(zi, data)
    INDEX[name] = {"file": name + ".3mf", "triangles": int(len(mesh.faces)), "note": note,
                   "expected_height": float(tmp.bounds[1][2] - zmin)}


def sweep280():
    """#280 follow-up: the same panel (3 x 2 cells) with the wall width swept around
    4 x 0.9 mm, each at two XY positions."""
    os.makedirs(OUT, exist_ok=True)
    for wall in (3.0, 3.2, 3.3, 3.4, 3.45, 3.5, 3.55, 3.6, 3.65, 3.7):
        for k, (dx, dy) in enumerate([(0.0, 0.0), (0.137, 0.211)]):
            name = f"i280_w{int(round(wall * 100))}_p{k}"
            save(name, hsw_panel(cols=3, rows=2, wall=wall, dx=dx, dy=dy),
                 f"#280: 3x2 panel, wall {wall} mm, shift ({dx}, {dy}) mm")
    with open(os.path.join(OUT, "index280.json"), "w") as f:
        json.dump(INDEX, f, indent=1, sort_keys=True)


def main():
    if len(sys.argv) > 2 and sys.argv[2] == "--sweep280":
        sweep280()
        return
    os.makedirs(OUT, exist_ok=True)
    for n in (32, 64, 96):
        save(f"i279_posts_{n}", grid_posts(n), f"#279: {n}x{n - 1} posts under a slotted plate, touching boxes, axis-aligned")
    save("i279_posts_96_rot0.1", grid_posts(96, rot_deg=0.1), "#279: as posts_96, rotated 0.1 deg (reporter workaround)")
    for n in (32, 64, 96):
        save(f"i279_logpile_{n}", logpile(n), f"#279: manifold log pile of {n} bars per level, 8 levels")
    save("i280_hsw", hsw_panel(), "#280: honeycomb panel, profile 2.9/3.6/1.8 mm walls")
    for k, (dx, dy) in enumerate([(0.137, 0.0), (0.0, 0.211), (0.5, 0.5), (1.3, -0.7)]):
        save(f"i280_hsw_shift{k}", hsw_panel(dx=dx, dy=dy), f"#280: panel shifted by ({dx}, {dy}) mm")
    for rot in (90, 180, 30):
        save(f"i280_hsw_rot{rot}", hsw_panel(rot_deg=rot), f"#280: panel rotated {rot} deg")
    save("i280_hsw_overlap", hsw_panel(overlap_parts=True), "#280: panel as two overlapping halves in one mesh")
    a, b = inlay()
    write_3mf_two_parts("i281_inlay_2ext", a, b, 1, 2, "#281: disc with 24 coarse pins in fine holes, two extruders")
    write_3mf_two_parts("i281_inlay_1ext", a, b, 1, 1, "#281: as above, one extruder")
    save("i282_tjunction", tjunction_step(False), "#282: block with steps, T-junctions along the top face")
    save("i282_tjunction_degenerate", tjunction_step(True), "#282: as above, T-junctions closed by zero-area triangles")
    save("i283_skyline_touching", skyline(), "#283: skyline columns as touching closed boxes")
    save("i283_skyline_gap", skyline(gap=0.0005), "#283: skyline columns 1 um apart")
    save("i283_skyline_open", skyline(drop_facets=40), "#283: touching columns with 40 facets removed (open edges)")
    for s in (6, 12, 24):
        save(f"i284_bin_{s}", chip_bin(slots_per_cell=s), f"#284: 5x5 bin, {s * 2} slots per cell")
    bar = to_trimesh(Manifold.cube([240.0, 110.0, 30.0]).translate([-120, -55, 0]) -
                     Manifold.cube([230.0, 100.0, 30.0]).translate([-115, -50, 3]))
    save("i285_tray", bar, "#285: the tray lying flat (GUI attempt input)")
    write_3mf_rotated("i285_tray_rot45", bar, 45.0, "#285: 240x110x30 tray, rotated 45 deg about X in the volume matrix")
    with open(os.path.join(OUT, "index.json"), "w") as f:
        json.dump(INDEX, f, indent=1, sort_keys=True)
    print(json.dumps({k: v["triangles"] for k, v in INDEX.items()}, indent=1))


if __name__ == "__main__":
    main()
