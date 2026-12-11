#!/usr/bin/env python3
"""#315 extra corpus models with bridges and overhangs, written into argv[1]. Built from overlapping
closed boxes (slicing unites them), with the helpers of gen_models.py:
- window_box: an open box 40 x 40 x 20, walls 2 mm, a 12 mm wide window from z 6 to 14 in the front
  wall (the wall above the window bridges it);
- shelf: a 20 x 20 x 20 block with a 10 mm shelf sticking out at z 10..12 (an unsupported overhang);
- tplate: a 10 x 10 pillar carrying a 30 x 10 plate at z 15..18 (overhangs on both sides);
- bridge_box: two 10 x 10 pillars 20 mm apart joined by a 10 mm deep beam at z 12..15."""
import os
import sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gen_models import prism_xy, merge, write_stl  # noqa: E402


def box(x0, y0, z0, x1, y1, z1):
    return prism_xy([(x0, y0), (x1, y0), (x1, y1), (x0, y1)], z0, z1)


out = sys.argv[1]
os.makedirs(out, exist_ok=True)
W = 2.0
write_stl(merge(
    box(0, 0, 0, 40, 40, 2),
    box(0, 40 - W, 0, 40, 40, 20), box(0, 0, 0, W, 40, 20), box(40 - W, 0, 0, 40, 40, 20),
    box(0, 0, 0, 14, W, 20), box(26, 0, 0, 40, W, 20), box(0, 0, 0, 40, W, 6), box(0, 0, 14, 40, W, 20),
), os.path.join(out, "window_box.stl"))
write_stl(merge(box(0, 0, 0, 20, 20, 20), box(20 - 1, 0, 10, 30, 20, 12)), os.path.join(out, "shelf.stl"))
write_stl(merge(box(10, 0, 0, 20, 10, 18), box(0, 0, 15, 30, 10, 18)), os.path.join(out, "tplate.stl"))
write_stl(merge(box(0, 0, 0, 10, 10, 20), box(30, 0, 0, 40, 10, 20), box(0, 0, 12, 40, 10, 15)),
          os.path.join(out, "bridge_box.stl"))

# Timing models: a 120 mm tall cup (r 40, 256 facets) and a 5 x 5 grid of 8 x 8 pillars, 60 mm tall,
# joined by bridges every 10 mm (alternating along X and Y).
from gen_models import open_cylinder  # noqa: E402
write_stl(open_cylinder(0, 0, 40, 120, 2.0, 2.0, n=256), os.path.join(out, "tall_cup.stl"))
parts = []
for i in range(5):
    for j in range(5):
        parts.append(box(i * 20, j * 20, 0, i * 20 + 8, j * 20 + 8, 60))
for k, z in enumerate(range(10, 60, 10)):
    for i in range(5):
        for j in range(4):
            if k % 2 == 0:
                parts.append(box(j * 20 + 4, i * 20 + 2, z, j * 20 + 24, i * 20 + 6, z + 3))
            else:
                parts.append(box(i * 20 + 2, j * 20 + 4, z, i * 20 + 6, j * 20 + 24, z + 3))
write_stl(merge(*parts), os.path.join(out, "bridge_grid.stl"))
