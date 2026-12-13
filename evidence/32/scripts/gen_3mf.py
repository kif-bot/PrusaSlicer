#!/usr/bin/env python3
"""Generated 3MF projects for the E32 triage, in the 2.9 (legacy) 3MF layout, without a print configuration: the
profiles are given on the command line, 2.9.6 and 3.0 read the same files.

Usage: python3 -B gen_3mf.py <out-dir>

two_tools.3mf           40 x 40 x 20 mm box of two parts, the left one on tool 1, the right one on tool 2: a tool
                        change on every layer (#274).
five_tools.3mf          the same box of five 8 mm wide parts on tools 1 to 5.
ranges_<n>.3mf          20 mm cube with ten 2 mm height ranges, the extruder of range i is tool 1 + i % n
                        (n = 2, 6, 7, 8; #277, the layout of the upstream report: a cube, 2 mm ranges, one tool per range).
painted_<where>_<s>.3mf 40 x 40 x 20 mm box on tool 1, painted with extruder <s> (3 = the first id after two
                        physical tools, 9 = after eight: a virtual extruder of the loaded configuration on the
                        XL 2T and the INDX 8T) on: `top` the top face,
                        `side` the +X face, `both` the top and the +X face (#276).
"""
import os
import sys
import zipfile


def box(x0, y0, z0, x1, y1, z1):
    v = [(x, y, z) for z in (z0, z1) for y in (y0, y1) for x in (x0, x1)]
    # Faces: bottom (0, 1), top (2, 3), -Y (4, 5), +Y (6, 7), -X (8, 9), +X (10, 11).
    t = [(0, 2, 1), (1, 2, 3), (4, 5, 6), (5, 7, 6), (0, 1, 4), (1, 5, 4), (2, 6, 3), (3, 6, 7), (0, 4, 2), (2, 4, 6),
         (1, 3, 5), (3, 7, 5)]
    return v, t


TOP = (2, 3)
PLUS_X = (10, 11)


def paint_code(state):
    """The TriangleSelector serialization of an unsplit triangle in `state`, as the 3MF stores it."""
    if state < 3:
        return "%X" % (state << 2)
    # States from 3 on: the nibble 0b1100, then the state - 3 in the next nibble; the string is reversed.
    return "%X%X" % (state - 3, 0b1100)


def write_3mf(path, name, volumes, paint=None, ranges=None):
    """volumes: [(name, extruder, (vertices, triangles))]; paint: {triangle index in the object: state};
    ranges: [(min_z, max_z, extruder)]."""
    verts, tris, cfg = [], [], []
    for vname, ext, (v, t) in volumes:
        # Extruder 0: the part keeps the extruder of the object, so that the height ranges apply.
        extruder = f'   <metadata type="volume" key="extruder" value="{ext}"/>\n' if ext else ""
        base = len(verts)
        first = len(tris)
        verts += v
        tris += [(a + base, b + base, c + base) for a, b, c in t]
        cfg.append(f'''  <volume firstid="{first}" lastid="{len(tris) - 1}">
   <metadata type="volume" key="name" value="{vname}"/>
   <metadata type="volume" key="volume_type" value="ModelPart"/>
   <metadata type="volume" key="matrix" value="1 0 0 0 0 1 0 0 0 0 1 0 0 0 0 1"/>
{extruder}   <mesh edges_fixed="0" degenerate_facets="0" facets_removed="0" facets_reversed="0" backwards_edges="0"/>
  </volume>''')
    model = ['<?xml version="1.0" encoding="UTF-8"?>',
             '<model unit="millimeter" xml:lang="en-US" xmlns="http://schemas.microsoft.com/3dmanufacturing/core/2015/02"'
             ' xmlns:slic3rpe="http://schemas.slic3r.org/3mf/2017/06">',
             ' <metadata name="slic3rpe:Version3mf">1</metadata>']
    if paint:
        model.append(' <metadata name="slic3rpe:MmPaintingVersion">1</metadata>')
    model += [' <resources>', '  <object id="1" type="model">', '   <mesh>', '    <vertices>']
    model += [f'     <vertex x="{x:.6f}" y="{y:.6f}" z="{z:.6f}"/>' for x, y, z in verts]
    model += ['    </vertices>', '    <triangles>']
    for i, (a, b, c) in enumerate(tris):
        extra = f' slic3rpe:mmu_segmentation="{paint_code(paint[i])}"' if paint and i in paint else ""
        model.append(f'     <triangle v1="{a}" v2="{b}" v3="{c}"{extra}/>')
    model += ['    </triangles>', '   </mesh>', '  </object>', ' </resources>', ' <build>',
              '  <item objectid="1" transform="1 0 0 0 1 0 0 0 1 120 100 0" printable="1"/>', ' </build>', '</model>']
    mcfg = ['<?xml version="1.0" encoding="UTF-8"?>', '<config>', ' <object id="1" instances_count="1">',
            f'  <metadata type="object" key="name" value="{name}"/>'] + cfg + [' </object>', '</config>']
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("[Content_Types].xml",
                   '<?xml version="1.0" encoding="UTF-8"?>\n<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">'
                   '<Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/>'
                   '<Default Extension="model" ContentType="application/vnd.ms-package.3dmanufacturing-3dmodel+xml"/></Types>')
        z.writestr("_rels/.rels",
                   '<?xml version="1.0" encoding="UTF-8"?>\n<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">'
                   '<Relationship Target="/3D/3dmodel.model" Id="rel-1" Type="http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel"/>'
                   '</Relationships>')
        z.writestr("3D/3dmodel.model", "\n".join(model))
        z.writestr("Metadata/Slic3r_PE_model.config", "\n".join(mcfg))
        if ranges:
            r = ['<?xml version="1.0" encoding="utf-8"?>', '<objects>', ' <object id="1">']
            for lo, hi, ext in ranges:
                r += [f'  <range min_z="{lo:.6f}" max_z="{hi:.6f}">', f'   <option opt_key="extruder">{ext}</option>',
                      '   <option opt_key="layer_height">0.2</option>', '  </range>']
            r += [' </object>', '</objects>']
            z.writestr("Metadata/Prusa_Slicer_layer_config_ranges.xml", "\n".join(r))


def main():
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    write_3mf(os.path.join(out, "two_tools.3mf"), "two_tools",
              [("left", 1, box(0, 0, 0, 20, 40, 20)), ("right", 2, box(20, 0, 0, 40, 40, 20))])
    write_3mf(os.path.join(out, "five_tools.3mf"), "five_tools",
              [(f"part{i + 1}", i + 1, box(8 * i, 0, 0, 8 * (i + 1), 40, 20)) for i in range(5)])
    for n in (2, 6, 7, 8):
        write_3mf(os.path.join(out, f"ranges_{n}.3mf"), f"ranges_{n}", [("cube", 0, box(0, 0, 0, 20, 20, 20))],
                  ranges=[(2.0 * i, 2.0 * (i + 1), 1 + i % n) for i in range(10)])
    for where, faces in (("top", TOP), ("side", PLUS_X), ("both", TOP + PLUS_X)):
        for state in (2, 3, 9):
            write_3mf(os.path.join(out, f"painted_{where}_{state}.3mf"), f"painted_{where}_{state}",
                      [("box", 1, box(0, 0, 0, 40, 40, 20))], paint={i: state for i in faces})


if __name__ == "__main__":
    main()
