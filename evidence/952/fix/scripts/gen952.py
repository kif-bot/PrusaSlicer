#!/usr/bin/env python3
"""Generate the tiny 3MF inputs of the #952 check (standard library only).

Every model is one tetrahedron (4 triangles, 10 mm) unless noted. Four families:
  L_*  2.x-style 3MF ("Application" PrusaSlicer-2.9.0, so the legacy reader loads it) with a
       painting string in the triangle attribute slic3rpe:mmu_segmentation of triangle 0;
  N_*  3.0-style 3MF (no legacy metadata) with Metadata/Slic3r_facets_annotation.json;
  T_*  plain 3MF whose build item has the given transform;
  E_*  plain 3MF with an object whose mesh has no triangles, referenced by a build item,
       next to a valid object.
Usage: gen952.py <out dir> [--fix-cases]; writes <name>.3mf and cases952.txt (name|expectation).\nWith --fix-cases, two transformation cases added for the fix check are written as well.
"""
import json, os, sys, zipfile

CT = ('<?xml version="1.0" encoding="UTF-8"?>\n'
      '<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">'
      '<Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/>'
      '<Default Extension="model" ContentType="application/vnd.ms-package.3dmanufacturing-3dmodel+xml"/>'
      '<Default Extension="json" ContentType="application/json"/>'
      '</Types>')
RELS = ('<?xml version="1.0" encoding="UTF-8"?>\n'
        '<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">'
        '<Relationship Target="/3D/3dmodel.model" Id="rel-1" '
        'Type="http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel"/></Relationships>')

V = [(0, 0, 0), (10, 0, 0), (0, 10, 0), (0, 0, 10)]
T = [(0, 2, 1), (0, 1, 3), (1, 2, 3), (0, 3, 2)]   # outward normals


def mesh(tri_attrs=None, verts=V, tris=T):
    tri_attrs = tri_attrs or {}
    vs = "".join('<vertex x="%g" y="%g" z="%g"/>' % v for v in verts)
    ts = ""
    for i, t in enumerate(tris):
        extra = "".join(' %s="%s"' % kv for kv in tri_attrs.get(i, {}).items())
        ts += '<triangle v1="%d" v2="%d" v3="%d"%s/>' % (t + (extra,))
    return "<mesh><vertices>%s</vertices><triangles>%s</triangles></mesh>" % (vs, ts)


def model(objects, items, metadata=()):
    md = "".join('<metadata name="%s">%s</metadata>' % m for m in metadata)
    objs = "".join('<object id="%d" type="model">%s</object>' % (oid, body) for oid, body in objects)
    its = "".join('<item objectid="%d"%s/>' % (oid, ' transform="%s"' % tr if tr else "") for oid, tr in items)
    return ('<?xml version="1.0" encoding="UTF-8"?>\n'
            '<model unit="millimeter" xml:lang="en-US" '
            'xmlns="http://schemas.microsoft.com/3dmanufacturing/core/2015/02" '
            'xmlns:slic3rpe="http://schemas.slic3r.org/3mf/2017/06">'
            '%s<resources>%s</resources><build>%s</build></model>' % (md, objs, its))


def write(path, model_xml, extra=()):
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("[Content_Types].xml", CT)
        z.writestr("_rels/.rels", RELS)
        z.writestr("3D/3dmodel.model", model_xml)
        for name, data in extra:
            z.writestr(name, data)


PLACE = "1 0 0 0 1 0 0 0 1 100 100 0"
LEGACY_MD = (("slic3rpe:Version3mf", "1"), ("Application", "PrusaSlicer-2.9.0"),
             ("slic3rpe:MmPaintingVersion", "1"), ("slic3rpe:FdmSupportsPaintingVersion", "1"))

# name: (painting string, expectation)
LEGACY = {
    "L_ok_4":    ("4", "control: valid leaf, state 1 -> loads"),
    "L_trunc_C": ("C", "ASSERT TriangleSelector.cpp:50 (leaf needs a second nibble)"),
    "L_hex_Z":   ("Z", "ASSERT FacetsAnnotation.cpp:113 (not a hex digit)"),
    "L_hex_c":   ("c", "ASSERT FacetsAnnotation.cpp:113 (lowercase)"),
    "L_wide_FFEC": ("FFEC", "state 17+255=272 is cast to uint8 (16) before the ASSERT at :67 -> expect no abort"),
    "L_split_1": ("1", "split code with no children: no load ASSERT; probe only"),
}
NEW = {
    "N_ok_4":     ([(0, "4")], "control: valid -> loads"),
    "N_trunc_C":  ([(0, "C")], "ASSERT TriangleSelector.cpp:50"),
    "N_hex_c":    ([(0, "c")], "ASSERT FacetsAnnotation.cpp:113"),
    "N_order_10": ([(1, "4"), (0, "4")], "ASSERT FacetsAnnotation.cpp:101 (ids not ascending)"),
    "N_tri_99":   ([(99, "4")], "triangle id out of range: no ASSERT on load; probe only"),
}
TRANSFORM = {
    "T_ok":   (PLACE, "control: loads and saves"),
    "T_zero": ("0 0 0 0 0 0 0 0 0 100 100 0", "loads; ASSERT Model3mf.cpp:1450 on --export-3mf"),
    "T_nan":  ("nan 0 0 0 1 0 0 0 1 100 100 0", "loads; ASSERT Model3mf.cpp:1450 on --export-3mf"),
    "T_flat": ("1 0 0 0 1 0 0 0 0 100 100 0", "zero z scale; ASSERT Model3mf.cpp:1450 on --export-3mf"),
}


def main():
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    cases = []
    for n, (s, exp) in LEGACY.items():
        attrs = {0: {"slic3rpe:mmu_segmentation": s}}
        write(os.path.join(out, n + ".3mf"), model([(1, mesh(attrs))], [(1, PLACE)], LEGACY_MD))
        cases.append((n, exp))
    for n, (entries, exp) in NEW.items():
        facets = [{"id": 1, "mmSegmentationFacetsVersion": 1,
                   "mmSegmentationFacets": [{"triangle": t, "dividing": d} for t, d in entries]}]
        write(os.path.join(out, n + ".3mf"), model([(1, mesh())], [(1, PLACE)]),
              [("Metadata/Slic3r_facets_annotation.json", json.dumps(facets))])
        cases.append((n, exp))
    for n, (tr, exp) in TRANSFORM.items():
        write(os.path.join(out, n + ".3mf"), model([(1, mesh())], [(1, tr)]))
        cases.append((n, exp))
    write(os.path.join(out, "E_empty.3mf"),
          model([(1, mesh()), (2, mesh(verts=V, tris=[]))], [(1, PLACE), (2, "1 0 0 0 1 0 0 0 1 130 100 0")]))
    cases.append(("E_empty", "object with no triangles referenced by an item (CLI side of C1)"))
    if "--fix-cases" in sys.argv[2:]:
        # Added for the fix check (evidence/952/fix); not run on master in evidence/952.
        comp = '<components><component objectid="1" transform="nan 0 0 0 1 0 0 0 1 0 0 0"/>' \
               '<component objectid="1" transform="1 0 0 0 1 0 0 0 1 20 0 0"/></components>'
        write(os.path.join(out, "T_comp_nan.3mf"), model([(1, mesh()), (2, comp)], [(2, PLACE)]))
        cases.append(("T_comp_nan", "component transform with nan, next to a valid component"))
        write(os.path.join(out, "LT_nan.3mf"), model([(1, mesh())], [(1, "nan 0 0 0 1 0 0 0 1 100 100 0")], LEGACY_MD))
        cases.append(("LT_nan", "2.x-style 3MF, item transform with nan"))
    with open(os.path.join(out, "cases952.txt"), "w") as f:
        for n, exp in cases:
            f.write("%s|%s\n" % (n, exp))


if __name__ == "__main__":
    main()
