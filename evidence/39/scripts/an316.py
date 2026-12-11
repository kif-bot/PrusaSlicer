#!/usr/bin/env python3
"""#316: painted cylinder r=10 centred at (CX,CY); enforcer strip at angle 0 deg (+X), half width 5.625 deg.
Per layer: angle of the external perimeter start and its arc distance (mm) from the painted strip."""
import math, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gcode
from an315 import loop_starts
CX, CY = float(os.environ.get("CX", 125)), float(os.environ.get("CY", 110))
HALF = 360 / 64
def main(path):
    starts = loop_starts(gcode.parse(path))
    angs = []
    for z in sorted(starts):
        for x, y, ln in starts[z]:
            a = math.degrees(math.atan2(y - CY, x - CX))
            r = math.hypot(x - CX, y - CY)
            off = max(0.0, abs(a) - HALF)
            angs.append((z, a, r, off * math.pi / 180 * r))
    on = sum(1 for t in angs if t[3] < 0.3)
    print("%s: layers %d, seam on painted strip (arc dist < 0.3 mm): %d, angle min/median/max: %.1f/%.1f/%.1f deg, radius median %.3f, max arc dist from strip %.2f mm" % (
        os.path.basename(path), len(angs), on, min(t[1] for t in angs), sorted(t[1] for t in angs)[len(angs)//2], max(t[1] for t in angs),
        sorted(t[2] for t in angs)[len(angs)//2], max(t[3] for t in angs)))
    if "-v" in sys.argv:
        for t in angs[:8] + angs[-3:]:
            print("   z=%.2f angle=%.1f r=%.3f arc_off=%.2f" % t)
main(sys.argv[1])
