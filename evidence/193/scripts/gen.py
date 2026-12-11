#!/usr/bin/env python3
"""Make the #193 corpus projects from the issue's 2.x project.

i193.3mf: the issue's project; printer name and model (XLIS -> XL5IS) of the 5-tool XL, ASCII G-code.
t2h*.3mf: the same printer and settings with the model replaced by two boxes, 20 x 20 x 20 mm on
extruder 1 and 20 x 20 x 30 mm on extruder 2, 2 skirt loops on every layer, support off or on.
Usage: gen.py <issue project.3mf> <output dir>
"""
import re
import sys
import zipfile

PRINTER = "Original Prusa XL - 5T Input Shaper 0.4 nozzle"


def set_keys(config, keys):
    for k, v in keys.items():
        config, n = re.subn(r"^; %s = .*$" % re.escape(k), "; %s = %s" % (k, v), config, flags=re.M)
        assert n == 1, k
    return config


def box_mesh(ox, oy, sx, sy, sz):
    v = [(ox + x * sx, oy + y * sy, z * sz) for z in (0, 1) for y in (0, 1) for x in (0, 1)]
    t = [(0, 2, 1), (1, 2, 3), (4, 5, 6), (5, 7, 6), (0, 1, 4), (1, 5, 4),
         (2, 6, 3), (3, 6, 7), (0, 4, 2), (2, 4, 6), (1, 3, 5), (3, 7, 5)]
    return v, t


def boxes_model(boxes):
    res, build = [], []
    for i, (ox, oy, sx, sy, sz, _) in enumerate(boxes, start=1):
        v, t = box_mesh(ox, oy, sx, sy, sz)
        res.append(' <object id="%d" type="model"><mesh><vertices>' % i)
        res += ['  <vertex x="%g" y="%g" z="%g"/>' % p for p in v]
        res.append(' </vertices><triangles>')
        res += ['  <triangle v1="%d" v2="%d" v3="%d"/>' % f for f in t]
        res.append(' </triangles></mesh></object>')
        build.append('  <item objectid="%d" transform="1 0 0 0 1 0 0 0 1 0 0 0" printable="1"/>' % i)
    return ('<?xml version="1.0" encoding="UTF-8"?>\n'
            '<model unit="millimeter" xml:lang="en-US" '
            'xmlns="http://schemas.microsoft.com/3dmanufacturing/core/2015/02" '
            'xmlns:slic3rpe="http://schemas.slic3r.org/3mf/2017/06">\n'
            ' <metadata name="slic3rpe:Version3mf">1</metadata>\n'
            '<resources>\n' + "\n".join(res) + '\n</resources>\n<build>\n' + "\n".join(build) +
            '\n</build>\n</model>\n')


def boxes_model_config(boxes):
    out = ['<?xml version="1.0" encoding="UTF-8"?>', '<config>']
    for i, (*_, extruder) in enumerate(boxes, start=1):
        out += [' <object id="%d" instances_count="1">' % i,
                '  <metadata type="object" key="name" value="box%d.stl"/>' % i,
                '  <metadata type="object" key="extruder" value="%d"/>' % extruder,
                '  <volume firstid="0" lastid="11">',
                '   <metadata type="volume" key="name" value="box%d.stl"/>' % i,
                '   <metadata type="volume" key="volume_type" value="ModelPart"/>',
                '   <metadata type="volume" key="matrix" value="1 0 0 0 0 1 0 0 0 0 1 0 0 0 0 1"/>',
                '   <mesh edges_fixed="0" degenerate_facets="0" facets_removed="0" facets_reversed="0" backwards_edges="0"/>',
                '  </volume>', ' </object>']
    out.append('</config>')
    return "\n".join(out) + "\n"


def write(src, dst, config, model=None, model_config=None):
    with zipfile.ZipFile(src) as zin, zipfile.ZipFile(dst, "w", zipfile.ZIP_DEFLATED) as zout:
        for item in zin.infolist():
            data = zin.read(item.filename)
            if item.filename == "Metadata/Slic3r_PE.config":
                data = config.encode()
            elif item.filename == "3D/3dmodel.model" and model is not None:
                data = model.encode()
            elif item.filename == "Metadata/Slic3r_PE_model.config" and model_config is not None:
                data = model_config.encode()
            elif item.filename == "Metadata/thumbnail.png" and model is not None:
                continue
            zout.writestr(item.filename, data)


def main():
    src, out = sys.argv[1], sys.argv[2]
    with zipfile.ZipFile(src) as z:
        config = z.read("Metadata/Slic3r_PE.config").decode()
    config = set_keys(config, {"printer_settings_id": PRINTER, "printer_model": "XL5IS", "binary_gcode": "0"})
    write(src, "%s/i193.3mf" % out, config)

    boxes = [(140, 160, 20, 20, 20, 1), (180, 160, 20, 20, 30, 2)]
    model, model_config = boxes_model(boxes), boxes_model_config(boxes)
    base = set_keys(config, {"support_material": "0", "skirts": "2", "skirt_height": "200",
                             "draft_shield": "disabled", "variable_layer_height": "0"})
    for name, keys in (
            # Without support: must be unchanged.
            ("t2h", {"support_material_extruder": "1"}),
            ("t2h-wt", {"support_material_extruder": "1", "wipe_tower": "1"}),
            # A raft alone: unchanged.
            ("t2h-raft2", {"raft_layers": "3", "support_material_extruder": "2"}),
            # Support from enforcers only, the boxes have none: no support is generated, unchanged.
            ("t2h-enf2", {"support_material": "1", "support_material_auto": "0", "support_material_extruder": "2"}),
            # Support enabled (the boxes need none): the skirt extruder rule applies.
            ("t2h-sup1", {"support_material": "1", "support_material_auto": "1", "support_material_extruder": "1"}),
            ("t2h-sup2", {"support_material": "1", "support_material_auto": "1", "support_material_extruder": "2"}),
            # Support with the current extruder: unchanged.
            ("t2h-sup0", {"support_material": "1", "support_material_auto": "1", "support_material_extruder": "0"})):
        write(src, "%s/%s.3mf" % (out, name), set_keys(base, keys), model, model_config)


main()
