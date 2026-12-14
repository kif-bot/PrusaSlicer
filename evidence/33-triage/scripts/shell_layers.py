#!/usr/bin/env python3
"""#280 metric: solid infill (mm) per layer in the straight part of the wall (z 1.1 to 4.7),
where no top or bottom shell is expected. Usage: shell_layers.py <gcode_layers json>..."""
import json, sys

for path in sys.argv[1:]:
    d = json.load(open(path))
    mid = [(l["z"], l["roles"].get("Solid infill", 0.0), l["roles"].get("Internal infill", 0.0))
           for l in d["layers"] if 1.05 <= l["z"] <= 4.75]
    bad = [(round(z, 2), round(si)) for z, si, _ in mid if si > 1.0]
    sparse = sum(i for _, _, i in mid) / max(len(mid), 1)
    print(json.dumps({"case": path.rsplit("/", 1)[-1][:-5], "solid_infill_layers_in_straight_wall": bad,
                      "mean_sparse_infill_mm_per_layer": round(sparse)}))
