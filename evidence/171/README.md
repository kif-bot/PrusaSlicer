# #171 (#172): adaptive cubic density per region

Commit under test: `59c34832dc` (branch `epic/171-adaptive-octrees`, rebased onto master `2d85dac378` after #694). The measurements below were made on `9c044d049b` (on master `01f85b6718`); the rebase and review round 1 changed only the test and added a cancel check before each octree build.

## Test
"Adaptive cubic infill of each region has the density of that region" (`tests/fff_print/test_fill.cpp`):
a 20 mm box with 10 % adaptive cubic infill, sliced without and with a modifier that sets 50 % over its
upper half. The sparse infill length of the layers up to 8 mm must be equal.

| Build | Runs | Result |
|---|---|---|
| master sources + the new test | 3 | fails 3/3 (the averaged 30 % octree densifies the lower half) — `test-master.txt` |
| fix | 3 | passes 3/3 — `test-head.txt` |
| fix, full ctest | 1 | 22/22 — `ctest-head.txt` |
| `59c34832dc` (rebased, tightened test), test and full ctest | 3 + 1 | passes 3/3 (6 assertions); ctest 22/22 — `test-head-r2.txt`, `ctest-head-r2.txt` |

After review round 1 the test also checks that the modifier half gets more than twice the infill it has without the modifier. On master it still fails on the first check, the unchanged lower half.

## Corpus G-code diff

The G-code has a few arcs (G2/G3). `scripts/difflayers.py` keeps them as arcs with their arc length and prints the total length per role at the end of each `difflayers-*.txt`; the numbers below are the same as without the arcs, which are on perimeters and equal in both builds.
Both builds have #742 and #743 applied (`TriangleMeshSlicer.cpp`, `Fill/FillBase.cpp`), so that the
run-to-run differences of #713 do not show; they differ only by this fix (`scripts/job2.sh`).
Inputs: the #168, #171 and #172 projects (attached to the upstream reports, not copied here), and
`tests/data/overhang.obj` and `tests/data/A_upsidedown.obj` with adaptive cubic and with support cubic.

| Input | Result |
|---|---|
| overhang, A_upsidedown × adaptive / support cubic (one region) | identical G-code (metadata ids and times aside) |
| #168 (adaptive cubic 15 %, a modifier with other perimeters, same density) | identical |
| #171 (6 objects, an adaptive range and a 65 % adaptive modifier among them) | only sparse infill changes: 741 of 751 layers, 4,164 m → 3,601 m. Bridge and solid infill change on 1 layer each by under 0.03 m (anchoring of the bridge over the new sparse infill). Perimeter lengths are equal; the external perimeters of some layers start at another point because the travel order follows the new infill. `difflayers-i171.txt` |
| #172 (boxes with a 5 % base and a 60 % modifier) | only sparse infill changes: all 180 layers, 643 m → 538 m. `difflayers-i172.txt` |

Pictures (`scripts/render.py`):
- `png/i171-{master,fix}-z60.png`: z 60, below the range and the modifier. On master objects 3 and 6
  are denser than the others; with the fix all six objects have the same infill.
- `png/i172-{master,fix}-z18.png`: on master the 5 % base of the adaptive-to-adaptive box (bottom left)
  and of the support-to-support box (bottom right) is as dense as the averaged density; with the fix it
  matches the 5 % base of the other boxes, and the modifier parts keep their own density.

2.9.7 behaves like master (`evidence/18`), so this goes beyond parity. Print test: not needed; each
region now gets the density it is configured with, and the octree construction itself is unchanged.
