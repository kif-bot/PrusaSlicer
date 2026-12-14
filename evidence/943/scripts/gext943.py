#!/usr/bin/env python3
"""#943: XY/Z extents of the extruding moves of a G-code file, plus the printer header values.

Usage: python3 -B gext943.py <label> <file.gcode>  -> one JSON line on stdout.
"extrude_*" covers every extruding move; "object_*" only those after the first ";LAYER_CHANGE",
which leaves out the purge line of the printer's start G-code.
Extruding = G1/G2/G3 with positive relative E (M83) or increasing absolute E (M82). Arc fitting is
off in every run, so G2/G3 are not expected; their end points are counted all the same.
"""
import json
import re
import sys

HEADER_KEYS = ("printer_settings_id", "filament_settings_id", "print_settings_id", "bed_shape",
               "max_print_height", "nozzle_diameter")

label, path = sys.argv[1], sys.argv[2]
x = y = None
z = 0.0
e = 0.0
rel = True
ext = [float("inf"), float("-inf"), float("inf"), float("-inf")]
zmax = 0.0
obj = [float("inf"), float("-inf"), float("inf"), float("-inf")]
in_layers = False
header = {}
num = re.compile(r"([XYZE])(-?[\d.]+)")
for raw in open(path, errors="replace"):
    if raw.startswith(";LAYER_CHANGE"):
        in_layers = True
    if raw.startswith("; "):
        k, _, v = raw[2:].partition(" = ")
        if k in HEADER_KEYS and k not in header:
            header[k] = v.strip()
    line = raw.split(";")[0].strip()
    if not line:
        continue
    if line.startswith("M83"):
        rel = True
        continue
    if line.startswith("M82"):
        rel = False
        continue
    if line.startswith("G92"):
        m = re.search(r"E(-?[\d.]+)", line)
        if m:
            e = float(m.group(1))
        continue
    if not line.startswith(("G0 ", "G1 ", "G2 ", "G3 ")):
        continue
    d = {k: float(v) for k, v in num.findall(line)}
    nx, ny = d.get("X", x), d.get("Y", y)
    z = d.get("Z", z)
    extruding = False
    if "E" in d:
        extruding = d["E"] > 0 if rel else d["E"] > e
        if not rel:
            e = d["E"]
    if extruding and x is not None and nx is not None:
        for px, py in ((x, y), (nx, ny)):
            ext = [min(ext[0], px), max(ext[1], px), min(ext[2], py), max(ext[3], py)]
            if in_layers:
                obj = [min(obj[0], px), max(obj[1], px), min(obj[2], py), max(obj[3], py)]
        zmax = max(zmax, z)
    x, y = nx, ny
print(json.dumps({"label": label, "extrude_x": [ext[0], ext[1]], "extrude_y": [ext[2], ext[3]],
                  "object_x": [obj[0], obj[1]], "object_y": [obj[2], obj[3]], "extrude_zmax": zmax,
                  "header": header}))
