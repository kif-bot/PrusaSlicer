# #173: painted fuzzy skin on perimeters that are not painted

Commit under test: `cec3b3a176` (branch `epic/173-fuzzy-core`, rebased onto master `03a39a4f18`). Round 1 was `1cdce99f37` on master `6503a3ded6`; the round 2 change is described in "Round 2" below.
The triage (`evidence/18`, section #173) showed the same result on master and 2.9.7.

## Cause
`fuzzy_skin_segmentation_by_painting` uses the multi-material painting segmentation, limited to one
external perimeter width from the outline of each island. That segmentation gives the rest of each
island, its core, to the state that covers most of the island. For multi-material painting this is
intended. For fuzzy skin, the core became fuzzy whenever most of an island was painted. Perimeters
that run through the core are then fuzzy although nothing near them is painted. Examples are the
perimeters around another part or a modifier region inside the island: the window frames and the
inner frame and numbers of the plates in the #173 project.

## Fix
`segmentation_by_painting` takes a `SegmentationCore`. The multi-material segmentation keeps the
dominant state (`DominantState`). The fuzzy skin segmentation leaves the core unpainted
(`UnpaintedState`).

## Test
"Painted fuzzy skin stays on the painted walls" (`tests/fff_print/test_perimeters.cpp`): a 20 mm box
with fuzzy skin painted on its outer walls, and a modifier column of 4 × 4 mm in its middle with
another number of perimeters. The column has its own perimeters, and the perimeters of the box run
around it, 8 mm from the painted walls. A smooth convex loop lies on its convex hull, a fuzzy one has
points inside it.

| Build | Runs | Result |
|---|---|---|
| master + the new test | 3 | fails 3/3: the loops around the column are fuzzy (0.30–0.47 mm inside their hull; the jitter is random) — `test-master.txt` |
| fix | 3 | passes 3/3 (9 assertions) — `test-head.txt` |
| fix, full ctest | 1 | 22/22 suites pass — `ctest-head.txt` |

## Corpus
The #173 project (attached to the upstream report, not copied here), sliced by master and by the fix.
It has two beds.

`jitter.txt` (`scripts/fuzzpaint.py`) splits the jittery perimeter segments (shorter than 0.35 mm,
turning by more than 20°) into those within 1 mm of a painted facet of that layer and the rest. Bed 2
is measured with the painted facets moved by −460 mm in x, its position in the project.

| | External perimeter, near paint | External perimeter, far from paint |
|---|---|---|
| bed 1, master → fix | 24,863 → 24,283 mm | **3,718 → 360 mm** |
| bed 2, master → fix | 15,922 → 15,966 mm | **26,219 → 433 mm** |

The jitter near the paint stays. The jitter far from the paint goes down to what the measurement
also counts on smooth curves: text and rounded corners have short turning segments.

`role-lengths.txt` (`scripts/rolelen.py`) lists the extrusion length and moves per role:
- External perimeters: 4.6 m (bed 1) and 8.6 m (bed 2) shorter, because the zigzag of fuzzy skin
  is removed.
- Inner perimeters: the same length (99,863 → 99,860 mm on bed 1, identical on bed 2), never
  fuzzy. On bed 1, they have 1,296 fewer moves because fewer painted/unpainted region boundaries
  cross them (bed 2: one fewer). With fewer splits, the jitter measurement sees more consecutive
  segments of tight curves, so its inner perimeter number on bed 1 rises (861 → 1,153 mm). The
  inner perimeters themselves are not fuzzy (only the first perimeter is ever made fuzzy).
- Internal infill on bed 1: −3 mm of 133 m and 3 more moves, where the fills of the painted and
  unpainted regions are split differently. Bed 2: solid infill +3 moves, same length.
- All other roles: identical.

The G-code has arcs (G2/G3). All the scripts follow them: `rolelen.py` counts their arc length,
`fuzzpaint.py` treats them as smooth (not jitter), and the plots draw them. An earlier version of
these numbers ignored the arcs.

## Pictures
- `png/bed2-z2.0-zoom.png`: bed 2, z 2.0, a corner of a plate. On master the inner frame and the
  number are fuzzy. With the fix only the painted outer wall is fuzzy.
- `png/bed2-z2.0.png`: the whole layer.
- `png/bed1-z71-{master,fix}.png` (`scripts/fuzzplot.py`, painted facets in green): the window
  frames of the #173 triage picture. With the fix only the painted walls are fuzzy.
- `png/bed1-z21.6.png`: the bed 1 layer with the most jitter far from paint on master.

Print test: not needed (the change removes fuzzy skin only where nothing is painted, and keeps it on painted walls with a negative XY size compensation).
`scripts/job.sh` builds master and the fix and slices the project; `job2.sh` and `job3.sh` rerun the
test and ctest.

## Round 2
Review round 1 found that a negative XY size compensation could remove fuzzy skin from painted walls.
- **Cause:** the compensation shrinks the slices after the segmentation, so the external perimeter moves inwards by its amount. With the core no longer painted, the external perimeter could leave the painted band, which is one external perimeter width deep.
- **When it happened:** a box painted all around lost its fuzzy skin from −0.25 mm on a 0.4 mm nozzle and from −0.15 mm on a 0.25 mm nozzle.
- **Fix:** the painted band of the fuzzy skin segmentation is now deeper by the amount of a negative XY size compensation.

| Build | Runs | Result |
|---|---|---|
| `cec3b3a176`, both fuzzy skin tests | 3 | pass 3/3 (13 assertions in 2 test cases) — `test-head-r2.txt` |
| round 1 source of `MultiMaterialSegmentation.cpp`, same tests | 3 | the new test "Painted fuzzy skin stays with a negative XY size compensation" fails 3/3 (outer loop on its hull) — `test-round1-r2.txt` |
| `cec3b3a176`, full ctest | 1 | 22/22 — `ctest-head-r2.txt` |

The corpus project has no XY size compensation, so the round 2 change adds nothing to its band, and the corpus numbers above stand. The rebase onto master brings in #742, which changes where sliced loops start. That shows in every G-code, not only in the fuzzy skin.
