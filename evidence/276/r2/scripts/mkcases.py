#!/usr/bin/env python3
"""Corpus cases of #276 r2 from the 3.0 projects of a box painted on +X.

Usage: python3 -B mkcases.py <proj dir> <out dir>

- `*-side-2-fz`: painted with physical tool 2 and with fuzzy skin on the same side (no virtual extruder).
- `*-side-ve-fz`: painted with the virtual extruder and with fuzzy skin on the same side.
- `*-side-2-vedef`: painted with physical tool 2, the virtual extruder of the `-ve` project defined but not used.
"""
import json
import os
import re
import sys
import zipfile

FUZZY = "4"  # TriangleSelector serialization of an unsplit triangle painted with fuzzy skin


def plus_x_triangles(model_xml):
    vertices = [tuple(float(v) for v in m) for m in
                re.findall(r'<vertex x="([^"]+)" y="([^"]+)" z="([^"]+)"', model_xml)]
    out = []
    for index, (a, b, c) in enumerate(re.findall(r'<triangle v1="(\d+)" v2="(\d+)" v3="(\d+)"', model_xml)):
        p, q, r = (vertices[int(i)] for i in (a, b, c))
        u = [q[k] - p[k] for k in range(3)]
        v = [r[k] - p[k] for k in range(3)]
        n = (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
        if n[0] > 0.99 * sum(x * x for x in n) ** 0.5:
            out.append(index)
    return out


def write(src, dst, fuzzy, virtual_from=None):
    virtual = None
    if virtual_from:
        with zipfile.ZipFile(virtual_from) as z:
            virtual = json.loads(z.read("Metadata/PrusaSlicer3_project.json"))["config_containers"][0]["virtual_extruders"]
    with zipfile.ZipFile(src) as zin, zipfile.ZipFile(dst, "w", zipfile.ZIP_DEFLATED) as zout:
        triangles = plus_x_triangles(zin.read("3D/3dmodel.model").decode())
        assert len(triangles) == 2, triangles
        for item in zin.infolist():
            data = zin.read(item.filename)
            if item.filename == "Metadata/Slic3r_facets_annotation.json" and fuzzy:
                d = json.loads(data)
                assert len(d) == 1
                d[0]["fuzzySkinFacets"] = [{"triangle": t, "dividing": FUZZY} for t in triangles]
                d[0]["fuzzySkinFacetsVersion"] = 1
                data = json.dumps(d, indent=1).encode()
            elif item.filename == "Metadata/PrusaSlicer3_project.json" and virtual:
                d = json.loads(data)
                d["config_containers"][0]["virtual_extruders"] = virtual
                data = json.dumps(d, indent=1).encode()
            zout.writestr(item, data)
    print(dst)


def main():
    src, out = sys.argv[1], sys.argv[2]
    for printer in ("xl", "indx"):
        p = lambda name: os.path.join(src, f"{printer}-{name}.3mf")
        o = lambda name: os.path.join(out, f"{printer}-{name}.3mf")
        write(p("side-2"), o("side-2-fz"), True)
        write(p("side-ve"), o("side-ve-fz"), True)
        write(p("side-2"), o("side-2-vedef"), False, p("side-ve"))


if __name__ == "__main__":
    main()
