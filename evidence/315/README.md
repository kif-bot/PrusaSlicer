# #315: keep the seam away from bridges and overhangs

Branch `epic/315-seam-near-bridge`: fix b687fa7ea6, round 2 1f459183ac, merged with master a7338c879c,
round 3 (a unit test that pins the cap of the extension) 376c44b748.
Owner decision A (#315, `decisions` E39): no new setting. Seam candidate points within 2 × the external
perimeter width of a bridge or an overhang on the same layer rank like overhang points. This applies to
aligned and nearest placement only, and a seam moves only where a non-penalised candidate exists. The
owner accepted both visible effects: only the bridge layer is penalised, and the aligned placer can move
a whole seam line.

## Change

- `SeamPerimeters.cpp`: `Impl::classify_overhang_neighbourhood` reclassifies the common points of a
  perimeter as overhangs when they lie closer than `2 × external perimeter width` to the overhang of the
  same perimeter. The pass leaves painted points alone, and it does nothing on a loop where no other
  common point would be left. `LayerInfo` records the widest external perimeter of the layer.
- **Where the overhang starts.** The distance is measured from the point where the loop leaves the layer
  below, so the zone is 2 × the width from unsupported extrusion in every case:
  - A point that the angle test flags overhangs itself. The zone is measured from it, with no extension.
  - The end of a bridge-role extrusion path (`project_overhang`, marked `is_overhang_path_end`) can lie up
    to one extrusion width past the edge of the layer below (0.45 mm in the bridge_cyl G-code). From such
    an end the overhang is extended along the loop to the edge of the layer below (bisected to 1 µm, at
    most one width), and the zone is measured from that edge.
  - Round 1 extended every overhang by one width, which made the zone up to 3 × the width around a point
    flagged by the angle test.
  - The cap of one width is empirical: the bridge paths in the corpus start 0.45 mm past the edge with a
    0.45 mm external width. If a bridge path started further past the edge (another nozzle or bridge
    flow), the zone would be shorter than 2 × from the edge by the excess. Only the default profile is in
    the corpus and in the integration test.
- `SeamPlacer.cpp`: `get_params` sets the factor to 2, and `get_perimeters` sets it to 0 for rear and
  random placement.
- `SeamPlacer.hpp`: `NearestCorner` (moved here from `SeamPlacer.cpp` so that it can be unit-tested) no
  longer returns an overhang corner while the perimeter has a common point that does not overhang.
  Without this, nearest placement took the penalised anchor corner anyway.

Why the overhang flags of the loop are enough: a bridge and its anchor always lie on the same boundary
loop of the layer, because the overhanging edge continues into the supported edge. The overhang points
of the loop are already computed, so no new geometry or per-layer polygon operation is needed.

**The zone covers existing vertices.** The pass reclassifies the candidate points the perimeter already
has; it inserts no point at the edge of the zone. On a dense outline (a cylinder) the seam lands just
outside the zone. On a polygonal outline with long edges it goes to the next candidate corner, which can
be far: on lidbox the nearest seam moved 79.55 mm, from the corner at the bridge to the next corner of
the box.

## Tests (Catch2, `tests/fff_print/test_seam_perimeters.cpp`)

**Reproducer.** "Seam keeps away from the anchors of a bridge" generates the model: two r6 cylinders,
25 mm high and 30 mm apart, joined by a 6 × 5 mm slab at z 15–20. It slices the model with aligned and
with nearest seams.
- **Anchors:** the four concave corners where the long sides of the slab (y = ±3) meet the circles, at
  x = √27 and 30 − √27 in mesh coordinates. The outline is symmetric, so the mesh origin is the centre of
  the bounding box of the external perimeters shifted by 15 mm.
- **Bridge layers:** the layers that print bridge infill or overhanging perimeters.
- **Seams:** the start of each external loop after a travel. The overhanging parts of a loop are part of
  the loop and are not counted as starts.
- **Assertion:** every seam on a bridge layer lies at least 2 × the external perimeter width (0.9 mm)
  from every anchor.

| | aligned | nearest |
|---|---|---|
| master a7338c879c (`tests/test-base.txt`) | FAIL, 0.215 mm | FAIL, 0.216 mm |
| head (`tests/test-head.txt`) | pass, 0.995 mm | pass, 0.987 mm |

**Unit tests** (all in `[Seams]`):
- "Common points next to an overhang rank as overhangs" (`tests/unit-head.txt`, 68 assertions): the
  distance; the start at the edge of the layer below and its cap of one width; no extension without a
  layer below or from a point the angle test flags; an isolated overhang point; an overhang across the
  start of the loop (wrap-around at index 0); the disabled case; painted points; the no-candidate guard;
  a loop that overhangs as a whole.
- "Overhang neighbourhood of a loop of three points".
- "Nearest corner skips a corner next to an overhang": `NearestCorner` skips the penalised corner while
  a supported common point exists, and falls back to it when every point overhangs.

All `[Seams]` tests: master 45/46 test cases, where the failing one is the reproducer (the unit tests
need the new code and are left out of the master build); head 49/49. The full ctest on head passes 22/22
(`tests/ctest-head.txt`).

**The cap is pinned.** In the section on the cap the layer below ends at x = 2, so the capped extension
ends at x = 3.55. A common point at (2.6, 0) lies 0.95 mm from there and must stay common; the point at
(2.8, 0) lies 0.75 mm from there and must become an overhang. `scripts/mut.sh` rebuilt the test with the
cap mutated in `classify_overhang_neighbourhood` and ran it:

| cap | result | failing checks |
|---|---|---|
| 0.5 × width | fails (`tests/mut-0.5.txt`) | (2.8, 0) stays common, in four sections |
| 1 × width (the code) | passes | |
| 2 × width | fails (`tests/mut-2.0.txt`) | (2.6, 0) becomes an overhang |
| 3 × width | fails (`tests/mut-3.0.txt`) | (2.6, 0), and the point next to an isolated overhang point |

The bridge layer of bridge_cyl in the corpus profile (Core One HF 0.4, 0.20mm SPEED):

| | master | head |
|---|---|---|
| aligned (also with scarf and with staggered inner seams) | 0.22 mm from an anchor | 0.99 mm |
| nearest | 0.22 mm | 4.14 mm |

Per decision A only the bridge layer (z 15.2) is penalised, by decision and not by accident. The 24
slab layers above it are supported by the slab and are not penalised, so their seam still sits 0.22 mm
from an anchor corner, as on master. With aligned seams that is now the anchor corner at the other end of
the slab: the seam line of the slab follows the bridge-layer seam there (19.84 mm, the whole-line effect,
see the corpus). With nearest seams the slab layers are unchanged.

## Corpus

Master a7338c879c against head.

Inputs:
- the E39 generated models (`evidence/39/scripts`: bridge_cyl, bridge_arch, box, cup, lidbox, scarf,
  painted and unpainted cylinders);
- `scripts/gen_extra.py`: bridge_box, window_box, shelf, tplate, bridge_grid and tall_cup;
- the E18 projects i166–i169 and i171–i173 (i170 was not available).

Each input was sliced in aligned, nearest, rear and random modes, plus four scarf and staggered variants:
104 G-code files, at most 4 slices in parallel. `scripts/cmp315.py` masks the time stamp and the random
metadata ids, pairs the perimeter loops per layer, and classifies every external seam that moved:
- **near:** the master seam lay within 2 × the external width of an overhang or a bridge of its layer;
- **near+:** within that distance + 0.5 mm, which allows for the model surface against the extrusion
  centre line, and arcs taken as chords;
- **string:** an aligned seam line that the placer moved as a whole because one of its layers is near;
- **micro:** moved less than 0.05 mm, the same seam re-projected because the simplified point set changed;
- **other:** anything else.

**"Near" is generous on purpose.** The script sees only the G-code, not the placer's classification. It
counts a seam as near when it is close to any overhanging perimeter or any bridge infill of the layer,
and bridge infill touches the perimeter along the whole anchor. It finds overhanging loop parts
geometrically (more than 0.29 mm outside every perimeter of the layer below), not with the slicer's
angle test, and "near+" and "string" widen it further. A seam counted as near therefore did not
necessarily lie in the penalised zone. The classes are meant to find the opposite: a seam that moved far
from every overhang ("other"). Apart from i173 (noise, see below) there are none.

**Rear and random:** all byte-identical, except i173, which also differs between two runs of the same
binary (painted fuzzy skin, `corpus/i173-run-to-run.txt`; the #317 corpus saw the same).

**Aligned and nearest:** 83 of 104 files are identical. The files that differ, i173 excluded:

| file | external seams moved | near | near+ | string | micro | other | moved by (mm) |
|---|---|---|---|---|---|---|---|
| bridge_cyl aligned (+ staggered) | 50 | 6 | 0 | 44 | 0 | 0 | 2.22–20.49 |
| bridge_cyl aligned + scarf | 50 | 4 | 0 | 46 | 0 | 0 | 2.25–20.49 |
| bridge_cyl nearest | 1 | 1 | 0 | 0 | 0 | 0 | 4.17 |
| bridge_grid aligned | 560 | 20 | 1 | 539 | 0 | 0 | 1.93–59.97 |
| bridge_grid nearest | 2 | 2 | 0 | 0 | 0 | 0 | 1.93 |
| i166 aligned | 287 | 1 | 0 | 286 | 0 | 0 | 1.40–27.55 |
| i168 aligned | 4 | 4 | 0 | 0 | 0 | 0 | 0.25–1.12 |
| i168 nearest | 69 | 63 | 0 | 2 | 4 | 0 | 0.00–8.55 |
| lidbox_h20 aligned | 15 | 1 | 0 | 14 | 0 | 0 | 127.43 |
| lidbox_h20 nearest | 1 | 1 | 0 | 0 | 0 | 0 | 79.55 |
| lidbox_h30 aligned | 150 | 2 | 1 | 147 | 0 | 0 | 79.10–79.55 |
| lidbox_h30 nearest | 1 | 1 | 0 | 0 | 0 | 0 | 79.55 |

- **Nearest:** every moved seam is near or micro, apart from two string moves in i168.
- **Aligned, whole-line moves:** a near seam can move the whole seam line of its object, on layers that
  are not near an overhang themselves. The aligned placer builds seam strings across layers; the
  penalised point changes the score of the string through the near layer, and a different string wins.
  - i166: 287 seams moved 1.4–27.6 mm because of one layer at z 0.27.
  - bridge_grid: 539 line moves plus 21 near ones.
  - lidbox: whole lines moved 79–127 mm.
  - bridge_cyl: the line of the slab moved to the anchor corner at the other end of the slab (19.84 mm),
    and the line of the cylinder above the slab moved 2.25 mm.
  - Real overhang points already move lines like this on master.
- **Round 1 against round 2:** with the zone measured from the edge of the layer below, i168 aligned moves
  4 seams instead of 30. The bridge-layer seam of bridge_cyl (aligned) now lands at the other end of the
  slab, 0.99 mm from the anchor there; round 1 put it 1.33 mm from the anchor at the master end.
- **No change:** window_box, shelf, tplate, bridge_box and bridge_arch slice identically: no seam there
  was near an overhang.
- **i173:** base to head differs in every mode, by the same amounts as two runs of the head binary
  (`corpus/i173-run-to-run.txt`), so it shows nothing about the fix.

Details per seam: `corpus/moves.txt`; summary: `corpus/compare.txt`.

## Timing

The master and head CLIs were run interleaved in one job (same load), 5 runs each. Medians in ms:

| model | aligned master | aligned head | nearest master | nearest head |
|---|---|---|---|---|
| bridge_grid (100 bridges, 300 layers) | 2652 | 2615 | 2745 | 2735 |
| tall_cup (r40, 120 mm, 600 layers) | 9129 | 9548 | 8689 | 8430 |
| i166 | 1652 | 1696 | 1611 | 1583 |

There is no difference beyond the run-to-run spread (`corpus/timing.txt`). The host was busier than in
round 1: tall_cup ranged from 3.5 s to 11 s for both binaries. The new pass builds a distancer only for
loops that have an overhang.

## Scripts

`scripts/`: `gen_extra.py` (extra models; needs `gen_models.py` from `evidence/39/scripts`), `list.sh` and
`list.txt` (the corpus), `slice.sh`, `build.sh`, `ctest.sh`, `timing2.sh`, `mut.sh`, `cmp315.py` with `gcode.py`. Run
the Python scripts with `python3 -B`.

## Not verified

No print. The issue gets `needs-print-test`.
