#!/usr/bin/env python3
"""Makes the three project variants from the project attached to the upstream issue
(`prusa3d/PrusaSlicer#13238`): text G-code; the control without "Wipe into this object";
the wipe tower off with the explicit extruders of object 1 changed from 1 to 3.
Usage: make_variants.py <project.3mf> <out dir>"""
import sys, zipfile
src, out = sys.argv[1], sys.argv[2]
def variant(name, wipe=True, tower=True, extruder3=False):
    zin = zipfile.ZipFile(src)
    with zipfile.ZipFile(f"{out}/{name}.3mf", "w", zipfile.ZIP_DEFLATED) as zout:
        for info in zin.infolist():
            data = zin.read(info.filename)
            if info.filename == "Metadata/Slic3r_PE.config":
                data = data.replace(b"; binary_gcode = 1", b"; binary_gcode = 0")
                if not tower:
                    data = data.replace(b"; wipe_tower = 1", b"; wipe_tower = 0")
            if info.filename == "Metadata/Slic3r_PE_model.config":
                if not wipe:
                    data = data.replace(b'key="wipe_into_objects" value="1"', b'key="wipe_into_objects" value="0"')
                if extruder3:
                    for k in (b"infill_extruder", b"perimeter_extruder", b"solid_infill_extruder"):
                        data = data.replace(b'key="' + k + b'" value="1"', b'key="' + k + b'" value="3"')
            zout.writestr(info.filename, data)
variant("i195-wipe")
variant("i195-nowipe", wipe=False)
variant("i195-notower-t3", tower=False, extruder3=True)
