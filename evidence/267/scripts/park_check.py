#!/usr/bin/env python3
"""Count layer changes where the head is not moved back after a layer G-code move (no cancelling involved).

Usage: python3 -B park_check.py <file.gcode>
The test matrix puts `G1 X10 Y200 F6000 ; E30_LAYER_GCODE_PARK` into layer_gcode. After it, the first extrusion
of the layer must be preceded by an XY travel to its start point. Prints the number of park moves, how many are
followed directly (without any XY travel) by an extrusion, and the longest such extruding move.
"""
import math
import re
import sys

RE = re.compile(r"([XYZE])\s*(-?\d*\.?\d+)")
parks = bad = 0
worst = 0.0
after_park = False
pos = [0.0, 0.0]
for line in open(sys.argv[1], encoding="utf-8", errors="replace"):
    code = line.split(";", 1)[0].strip()
    if not code.startswith(("G0", "G1", "G2", "G3")):
        continue
    w = dict((k, float(v)) for k, v in RE.findall(code))
    new = [w.get("X", pos[0]), w.get("Y", pos[1])]
    moves_xy = abs(new[0] - pos[0]) > 1e-4 or abs(new[1] - pos[1]) > 1e-4
    if "E30_LAYER_GCODE_PARK" in line:
        parks += 1
        after_park = True
    elif after_park and moves_xy:
        if w.get("E", 0.0) > 0:
            bad += 1
            worst = max(worst, math.hypot(new[0] - pos[0], new[1] - pos[1]))
        after_park = False
    pos = new
print(f"park moves {parks}, followed by an extruding move from the park position {bad}, longest {worst:.1f} mm")
