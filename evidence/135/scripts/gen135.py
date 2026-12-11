# gen135.py OUTDIR: the synthetic probes of #135 as STL files (posts and bars as in the Catch2 scenario, fins, walls).
import sys, os, numpy as np, trimesh
out = sys.argv[1]; os.makedirs(out, exist_ok=True)
def box(x0, x1, y0, y1, z0, z1): return trimesh.creation.box(bounds=[[x0, y0, z0], [x1, y1, z1]])
def bar(x0, x1, w0, w1, h=0.4, z=6.0, yc=5.0):
    # A prism narrowing from w0 at x0 to w1 at x1, lying at z.
    v = [[x, yc + s * w / 2, zz] for x, w in ((x0, w0), (x1, w1)) for s in (-1, 1) for zz in (z, z + h)]
    return trimesh.convex.convex_hull(np.array(v))
def post(x): return box(x, x + 8, 0, 10, 0, 6)
def save(name, parts): trimesh.util.concatenate(parts).export(os.path.join(out, name + '.stl'))
save('p-narrowing-bar', [post(0), post(18), bar(0, 9, 1.3, 1.3), bar(8.9, 26, 1.3, 0.7)])
save('p-middle-post-bar', [post(9), bar(0, 9.1, 0.7, 1.5), bar(9, 17, 1.5, 1.5), bar(16.9, 26, 1.5, 0.7)])
save('p-wall-over-gap-only', [post(0), post(18), bar(0, 9.5, .9, .9), bar(9.4, 13, .9, 1.5), bar(12.9, 16.6, 1.5, .9), bar(16.5, 26, .9, .9)])
for p in (1, 2, 3, 5):
    save(f'p-fin-{p}mm', [box(0, 10, 0, 10, 0, 6), bar(2, 10 + p, 0.5, 0.5, h=2.0)])
# Combs of 3 and 5 fins at a pitch of 0.8 mm (a gap of 0.3 mm), joined by a root on the block, protruding 3 mm.
for n in (3, 5):
    ys = [5 + 0.8 * (i - (n - 1) / 2) for i in range(n)]
    root = box(2, 4, min(ys) - 0.55, max(ys) + 0.55, 6, 8)
    save(f'p-comb-{n}', [box(0, 8, 0, 10, 0, 6), root] + [bar(2, 11, 0.5, 0.5, h=2.0, yc=y) for y in ys])
# A fin beside a wall 3 mm wide, 0.3 mm apart, joined by a root, both protruding 3 mm: a flank on one side only.
save('p-fin-beside-wall', [box(0, 8, 0, 10, 0, 6), box(2, 4, 4.75, 8.55, 6, 8), bar(2, 11, 0.5, 0.5, h=2.0, yc=5.0),
                           bar(2, 11, 3.0, 3.0, h=2.0, yc=7.05)])
# Thin walls 0.5 mm wide and 3 mm high, leaning along their length by the given shift per 0.2 mm layer.
for lean in (1.0, 2.0):
    H, L, W = 3.0, 10.0, 0.5; sh = lean / 0.2 * H
    v = [[x + (sh if z else 0), y, z] for z in (0, H) for x in (0, L) for y in (0, W)]
    # On a base plate 0.6 mm thick under the foot of the wall, so that the wall leans out over the bed.
    wall = trimesh.convex.convex_hull(np.array(v)).apply_translation([0, 0, 0.6])
    save(f'p-wall-lean-{lean:g}mm', [box(-2, 12, -5, 5.5, 0, 0.6), wall])
print('\n'.join(sorted(os.listdir(out))))
