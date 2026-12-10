#!/usr/bin/env python3
"""Generates the V3 corpus: one plain 3MF per layout, plus layouts.json.

Every object is a simple mesh (box, cylinder) centred on the origin in XY, standing on Z = 0.
A build item per instance places it with a rotation about Z and a translation, so the instance
offset seen by the slicer is the (x, y) given below. Object names come from the 3MF object
"name" attribute; they are what a collision message reports.

Usage: gen_corpus.py <output directory>
"""

import json
import struct
import math
import sys
import zipfile
from pathlib import Path

# Printer keys used by the run scripts. "custom" is the Original Prusa MK2.5S: neither version
# has a gantry geometry for it, so both use the generic extruder_clearance radius/height model.
BEDS = {
    "mk4s": (250, 210),
    "mk39": (250, 210),
    "c1": (250, 220),
    "c1l": (300, 300),
    "xl": (360, 360),
    "mini": (180, 180),
    "custom": (250, 210),
}


def box(name, sx, sy, sz, *instances):
    return {"name": name, "shape": ["box", sx, sy, sz], "instances": list(instances)}


def cyl(name, r, h, *instances):
    return {"name": name, "shape": ["cyl", r, h], "instances": list(instances)}


def at(x, y, rot=0.0):
    return [x, y, rot]


def mixed(prefix, count):
    """A deterministic mixed set of objects, all placed on top of each other at the bed centre;
    only useful as input for --arrange."""
    sizes = [
        ("box", 40, 30, 15), ("cyl", 15, 25), ("box", 20, 20, 60), ("box", 60, 20, 8),
        ("cyl", 10, 40), ("box", 25, 45, 12), ("box", 15, 15, 30), ("cyl", 20, 10),
        ("box", 50, 50, 5), ("box", 30, 10, 20),
    ]
    out = []
    for i in range(count):
        s = sizes[i % len(sizes)]
        name = f"{prefix}{i + 1}"
        if s[0] == "box":
            out.append(box(name, s[1], s[2], s[3], at(0, 0)))
        else:
            out.append(cyl(name, s[1], s[2], at(0, 0)))
    return out


def layouts():
    L = []

    def add(name, printer, objects, note, centre_mixed=False):
        L.append({"name": name, "printer": printer, "objects": objects, "note": note,
                  "centre_mixed": centre_mixed})

    # MK4S: gantry boxes at 11 and 12 mm, nozzle/extruder convex slices up to 32 mm.
    add("mk4s-short-far", "mk4s",
        [box("A", 20, 20, 10, at(40, 105)), box("B", 20, 20, 10, at(210, 105))],
        "two short boxes far apart")
    add("mk4s-short-close", "mk4s",
        [box("A", 20, 20, 10, at(100, 105)), box("B", 20, 20, 10, at(123, 105))],
        "two short boxes 3 mm apart")
    add("mk4s-short-medium", "mk4s",
        [box("A", 20, 20, 10, at(80, 105)), box("B", 20, 20, 10, at(140, 105))],
        "two short boxes 40 mm apart in X")
    add("mk4s-tall-first", "mk4s",
        [box("tall", 20, 20, 60, at(60, 105)), box("short", 20, 20, 8, at(190, 105))],
        "tall box first in the object list, short box later, same Y")
    add("mk4s-short-first", "mk4s",
        [box("short", 20, 20, 8, at(190, 105)), box("tall", 20, 20, 60, at(60, 105))],
        "same as tall-first, short box first in the object list")
    add("mk4s-two-tall", "mk4s",
        [box("tall1", 20, 20, 60, at(40, 105)), box("tall2", 20, 20, 60, at(210, 105))],
        "two boxes taller than the gantry")
    add("mk4s-instances-far", "mk4s",
        [box("part", 20, 20, 10, at(40, 60), at(125, 60), at(210, 60), at(40, 160))],
        "one object, four instances far apart")
    add("mk4s-instances-close", "mk4s",
        [box("part", 20, 20, 10, at(100, 105), at(123, 105))],
        "one object, two instances 3 mm apart")
    add("mk4s-near-bed", "mk4s",
        [box("plate", 230, 190, 4, at(125, 105))],
        "one flat object almost the size of the bed")
    add("mk4s-near-bed-plus", "mk4s",
        [box("plate", 230, 190, 4, at(125, 105)), box("cube", 15, 15, 15, at(125, 105))],
        "almost-bed-size plate plus a cube placed on top of it (arrange needs two beds)")
    add("mk4s-rotated", "mk4s",
        [box("bar", 80, 10, 10, at(100, 105, 45.0)), box("cube", 20, 20, 10, at(160, 105))],
        "a bar rotated 45 degrees next to a cube")
    add("mk4s-mixed8", "mk4s", mixed("m", 8), "8 mixed objects, for arrange", True)

    # CORE One: box over the whole bed above 170 mm.
    add("c1-tall-first", "c1",
        [box("tower", 20, 20, 200, at(60, 110)), box("base", 30, 30, 5, at(190, 110))],
        "tower taller than 170 mm printed first, #96-like")
    add("c1-short-first", "c1",
        [box("base", 30, 30, 5, at(190, 110)), box("tower", 20, 20, 200, at(60, 110))],
        "same, short object first")
    add("c1-two-medium", "c1",
        [box("mid1", 20, 20, 150, at(40, 110)), box("mid2", 20, 20, 150, at(210, 110))],
        "two objects between the 120 and 170 mm boxes")
    add("c1-mixed10", "c1", mixed("m", 10), "10 mixed objects, for arrange", True)

    # CORE One L.
    add("c1l-close", "c1l",
        [box("A", 25, 25, 20, at(140, 150)), box("B", 25, 25, 20, at(168, 150))],
        "two boxes 3 mm apart")
    add("c1l-tall-first", "c1l",
        [box("tower", 20, 20, 220, at(80, 150)), box("base", 30, 30, 5, at(230, 150))],
        "tower taller than 185 mm printed first")

    # XL (single tool profile).
    add("xl-close", "xl",
        [box("A", 25, 25, 20, at(170, 180)), box("B", 25, 25, 20, at(198, 180))],
        "two boxes 3 mm apart")
    add("xl-tall-first", "xl",
        [box("tower", 20, 20, 250, at(90, 180)), box("base", 30, 30, 5, at(280, 180))],
        "tower taller than 220 mm printed first")
    add("xl-mixed6", "xl", mixed("m", 6), "6 mixed objects, for arrange", True)

    # MINI: boxes at 22 and 100 mm.
    add("mini-tall-first", "mini",
        [cyl("tower", 10, 120, at(50, 90)), box("base", 25, 25, 5, at(140, 90))],
        "cylinder taller than 100 mm printed first")
    add("mini-close", "mini",
        [cyl("A", 10, 15, at(80, 90)), cyl("B", 10, 15, at(103, 90))],
        "two cylinders 3 mm apart")

    # MK3.9.
    add("mk39-tall-first", "mk39",
        [box("tall", 20, 20, 60, at(60, 105)), box("short", 20, 20, 8, at(190, 105))],
        "tall box first, short later")
    add("mk39-close", "mk39",
        [box("A", 20, 20, 10, at(100, 105)), box("B", 20, 20, 10, at(123, 105))],
        "two short boxes 3 mm apart")

    # Custom printer: no gantry model, generic radius/height model.
    add("custom-close", "custom",
        [box("A", 20, 20, 10, at(100, 105)), box("B", 20, 20, 10, at(130, 105))],
        "two boxes 10 mm apart (inside extruder_clearance_radius)")
    add("custom-far", "custom",
        [box("A", 20, 20, 10, at(40, 105)), box("B", 20, 20, 10, at(210, 105))],
        "two boxes far apart")
    add("custom-tall-first", "custom",
        [box("tall", 20, 20, 60, at(60, 105)), box("short", 20, 20, 8, at(190, 105))],
        "tall box (above extruder_clearance_height) first")
    add("custom-mixed6", "custom", mixed("m", 6), "6 mixed objects, for arrange", True)
    return L


def mesh(shape):
    if shape[0] == "box":
        sx, sy, sz = shape[1:]
        hx, hy = sx / 2, sy / 2
        v = [(-hx, -hy, 0), (hx, -hy, 0), (hx, hy, 0), (-hx, hy, 0),
             (-hx, -hy, sz), (hx, -hy, sz), (hx, hy, sz), (-hx, hy, sz)]
        t = [(0, 2, 1), (0, 3, 2), (4, 5, 6), (4, 6, 7), (0, 1, 5), (0, 5, 4),
             (1, 2, 6), (1, 6, 5), (2, 3, 7), (2, 7, 6), (3, 0, 4), (3, 4, 7)]
        return v, t
    r, h = shape[1:]
    n = 32
    v = [(0, 0, 0), (0, 0, h)]
    for i in range(n):
        a = 2 * math.pi * i / n
        v.append((r * math.cos(a), r * math.sin(a), 0))
        v.append((r * math.cos(a), r * math.sin(a), h))
    t = []
    for i in range(n):
        b0, t0 = 2 + 2 * i, 3 + 2 * i
        b1, t1 = 2 + 2 * ((i + 1) % n), 3 + 2 * ((i + 1) % n)
        t += [(0, b1, b0), (1, t0, t1), (b0, b1, t1), (b0, t1, t0)]
    return v, t


def write_3mf(path, layout):
    bed = BEDS[layout["printer"]]
    objs, items = [], []
    for idx, o in enumerate(layout["objects"], start=1):
        v, t = mesh(o["shape"])
        vs = "".join(f'<vertex x="{x:.4f}" y="{y:.4f}" z="{z:.4f}"/>' for x, y, z in v)
        ts = "".join(f'<triangle v1="{a}" v2="{b}" v3="{c}"/>' for a, b, c in t)
        objs.append(f'<object id="{idx}" name="{o["name"]}" type="model"><mesh>'
                    f'<vertices>{vs}</vertices><triangles>{ts}</triangles></mesh></object>')
        for x, y, rot in o["instances"]:
            if layout["centre_mixed"]:
                x, y = bed[0] / 2, bed[1] / 2
            c, s = math.cos(math.radians(rot)), math.sin(math.radians(rot))
            tr = f"{c:.6f} {s:.6f} 0 {-s:.6f} {c:.6f} 0 0 0 1 {x:.4f} {y:.4f} 0"
            items.append(f'<item objectid="{idx}" transform="{tr}"/>')
    model = ('<?xml version="1.0" encoding="UTF-8"?>\n'
             '<model unit="millimeter" xml:lang="en-US" '
             'xmlns="http://schemas.microsoft.com/3dmanufacturing/core/2015/02">'
             f'<resources>{"".join(objs)}</resources><build>{"".join(items)}</build></model>\n')
    ct = ('<?xml version="1.0" encoding="UTF-8"?>\n<Types xmlns="http://schemas.openxmlformats.org/'
          'package/2006/content-types"><Default Extension="rels" ContentType="application/'
          'vnd.openxmlformats-package.relationships+xml"/><Default Extension="model" '
          'ContentType="application/vnd.ms-package.3dmanufacturing-3dmodel+xml"/></Types>\n')
    rels = ('<?xml version="1.0" encoding="UTF-8"?>\n<Relationships xmlns="http://schemas.'
            'openxmlformats.org/package/2006/relationships"><Relationship Target="/3D/3dmodel.model"'
            ' Id="rel0" Type="http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel"/>'
            '</Relationships>\n')
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
        for name, data in (("[Content_Types].xml", ct), ("_rels/.rels", rels),
                           ("3D/3dmodel.model", model)):
            info = zipfile.ZipInfo(name, date_time=(2026, 1, 1, 0, 0, 0))
            info.compress_type = zipfile.ZIP_DEFLATED
            z.writestr(info, data)


def write_stls(directory, layout):
    """One binary STL per object, at its first instance's place and rotation, for the CLI arrange
    (both CLIs only arrange non-project inputs). An object with several instances is written once;
    the run scripts pass --duplicate <count> for it."""
    directory.mkdir(parents=True, exist_ok=True)
    names = []
    for o in layout["objects"]:
        v, t = mesh(o["shape"])
        x, y, rot = o["instances"][0]
        c, s = math.cos(math.radians(rot)), math.sin(math.radians(rot))
        v = [(c * a - s * b + x, s * a + c * b + y, z) for a, b, z in v]
        data = bytearray(b"\0" * 80) + struct.pack("<I", len(t))
        for i, j, k in t:
            data += struct.pack("<3f", 0, 0, 0)
            for p in (v[i], v[j], v[k]):
                data += struct.pack("<3f", *p)
            data += b"\0\0"
        (directory / f'{o["name"]}.stl').write_bytes(bytes(data))
        names.append(o["name"])
    layout["stl_files"] = names
    layout["duplicate"] = len(layout["objects"][0]["instances"]) if len(layout["objects"]) == 1 else 1


def main():
    out = Path(sys.argv[1])
    out.mkdir(parents=True, exist_ok=True)
    all_layouts = layouts()
    for layout in all_layouts:
        write_3mf(out / f'{layout["name"]}.3mf', layout)
        write_stls(out / layout["name"], layout)
    (out / "layouts.json").write_text(json.dumps(all_layouts, indent=1) + "\n")
    print(f"{len(all_layouts)} layouts written")


if __name__ == "__main__":
    main()
