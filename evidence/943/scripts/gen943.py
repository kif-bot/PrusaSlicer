#!/usr/bin/env python3
"""#943: generated boxes at the edge of the MK3S bed (250 x 210 mm, max print height 210 mm).

Boxes centred on the bed by the CLI (--center 125,105), 0.05 mm inside and 0.05 mm outside the bed
in X, in Y and in Z, and two plain 3MF files whose build item places a 20 x 20 x 5 mm box with its
+X face 0.05 mm inside or outside the bed edge (sliced with --dont-arrange, no --center).
Only the standard library is used. Usage: python3 -B gen943.py [outdir]
"""
import json
import os
import struct
import sys
import zipfile

OUT = sys.argv[1] if len(sys.argv) > 1 else "models943"
os.makedirs(OUT, exist_ok=True)
INDEX = {}

FACES = [(0, 2, 1), (0, 3, 2), (4, 5, 6), (4, 6, 7), (0, 1, 5), (0, 5, 4),
         (1, 2, 6), (1, 6, 5), (2, 3, 7), (2, 7, 6), (3, 0, 4), (3, 4, 7)]


def box_vertices(x0, y0, z0, x1, y1, z1):
    return [(x0, y0, z0), (x1, y0, z0), (x1, y1, z0), (x0, y1, z0),
            (x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1)]


def write_stl(name, size, note):
    sx, sy, sz = size
    v = box_vertices(-sx / 2, -sy / 2, 0.0, sx / 2, sy / 2, sz)
    with open(os.path.join(OUT, name + ".stl"), "wb") as f:
        f.write(b"\0" * 80 + struct.pack("<I", len(FACES)))
        for a, b, c in FACES:
            f.write(struct.pack("<3f", 0, 0, 0))
            for i in (a, b, c):
                f.write(struct.pack("<3f", *v[i]))
            f.write(b"\0\0")
    INDEX[name] = {"file": name + ".stl", "size": list(size), "note": note}


def write_3mf(name, x_max, note, size=(20.0, 20.0, 5.0), y_center=105.0):
    sx, sy, sz = size
    v = box_vertices(-sx / 2, -sy / 2, 0.0, sx / 2, sy / 2, sz)
    vx = "\n".join(f'<vertex x="{p[0]:.6f}" y="{p[1]:.6f}" z="{p[2]:.6f}"/>' for p in v)
    tx = "\n".join(f'<triangle v1="{a}" v2="{b}" v3="{c}"/>' for a, b, c in FACES)
    tx_offset = x_max - sx / 2
    model = ('<?xml version="1.0" encoding="UTF-8"?>\n'
             '<model unit="millimeter" xml:lang="en-US" xmlns="http://schemas.microsoft.com/3dmanufacturing/core/2015/02">\n'
             f'<resources><object id="1" type="model"><mesh><vertices>\n{vx}\n</vertices><triangles>\n{tx}\n</triangles></mesh></object></resources>\n'
             f'<build><item objectid="1" transform="1 0 0 0 1 0 0 0 1 {tx_offset:.6f} {y_center:.6f} 0"/></build>\n</model>\n')
    ct = ('<?xml version="1.0" encoding="UTF-8"?>\n<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">'
          '<Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/>'
          '<Default Extension="model" ContentType="application/vnd.ms-package.3dmanufacturing-3dmodel+xml"/></Types>\n')
    rels = ('<?xml version="1.0" encoding="UTF-8"?>\n<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">'
            '<Relationship Target="/3D/3dmodel.model" Id="rel-1" Type="http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel"/></Relationships>\n')
    with zipfile.ZipFile(os.path.join(OUT, name + ".3mf"), "w", zipfile.ZIP_DEFLATED) as z:
        for fn, data in (("[Content_Types].xml", ct), ("_rels/.rels", rels), ("3D/3dmodel.model", model)):
            zi = zipfile.ZipInfo(fn, date_time=(2026, 1, 1, 0, 0, 0))
            zi.compress_type = zipfile.ZIP_DEFLATED
            z.writestr(zi, data)
    INDEX[name] = {"file": name + ".3mf", "size": list(size), "x_range": [x_max - sx, x_max], "note": note}


write_stl("e943_x249.9", (249.9, 50.0, 5.0), "X 0.05..249.95 when centred at 125: inside")
write_stl("e943_x250.1", (250.1, 50.0, 5.0), "X -0.05..250.05 when centred at 125: 0.05 mm outside on both sides")
write_stl("e943_y209.9", (50.0, 209.9, 5.0), "Y 0.05..209.95 when centred at 105: inside")
write_stl("e943_y210.1", (50.0, 210.1, 5.0), "Y -0.05..210.05 when centred at 105: 0.05 mm outside on both sides")
write_stl("e943_z209.9", (20.0, 20.0, 209.9), "209.9 mm tall: inside the 210 mm print height")
write_stl("e943_z210.1", (20.0, 20.0, 210.1), "210.1 mm tall: 0.1 mm above the 210 mm print height")
write_3mf("e943_edge_in", 249.95, "plain 3MF, box at X 229.95..249.95 (0.05 mm inside the +X edge)")
write_3mf("e943_edge_out", 250.05, "plain 3MF, box at X 230.05..250.05 (0.05 mm outside the +X edge)")
with open(os.path.join(OUT, "index943.json"), "w") as f:
    json.dump(INDEX, f, indent=1, sort_keys=True)
print(json.dumps(sorted(INDEX)))
