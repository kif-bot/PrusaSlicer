#!/usr/bin/env python3
"""#317: container 100x80 centred at (CX,CY). Per layer: where each perimeter loop starts / ends
(corner vs side wall) and every travel that starts or ends on a wall away from a corner."""
import math
import os
import sys
from collections import Counter

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gcode  # noqa: E402

CX, CY, SX, SY = float(os.environ.get("CX", 125)), float(os.environ.get("CY", 110)), 100.0, 80.0
CORNER_R = float(os.environ.get("CORNER_R", 3.0))
WALL = 2.0


def classify(x, y):
    """Return 'corner', 'wall:<side>' or 'inside' for a point near the container walls."""
    dx, dy = x - CX, y - CY
    hx, hy = SX / 2, SY / 2
    near_x = abs(abs(dx) - hx) < WALL + 0.5 or abs(dx) > hx - WALL - 0.5
    near_y = abs(abs(dy) - hy) < WALL + 0.5 or abs(dy) > hy - WALL - 0.5
    in_x_band = abs(dx) > hx - WALL - 0.6
    in_y_band = abs(dy) > hy - WALL - 0.6
    if in_x_band and in_y_band:
        return "corner"
    if (abs(dx) > hx - CORNER_R) and (abs(dy) > hy - CORNER_R):
        return "corner"
    if in_x_band:
        return "wall:%s" % ("+X" if dx > 0 else "-X")
    if in_y_band:
        return "wall:%s" % ("+Y" if dy > 0 else "-Y")
    return "inside"


def main(path, floor_z=2.0, verbose=False):
    moves = gcode.parse(path)
    ext = [m for m in moves if gcode.is_extrusion(m)]
    max_z = max(m.layer_z for m in ext if m.layer_z is not None)
    # perimeter loop starts above the floor
    loop_starts = Counter()
    per_layer = {}
    prev_extr = None
    side_travels = []
    # group consecutive non-extruding XY moves into one travel
    trav = []
    def flush(next_move):
        if not trav:
            return
        a, b = trav[0], trav[-1]
        if a.layer_z is not None and a.layer_z > floor_z + 0.01:
            cs, ce = classify(a.x0, a.y0), classify(b.x1, b.y1)
            if cs.startswith("wall") or ce.startswith("wall"):
                d = sum(math.hypot(m.x1 - m.x0, m.y1 - m.y0) for m in trav)
                min_retr = min(m.retracted for m in trav)
                side_travels.append((a.layer_z, a.lineno, cs, ce, round(a.x0, 2), round(a.y0, 2), round(b.x1, 2), round(b.y1, 2),
                                     round(d, 2), round(min_retr, 3), a.role, next_move.role if next_move else None))
        trav.clear()
    prev_extr = None
    for m in moves:
        if gcode.is_extrusion(m):
            flush(m)
            if m.layer_z is not None and m.layer_z > floor_z + 0.01 and m.role in ("External perimeter", "Perimeter"):
                if prev_extr is None or abs(prev_extr.x1 - m.x0) > 1e-3 or abs(prev_extr.y1 - m.y0) > 1e-3 or prev_extr.role != m.role:
                    c = classify(m.x0, m.y0)
                    loop_starts[(m.role, c.split(":")[0])] += 1
                    per_layer.setdefault(m.layer_z, []).append((m.role, round(m.x0, 2), round(m.y0, 2), c, m.lineno))
            prev_extr = m
        elif math.hypot(m.x1 - m.x0, m.y1 - m.y0) > 1e-6:
            trav.append(m)
    flush(None)
    layers = sorted(per_layer)
    print("file", os.path.basename(path), "max_z", max_z, "layers above floor", len(layers))
    print("loop starts by (role, location):", dict(loop_starts))
    wall_layers = sorted(set(t[0] for t in side_travels))
    unretracted = [t for t in side_travels if t[9] < 1e-6]
    print("  of which unretracted: %d" % len(unretracted))
    print("travels (grouped) starting/ending on a side wall (not corner): %d, on %d layers" % (len(side_travels), len(wall_layers)))
    if wall_layers:
        print("  first/last such layer z: %.2f / %.2f" % (wall_layers[0], wall_layers[-1]))
    # cluster wall travel endpoints by position to find a vertical "seam" line
    pts = Counter()
    for t in side_travels:
        for (c, x, y) in ((t[2], t[4], t[5]), (t[3], t[6], t[7])):  # noqa
            if c.startswith("wall"):
                pts[(c, round(x), round(y))] += 1
    print("  most common wall travel endpoints (side, x, y): count:", pts.most_common(6))
    if verbose:
        for t in side_travels[:60]:
            print("   ", t)
    wall_loop_layers = [(z, s) for z in layers for s in per_layer[z] if s[3].startswith("wall")]
    print("loop starts on a side wall: %d" % len(wall_loop_layers))
    for z, s in wall_loop_layers[:12]:
        print("   z=%.2f %s" % (z, s))


if __name__ == "__main__":
    main(sys.argv[1], verbose="-v" in sys.argv)
