#!/usr/bin/env python3
"""#317 cup: per layer, every travel (grouped non-extruding moves) with start/end polar position
(angle deg, radius) around the cup axis (CX, CY), retraction state, Z lift and the roles around it."""
import math, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gcode
CX, CY = 125.0, 110.0
def pol(x, y):
    return "%6.1fdeg r=%5.2f" % (math.degrees(math.atan2(y - CY, x - CX)), math.hypot(x - CX, y - CY))
def main(path, zsel):
    moves = gcode.parse(path)
    trav, prev = [], None
    for m in moves:
        if gcode.is_extrusion(m):
            if trav and trav[0].layer_z is not None and abs(trav[0].layer_z - zsel) < 1e-6:
                a, b = trav[0], trav[-1]
                d = sum(math.hypot(t.x1 - t.x0, t.y1 - t.y0) for t in trav)
                print("  line %d: %s -> %s  len %.2f  retracted %.2f  maxdz %.2f  %s -> %s" % (
                    a.lineno, pol(a.x0, a.y0), pol(b.x1, b.y1), d, min(t.retracted for t in trav),
                    max(t.z1 for t in trav) - zsel, prev.role if prev else None, m.role))
            trav = []
            prev = m
        elif math.hypot(m.x1 - m.x0, m.y1 - m.y0) > 1e-6:
            trav.append(m)
print_file = sys.argv[1]
z = float(sys.argv[2])
print(os.path.basename(print_file), "z", z)
main(print_file, z)
