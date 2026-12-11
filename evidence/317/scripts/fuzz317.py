#!/usr/bin/env python3
"""#317, projects with painted fuzzy skin: separate run-to-run noise from changes of the fix.
argv: <name> <dir base> <dir base2> <dir base3> <dir head> <dir head2>. A loop start counts as changed by the
fix only when the three base runs agree, the two head runs agree and base and head differ."""
import math, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gcode
exec(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "cmp317.py")).read().split("def compare")[0])
name, dirs = sys.argv[1], sys.argv[2:]
runs = [loops(os.path.join(d, name + ".gcode")) for d in dirs]
start = lambda l: (l[0].x0, l[0].y0)
moved = lambda a, b: math.hypot(start(a)[0] - start(b)[0], start(a)[1] - start(b)[1]) > 1e-3
noisy = fix = 0
rows = []
for z in sorted(runs[0]):
    if any(z not in r for r in runs): continue
    lists = [r[z] for r in runs]
    if len(set(tuple(l[0].role for l in ls) for ls in lists)) != 1: continue
    exts = [l for l in lists[0] if l[0].role == "External perimeter"]
    for b1, b2, b3, h1, h2 in zip(*lists):
        if not moved(b1, h1): continue
        if moved(b1, b2) or moved(b1, b3) or moved(h1, h2):
            noisy += 1; continue
        fix += 1
        xs = [m.x0 for m in b1]; ys = [m.y0 for m in b1]
        d = math.hypot(start(b1)[0] - start(h1)[0], start(b1)[1] - start(h1)[1])
        rows.append((z, b1[0].role, d, max(max(xs) - min(xs), max(ys) - min(ys)), min(dist_to_loop(b1, start(e)) for e in exts)))
print("%s: base->head loop starts moved: %d also vary between runs of one binary (fuzzy skin), %d changed by the fix" % (name, noisy, fix))
for r in rows:
    print("    z=%.2f %-19s moved %.2f mm, loop size %.2f mm, distance from the nearest external seam %.2f mm" % r)
