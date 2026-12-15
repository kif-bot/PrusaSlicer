#!/usr/bin/env python3
"""A box on the INDX 8T painted on its four sides with three virtual extruders and one physical extruder (#276 r2).

Usage: python3 -B mkgrowth.py <in.3mf> <out.3mf>

<in.3mf> is the 3.0 project of a box painted with extruder 2 (`proj/indx-side-2.3mf`). The sides are painted:
+X virtual extruder 9 (tools 1 and 2), -X virtual extruder 10 (tools 3 and 4), +Y virtual extruder 11 (tools 1, 2
and 3), -Y physical tool 4. The virtual extruders use 4 physical tools.
"""
import json
import re
import sys
import zipfile

VIRTUAL = [
    {"color": "#80FF80", "components": [{"extruder": 1, "ratio": 0.5}, {"extruder": 2, "ratio": 0.5}],
     "id": 9, "kind": "fullspectrum"},
    {"color": "#8080FF", "components": [{"extruder": 3, "ratio": 0.5}, {"extruder": 4, "ratio": 0.5}],
     "id": 10, "kind": "fullspectrum"},
    {"color": "#FF8080", "components": [{"extruder": 1, "ratio": 0.5}, {"extruder": 2, "ratio": 0.25},
                                        {"extruder": 3, "ratio": 0.25}],
     "id": 11, "kind": "fullspectrum"},
]
SIDES = {(1, 0): 9, (-1, 0): 10, (0, 1): 11, (0, -1): 4}


def paint_code(state):
    """The TriangleSelector serialization of an unsplit triangle in `state`."""
    if state < 3:
        return "%X" % (state << 2)
    return "%X%X" % (state - 3, 0b1100)


def normals(model_xml):
    vertices = [tuple(float(v) for v in m) for m in
                re.findall(r'<vertex x="([^"]+)" y="([^"]+)" z="([^"]+)"', model_xml)]
    out = []
    for a, b, c in re.findall(r'<triangle v1="(\d+)" v2="(\d+)" v3="(\d+)"', model_xml):
        p, q, r = (vertices[int(i)] for i in (a, b, c))
        u = [q[k] - p[k] for k in range(3)]
        v = [r[k] - p[k] for k in range(3)]
        n = (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
        length = sum(x * x for x in n) ** 0.5
        out.append(tuple(x / length for x in n))
    return out


def main():
    src, dst = sys.argv[1], sys.argv[2]
    with zipfile.ZipFile(src) as zin, zipfile.ZipFile(dst, "w", zipfile.ZIP_DEFLATED) as zout:
        model_normals = normals(zin.read("3D/3dmodel.model").decode())
        for item in zin.infolist():
            data = zin.read(item.filename)
            if item.filename == "Metadata/PrusaSlicer3_project.json":
                d = json.loads(data)
                d["config_containers"][0]["virtual_extruders"] = VIRTUAL
                data = json.dumps(d, indent=1).encode()
            elif item.filename == "Metadata/Slic3r_facets_annotation.json":
                d = json.loads(data)
                assert len(d) == 1
                facets = []
                for index, n in enumerate(model_normals):
                    for (x, y), state in SIDES.items():
                        if abs(n[0] - x) < 1e-3 and abs(n[1] - y) < 1e-3:
                            facets.append({"triangle": index, "dividing": paint_code(state)})
                assert len(facets) == 8, facets
                d[0]["mmSegmentationFacets"] = facets
                data = json.dumps(d, indent=1).encode()
            zout.writestr(item, data)
    print(f"{dst}: 4 sides painted")


if __name__ == "__main__":
    main()
