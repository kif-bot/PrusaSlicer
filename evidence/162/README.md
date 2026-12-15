# E17 S5: Classic perimeter order around a hole that lost its ring of inner perimeters (#162)

Reproducer: build the S5 head on fork master `d6006372b0`, and slice the inputs (`after/`, `out-s5`). Then swap in
master's `src/libslic3r/src/libslic3r/PerimeterGenerator.cpp` in the same build tree, and slice them again (`before/`,
`out-master`). The test file is the S5 one in both builds, so the new tests also ran against master's code.

## Root cause
With 3 or more perimeters, the Classic generator nests each hole loop under the hole loop one level deeper, so a hole
prints from the inside out. Where the wall between a hole and the outer contour, or another hole, is too thin for an
inner perimeter, the ring of inner perimeters around the hole breaks. Detect thin walls makes that more likely,
because each of its inner offsets is an opening that also removes narrow necks. The hole loop then finds no enclosing
hole loop and nests under the contour, as a sibling of the inner perimeters beside it. `traverse_loops_classic()`
chained all siblings by nearest neighbour from the origin, so the external loop of such a hole was often printed
before the inner perimeter it lies against.

On #162 with thin walls on, the inner perimeter around the two holes is one C-shaped loop open towards the edge, and
both hole loops are its siblings (`before/i162-thinwalls-z1.0.png`: runs 2 and 3 are the external loops of the holes,
run 4 the inner perimeter beside them). With thin walls off the ring stays closed and the order is right.

## Fix
`traverse_loops_classic()` chains the siblings deepest first, by nearest neighbour within each depth. Each depth
starts where the previous one ended. Among the children of a contour every contour child is deeper than every hole
child, so the inner perimeters come before a hole that lost its ring. Where all siblings have the same depth, the call
is the old one, so the order is unchanged. External perimeters first still reverses the whole order. Arachne does not
use this function.

## Tests (`tests/fff_print/test_perimeters.cpp`, tag `[ClassicOrderE17]`)
- A 100 x 100 square with a 20 x 20 hole 2.5 mm from the edge, Flow 1 mm, 3 perimeters, run through
  `PerimeterGenerator::process_classic`. Four placements of the hole, thin walls on and off, external perimeters first
  on and off. The inner perimeters within 1.5 widths of the hole's external loop come before it, or after it with
  external perimeters first.
  - master: all 16 combinations fail;
  - S5: all pass.
- A sliced 40 x 40 x 1 mm plate with an 8 x 8 mm hole 1.2 mm from the middle of each edge, Classic, 3 perimeters,
  thin walls on and off: on each of the 5 layers, the inner perimeter beside each hole comes before its external
  perimeter in the G-code. Where the plate lies on the bed the order was already right on master, so this guards the
  G-code path; the harness case above is the reproducer.
- Results (`tests/`, head `9b636d9276` = S5 merged with master `d6006372b0`):
  - `[ClassicOrderE17]`: master 16 of 186 assertions fail (every harness combination; the plate passes), S5 186 of 186 pass;
  - `[Perimeters]` (798 assertions), `[Seams]`, `[GCode]`, `[Fill]`, `[Bridging]`, `[Shells]`: pass on S5;
  - full ctest on S5: 22 of 22 suites pass (`tests/ctest.txt`).
- The slices come from the build of the same `PerimeterGenerator.cpp` one test-only commit earlier; the tests were
  rerun after the plate test got an explicit brim width (0) and layer heights.

## G-code (MK4 0.4 mm, 0.20 mm SPEED unless the project sets its own; `metrics.md`, `diff-summary.txt`)
- **G-code:** "identical" is byte-identical apart from the generation time and the random UUIDs of the metadata block.
  - 19 of 26 cases are identical, including all 8 Arachne cases.
  - The 7 that differ are exactly the Classic cases in which S5 found a sibling set of mixed depth
    (`mixed-siblings.txt`, from a job-only stderr line, `job/s5dbg.py`). Every such set contains a hole loop shallower than
    the deepest sibling: a hole that lost its ring.
  - Every changed layer is one of those layers, or the travel into the next layer (`changed-layers.txt`).
  - The extruded segments are the same in every changed layer, except one layer of #162 whose external loop starts at
    another point. Per role, the extruded length matches within 0.001 mm (`material-check.txt`). Only the order, the
    start points and the travel change.
- **EbI** (mm of external perimeter printed before the inner perimeter beside it, `scripts/e17metrics_s1.py`):
  - #162 thin walls on: 545.3 mm on 10 layers → 0. Thin walls off: 0 → 0.
  - #161 funnel, Classic: 6834.1 mm on 83 layers → 0.
  - #157 honeycomb, Classic: 3963.0 mm → 0.
  - `seam_test_object` and `extruder_idler`, Classic, thin walls on/off: 142.8 / 109.5 and 35.3 / 19.0 mm → 0.
- **Perimeter starts in air** and **pRev** with a gap of at least 0.3 mm past the layer below, and unsupported
  perimeter length (`scripts/e17metrics.py`, `E17_GAP=0.3`): unchanged in every case.
- **Travel:** +1.2 % in total. #157 honeycomb +8.9 % and #162 +6.6 %: the holes that lost their ring now wait until
  the inner perimeters are done, instead of being picked up on the way. The #161 funnel −0.8 %, the rest +0.1 % or less.
- **Unchanged, as guards:** the generated rings, #159 holes, #153 overhang, the funnel without thin walls, and
  `20mm_cube`, `bridge`, `frog_legs` with Classic.

## Layer plots
`*/i162-thinwalls-z1.0.png`, `*/i161-funnel-classic-z0.5.png`: the layer below in grey, the layer coloured by print
order (dark first), the start of each run numbered. A red ring marks a run that starts off the layer below.

## Scripts
- `job/`: the job (`s5.sh` slices and tests, `s5t.sh` the tests-only rerun, `run.sh` the slicer calls, `cases.txt`),
  and the analysis (`analyze.sh`, `layer-checks.py`).
- `scripts/`: the metrics and diff tools. They need shapely and numpy, for example run through
  `uv run --no-project --with shapely --with numpy`.
