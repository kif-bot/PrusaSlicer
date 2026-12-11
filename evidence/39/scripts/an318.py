#!/usr/bin/env python3
"""#318: E per mm along the external perimeter loop of one layer (default the layer nearest Z=5),
with Z of every move; flags steps where E/mm changes by more than 25 % between consecutive moves."""
import math, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gcode
def main(path, zt=5.0, role="External perimeter"):
    moves = gcode.parse(path)
    zs = sorted(set(m.layer_z for m in moves if m.layer_z is not None))
    z = min(zs, key=lambda v: abs(v - zt))
    seq = []
    started = False
    for m in moves:
        if m.layer_z != z:
            continue
        xy = math.hypot(m.x1 - m.x0, m.y1 - m.y0)
        if m.role == role and m.e > 0 and xy > 1e-9:
            started = True
            seq.append(m)
        elif started and xy > 1e-6:
            break  # first external perimeter loop of the layer only
    if not seq:
        print("no", role, "on z", z); return
    nominal = sorted(m.e / m.length for m in seq)[len(seq) // 2]
    print("%s z=%.2f: %d moves, loop length %.2f mm, median E/mm %.5f" % (os.path.basename(path), z, len(seq), sum(m.length for m in seq), nominal))
    dist = 0.0
    prev = None
    rows = []
    for m in seq:
        epm = m.e / m.length
        rows.append((dist, m.length, epm / nominal, m.z1 - z, m.f, m.lineno, m.kind))
        dist += m.length
    steps = []
    for i in range(1, len(rows)):
        a, b = rows[i - 1][2], rows[i][2]
        if abs(b - a) > 0.25:
            steps.append((i, rows[i - 1], rows[i]))
    print("  first 6 / last 6 moves: dist  len  E/mm(rel)  dz  F  line")
    for r in rows[:6] + [None] + rows[-6:]:
        print("   ", "..." if r is None else "%7.2f %6.3f %6.3f %+.3f %6.0f %d %s" % r)
    print("  flow steps >25%% between consecutive moves: %d" % len(steps))
    for i, a, b in steps[:10]:
        print("    at move %d dist %.2f: %.3f -> %.3f (len %.3f -> %.3f, dz %+.3f -> %+.3f, line %d)" % (i, b[0], a[2], b[2], a[1], b[1], a[3], b[3], b[5]))
    # also the ramp gradient: mean |dE/mm per mm| in scarf part
    if "-v" in sys.argv:
        for r in rows:
            print("   %7.2f %6.3f %6.3f %+.3f %6.0f %d %s" % r)
main(sys.argv[1], float(sys.argv[2]) if len(sys.argv) > 2 and sys.argv[2] != "-v" else 5.0)
