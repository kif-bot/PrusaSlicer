# #699 review round 1: evidence

- Head: branch `epic/7-699-gantry-zones`, 81baa08f79 (on fb1c64a357, on master e6c120dae6).
- Same setup and tools as `../README.md`; the new `multi` project (`../tools/make_project.sh`)
  has three boxes of 30 x 30 x 150 mm at X 30..60, 95..125 and 160..190, Y 120..150 mm, printed
  first, and the 20 x 20 x 10 mm box at X 160..180, Y 40..60 mm printed last
  (`../tools/shots_multi.py`).

## Stall on rotate, scale and Z steps (finding 1)

`bench_699.cpp` (a throwaway test, not committed; Release with LTO, best of 5) times one cache
miss of the gantry zones of one object: a UV sphere stretched to 180 mm, tilted a little, on the
CORE One shape (5 higher slices). It also asserts that the single-pass hulls equal the per-height
hulls of the check on these meshes.

| triangles | nozzle hull (S5, for scale) | before: 5 hulls | after: one pass | 5 zones from the hulls | before total | after total | fill + edges per step, 3 owners |
|---|---|---|---|---|---|---|---|
| 81,920 | 7.7 ms | 34.8 ms | 17.9 ms | 0.3 ms | 35.1 ms | 18.2 ms | 0.3 ms |
| 327,680 | 28.2 ms | 81.5 ms | 27.0 ms | 0.4 ms | 82.0 ms | 27.4 ms | 0.2 ms |
| 1,310,720 | 63.7 ms | 313.3 ms | 82.6 ms | 0.6 ms | 314.0 ms | 83.2 ms | 0.3 ms |

A rotate, scale or Z step of a tall object now costs about one hull pass (plus one mesh copy),
like the nozzle outline the plater already builds for it. A translation step does no hull work.

## One fill per bed (finding 3)

- `compare-r0-r1-tall-2-drag-second.png`, `compare-r0-r1-tall-3-drag-first.png`: round 0 (left)
  and round 1 (right). In round 0 each slice blended its own fill, so the places covered by
  several slices were darker. In round 1 the zones of a bed have one fill (their union, clipped
  by the plate) and each zone keeps its edge.
- `after/5-multi-drag-short.png`: three tall boxes printed before the dragged short one. The
  zones of all of them (15 slices) have the same pale fill; their edges show each zone.
- `compare-r0-r1-short-*.png`: the 15 mm box (2 mm slice only) looks as before.

## Tests

- `fff-sequentialprint.txt`: `[SequentialPrint]`, 7663 assertions in 23 test cases, all passed.
  New: the single-pass hulls equal the exact hull of the check's points at each height (a rotated
  frustum, a tilted frustum sunk below the bed, a scaled sphere), and equal
  `sequential_clearance_hull()` on the sphere; every slice of both printers is probed.
- `shared-sequentialclearance.txt`: `[SequentialClearance]`, 410 assertions in 12 test cases, all
  passed. New: the owners of the zones, the fill (union, plate clipping), the edges (clipping),
  the offset on a second bed, zones shared by copies of an object.
- `ctest.txt`: the full ctest at -j4 on a fresh Release build of the head: 22/22 passed.
