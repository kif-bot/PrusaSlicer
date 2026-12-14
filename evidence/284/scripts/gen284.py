#!/usr/bin/env python3
"""Generated models for #284 (seam placer memory). Usage: python3 -B gen284.py <out dir>

Uses chip_bin() of evidence/33-triage scripts/gen_models.py (copied next to this file): a 5 x 5 bin of 42 mm cells
with rows of 0.9 mm slots. Variants change one driver at a time:
- bin_s<N>: slots per cell (6 / 12 / 24; 2N slot halves per cell): the length of the external perimeters;
- bin_s24_h<H>: height 10 / 20 / 40 mm: the layer count at the same perimeter length per layer;
- cell_s24: one 42 mm cell of bin_s24, for --duplicate 25 (25 objects instead of one);
- holes_<K>: a 200 x 200 x 20 mm plate with 24 x 24 round holes of 4 mm, K segments per circle (16 / 128): the
  vertex density at the same perimeter length.
"""
import json
import math
import os
import sys

import numpy as np
import manifold3d
from manifold3d import Manifold

sys.argv = [sys.argv[0], sys.argv[1]]
import gen_models as g  # noqa: E402  (sets OUT from argv)


def cell(slots_per_cell=24, slot_w=0.9, slot_l=30.0, pitch=42.0, height=20.0):
    size = pitch - 0.5
    m = Manifold.cube([size, size, height])
    cuts = []
    x0, y0 = 4, 6
    for k in range(slots_per_cell):
        for half in (0, 1):
            cuts.append(Manifold.cube([slot_w, slot_l / 2 - 1, height]).translate(
                [x0 + k * (pitch - 8) / slots_per_cell, y0 + half * (slot_l / 2 + 1), 2.0]))
    m = m - Manifold.batch_boolean(cuts, manifold3d.OpType.Add)
    tm = g.to_trimesh(m)
    tm.apply_translation([-size / 2, -size / 2, 0])
    return tm


def holes(segments, n=24, pitch=8.0, d=4.0, height=20.0):
    size = n * pitch
    m = Manifold.cube([size, size, height])
    cyl = Manifold.cylinder(height, d / 2, d / 2, segments)
    cuts = [cyl.translate([(i + 0.5) * pitch, (j + 0.5) * pitch, 2.0]) for i in range(n) for j in range(n)]
    m = m - Manifold.batch_boolean(cuts, manifold3d.OpType.Add)
    tm = g.to_trimesh(m)
    tm.apply_translation([-size / 2, -size / 2, 0])
    return tm


def main():
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    g.OUT = out
    for s in (6, 12, 24):
        g.save(f"bin_s{s}", g.chip_bin(slots_per_cell=s), f"5x5 bin, {2 * s} slot halves per cell, 20 mm")
    for h in (10, 40, 60):
        g.save(f"bin_s24_h{h}", g.chip_bin(slots_per_cell=24, height=h), f"5x5 bin, 48 slot halves per cell, {h} mm")
    g.save("cell_s24", cell(24), "one cell of bin_s24")
    for k in (16, 128):
        g.save(f"holes_{k}", holes(k), f"plate with 576 round holes, {k} segments each")
    with open(os.path.join(out, "index.json"), "w") as f:
        json.dump(g.INDEX, f, indent=1, sort_keys=True)
    print(json.dumps({k: v["triangles"] for k, v in g.INDEX.items()}, indent=1))


if __name__ == "__main__":
    main()
