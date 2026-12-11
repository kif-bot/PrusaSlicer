# #315: keep the seam away from bridges and overhangs

Fix commit b687fa7ea6 on `epic/315-seam-near-bridge`, based on master c2a8a28d5a (after #872 and #862).
Owner decision A (#315, `decisions` E39): no new setting. Seam candidate points within 2 × the external
perimeter width of a bridge or an overhang on the same layer rank like overhang points. This applies to
aligned and nearest placement only, and a seam moves only where a non-penalised candidate exists.

## Change

- `SeamPerimeters.cpp`: `Impl::classify_overhang_neighbourhood` reclassifies the common points of a
  perimeter as overhangs when they lie closer than `2 × external perimeter width` to an overhang of the
  same perimeter. Before the distance is measured, each overhang is extended along the loop by one
  external perimeter width, because the overhanging extrusion starts about that far past the support
  edge (0.45 mm in the bridge_cyl G-code). The pass leaves painted points alone, and it does nothing on a
  loop where no other common point would be left. `LayerInfo` records the widest external perimeter of
  the layer.
- `SeamPlacer.cpp`: `get_params` sets the factor to 2. `get_perimeters` sets it to 0 for rear and random
  placement. `NearestCorner` no longer returns an overhang corner while the perimeter has a common point
  that does not overhang. Without this, nearest placement took the penalised anchor corner anyway.

Why the overhang flags of the loop are enough: a bridge and its anchor always lie on the same boundary
loop of the layer, because the overhanging edge continues into the supported edge. The overhang points
of the loop are already computed, so no new geometry or per-layer polygon operation is needed.

## Reproducer (Catch2, `tests/fff_print/test_seam_perimeters.cpp`)

"Seam keeps away from the anchors of a bridge" generates the model: two r6 cylinders, 25 mm high and
30 mm apart, joined by a 6 × 5 mm slab at z 15–20. It slices the model with aligned and with nearest
seams.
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
| master b6aa401322 (`tests/test-base.txt`) | FAIL, 0.215 mm | FAIL, 0.216 mm |
| head (`tests/test-head.txt`) | pass | pass |

"Common points next to an overhang rank as overhangs" is a unit test of the classification
(`tests/unit-head.txt`, 19 assertions). All `[Seams]` tests: master 45/46 test cases, where the failing
one is the new reproducer; head 47/47. The full ctest on head passes 22/22 (`tests/ctest-head.txt`).

The bridge layer of bridge_cyl in the corpus profile (Core One HF 0.4, 0.20mm SPEED):

| | master | head |
|---|---|---|
| aligned (also with scarf and with staggered inner seams) | 0.22 mm from an anchor | 1.33 mm |
| nearest | 0.22 mm | 4.14 mm |

Per decision A only the bridge layer (z 15.2) changes. The 24 slab layers above it are supported by the
slab and keep their seam in the anchor corner (0.22 mm), as on master.

## Corpus

Master b6aa401322 against head. The only commits between b6aa401322 and the head's base (#861, #862)
change the platform job shutdown and preset saving, not slicing. A rerun of the master CLI reproduced the
master bridge_cyl G-code byte for byte.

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

**Rear and random:** all byte-identical, except i173, which also differs between two runs of the same
binary (painted fuzzy skin, `corpus/i173-run-to-run.txt`; the #317 corpus saw the same).

**Aligned and nearest:** 83 of 104 files are identical. The files that differ, i173 excluded:

| file | external seams moved | near | near+ | string | micro | other | moved by (mm) |
|---|---|---|---|---|---|---|---|
| bridge_cyl aligned (+ scarf, + staggered) | 1 | 1 | 0 | 0 | 0 | 0 | 6.79 |
| bridge_cyl nearest | 1 | 1 | 0 | 0 | 0 | 0 | 4.17 |
| bridge_grid aligned | 560 | 20 | 1 | 539 | 0 | 0 | 1.93–59.97 |
| bridge_grid nearest | 2 | 2 | 0 | 0 | 0 | 0 | 1.93 |
| i166 aligned | 287 | 1 | 0 | 286 | 0 | 0 | 1.40–27.55 |
| i168 aligned | 30 | 10 | 2 | 12 | 6 | 0 | 0.00–7.00 |
| i168 nearest | 69 | 63 | 3 | 1 | 2 | 0 | 0.00–8.55 |
| lidbox_h20 aligned | 15 | 1 | 0 | 14 | 0 | 0 | 127.43 |
| lidbox_h20 nearest | 1 | 1 | 0 | 0 | 0 | 0 | 79.55 |
| lidbox_h30 aligned | 150 | 2 | 1 | 147 | 0 | 0 | 79.10–79.55 |
| lidbox_h30 nearest | 1 | 1 | 0 | 0 | 0 | 0 | 79.55 |

- **Nearest:** every moved seam is near, near+ or micro, apart from one string move in i168.
- **Aligned:** a near seam can move the whole seam line of its object, on layers that are not near an
  overhang themselves. i166 moved its line 24 mm because of one layer at z 0.27; bridge_grid moved 539
  seams. The seam string that the aligned placer builds through the near layer changes its score, and a
  different string wins. Real overhang points already have this effect on master.
- **No change:** window_box, shelf, tplate, bridge_box and bridge_arch slice identically: no seam there
  was near an overhang.
- **i173:** base to head differs in every mode, by the same amounts as two runs of the head binary
  (`corpus/i173-run-to-run.txt`), so it shows nothing about the fix.

Details per seam: `corpus/moves.txt`; summary: `corpus/compare.txt`.

## Timing

The master and head CLIs were run interleaved in one job (same load), 5 runs each. Medians in ms:

| model | aligned master | aligned head | nearest master | nearest head |
|---|---|---|---|---|
| bridge_grid (100 bridges, 300 layers) | 2319 | 2370 | 2123 | 2147 |
| tall_cup (r40, 120 mm, 600 layers) | 4074 | 4125 | 3685 | 3534 |
| i166 | 1477 | 1529 | 1724 | 1561 |

There is no difference beyond the run-to-run spread, which is up to ±10 % (`corpus/timing.txt`). The
new pass builds a distancer only for loops that have an overhang.

## Scripts

`scripts/`: `gen_extra.py` (extra models; needs `gen_models.py` from `evidence/39/scripts`), `list.sh` and
`list.txt` (the corpus), `slice.sh`, `build.sh`, `ctest.sh`, `timing2.sh`, `cmp315.py` with `gcode.py`. Run
the Python scripts with `python3 -B`.

## Not verified

No print. The issue gets `needs-print-test`.
