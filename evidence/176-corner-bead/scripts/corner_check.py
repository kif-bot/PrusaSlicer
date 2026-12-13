"""#176 CLI corner check on the 5 mm frame of frames08 (hole 64 mm, inner corners at (+-32, +-32) from the centre).
Usage: corner_check.py <gcode> [z]
Within 3.5 mm of each inner corner: the largest enclosed pocket, the narrowest extruding move (spacing width from E),
and the area covered by two or more different runs (double coverage)."""
import math, sys
sys.path.insert(0, str(__import__('pathlib').Path(__file__).resolve().parent))
import numpy as np
from scipy import ndimage
from gcode_metrics import parse, bead_widths, paint
g = sys.argv[1]; z = float(sys.argv[2]) if len(sys.argv) > 2 else 2.8
CX, CY, C, D = 125.0, 105.0, 32.0, 3.5
px = 0.02
cfg, layers = parse(g)
fil = math.pi * 1.75 ** 2 / 4
l = min(layers, key=lambda L: abs(L["z"] - z))
bead_widths(l, fil, l["h"] or 0.2)
mv = [m for m in l["moves"] if m["len"] > 0]
pts = np.array([p for m in mv for p in m["pts"]])
org = (pts[:, 0].min() - 1, pts[:, 1].min() - 1)
shape = (int((np.ptp(pts[:, 1]) + 2) / px) + 1, int((np.ptp(pts[:, 0]) + 2) / px) + 1)
count = paint(mv, org, shape, px)
cov = count > 0
holes = ndimage.binary_opening(ndimage.binary_fill_holes(cov) & ~cov)
lab, n = ndimage.label(holes)
Y, X = np.mgrid[0:shape[0], 0:shape[1]]
WX, WY = org[0] + (X + 0.5) * px - CX, org[1] + (Y + 0.5) * px - CY
def near(x, y):
    return np.hypot(np.abs(x) - C, np.abs(y) - C) <= D
corner_mask = near(WX, WY)
pockets = []
for i in range(1, n + 1):
    m = lab == i
    a = m.sum() * px * px
    if 0.01 <= a <= 1.0 and corner_mask[m].mean() > 0.5:
        pockets.append(a)
double = ((count >= 2) & corner_mask).sum() * px * px
widths = [m["w"] for m in mv if near(np.mean([p[0] for p in m["pts"]]) - CX, np.mean([p[1] for p in m["pts"]]) - CY)]
print(f"z={l['z']:.2f} corner pockets={len(pockets)} largest={max(pockets, default=0):.3f} mm2 total={sum(pockets):.3f} mm2; "
      f"min width={min(widths):.3f} mm over {len(widths)} moves; double coverage={double:.3f} mm2 (4 corners)")
