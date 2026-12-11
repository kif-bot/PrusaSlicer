#!/usr/bin/env python3
"""Makes the #792 variants of the project attached to the upstream issue
(`prusa3d/PrusaSlicer#13238`, Prusa XL 5T, four cylinders), all with text G-code. Object 1 has
"Wipe into this object" off in all of them, and:
- i792-object: wipe_into_infill = 1 on the object (the #792 case);
- i792-part: wipe_into_infill = 1 on the object's part instead (control);
- i792-off: wipe_into_infill = 0 (control);
- i792-modifier: as i792-object, with a modifier of the same shape over the whole part. The
  modifier sets fill_angle = 90 only, so it has a region of its own, and no wipe_into_infill.
Usage: make_variants.py <project.3mf> <out dir>"""
import sys, zipfile
src, out = sys.argv[1], sys.argv[2]
OBJ1_INFILL = b'  <metadata type="object" key="wipe_into_infill" value="0"/>\n  <metadata type="object" key="wipe_into_objects" value="1"/>\n'
PART_TYPE = b'   <metadata type="volume" key="volume_type" value="ModelPart"/>\n'
def add_modifier(model, config):
    """A copy of object 1's mesh as a modifier volume of object 1."""
    begin = model.index(b'<object id="1"')
    tri_begin = model.index(b"<triangles>\n", begin) + len(b"<triangles>\n")
    tri_end = model.index(b"    </triangles>", tri_begin)
    triangles = model[tri_begin:tri_end]
    count = triangles.count(b"<triangle ")
    model = model[:tri_end] + triangles + model[tri_end:]
    end = config.index(b"  </volume>\n", config.index(b'<object id="1"')) + len(b"  </volume>\n")
    modifier = (f'  <volume firstid="{count}" lastid="{2 * count - 1}">\n'
                '   <metadata type="volume" key="name" value="Modifier"/>\n'
                '   <metadata type="volume" key="modifier" value="1"/>\n'
                '   <metadata type="volume" key="volume_type" value="ParameterModifier"/>\n'
                '   <metadata type="volume" key="matrix" value="1 0 0 0 0 1 0 0 0 0 1 0 0 0 0 1"/>\n'
                '   <metadata type="volume" key="fill_angle" value="90"/>\n'
                '   <mesh edges_fixed="0" degenerate_facets="0" facets_removed="0" facets_reversed="0" backwards_edges="0"/>\n'
                '  </volume>\n').encode()
    return model, config[:end] + modifier + config[end:]
def variant(name, where):
    zin = zipfile.ZipFile(src)
    files = {info.filename: zin.read(info.filename) for info in zin.infolist()}
    if where == "modifier":
        files["3D/3dmodel.model"], files["Metadata/Slic3r_PE_model.config"] = add_modifier(
            files["3D/3dmodel.model"], files["Metadata/Slic3r_PE_model.config"])
    with zipfile.ZipFile(f"{out}/{name}.3mf", "w", zipfile.ZIP_DEFLATED) as zout:
        for info in zin.infolist():
            data = files[info.filename]
            if info.filename == "Metadata/Slic3r_PE.config":
                assert b"; binary_gcode = 1" in data
                data = data.replace(b"; binary_gcode = 1", b"; binary_gcode = 0")
            if info.filename == "Metadata/Slic3r_PE_model.config":
                assert data.count(OBJ1_INFILL) == 1
                if where in ("object", "modifier"):
                    new = b'  <metadata type="object" key="wipe_into_infill" value="1"/>\n  <metadata type="object" key="wipe_into_objects" value="0"/>\n'
                else:
                    new = b'  <metadata type="object" key="wipe_into_objects" value="0"/>\n'
                begin = data.index(OBJ1_INFILL)
                data = data[:begin] + new + data[begin + len(OBJ1_INFILL):]
                if where == "part":
                    # The first part after object 1's metadata is its only part.
                    part = data.index(PART_TYPE, begin)
                    data = data[:part] + PART_TYPE + b'   <metadata type="volume" key="wipe_into_infill" value="1"/>\n' + data[part + len(PART_TYPE):]
            zout.writestr(info.filename, data)
variant("i792-object", "object")
variant("i792-part", "part")
variant("i792-off", "off")
variant("i792-modifier", "modifier")
