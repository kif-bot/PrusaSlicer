#!/usr/bin/env python3
"""Print order and positions of the objects in a sequential-print G-code.

Order: the "; printing object <name> id:<i> copy <c>" labels (--gcode-label-objects octoprint),
in file order, without repeats; label blocks without any extrusion (the header listing all
objects at the start of the file) are skipped. Positions: the centre of the bounding box of each object's
polygon in the "; objects_info" comment.

Usage: gcode_order.py <file.gcode>  -> JSON on stdout
"""

import json
import re
import sys

LABEL = re.compile(r"^; printing object (.*?)(?: id:(\d+) copy (\d+))?\s*$")


def parse(path):
    order, info = [], None
    current, extruded = None, False
    with open(path, errors="replace") as f:
        for line in f:
            if LABEL.match(line):
                current, extruded = line.strip()[len("; printing object "):], False
                continue
            if line.startswith("; stop printing object"):
                current = None
                continue
            if current and not extruded and line.startswith("G1") and re.search(r"\bE[0-9.]", line):
                extruded = True
                if not order or order[-1] != current:
                    order.append(current)
            if line.startswith("; objects_info = "):
                info = json.loads(line[len("; objects_info = "):])
    # Collapse to the unique sequence of instances in print order.
    seq = []
    for k in order:
        if k not in seq:
            seq.append(k)
    pos = {}
    if info:
        for o in info.get("objects", []):
            pts = o.get("polygon", [])
            if pts:
                xs = [p[0] for p in pts]
                ys = [p[1] for p in pts]
                pos[o["name"]] = [round((min(xs) + max(xs)) / 2, 1), round((min(ys) + max(ys)) / 2, 1)]
    return {"order": seq, "positions": pos}


if __name__ == "__main__":
    print(json.dumps(parse(sys.argv[1])))
