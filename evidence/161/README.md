# E17 S1: Arachne perimeter order (#161, #159, #158; part of #160, #157)

Reproducer: build head `3a7b7361df` on fork master `3eb457e631` and slice the inputs (`after/`); then swap in master's
`src/libslic3r/src/libslic3r/Arachne/PerimeterOrder.cpp` in the same build tree and slice them again (`before/`).
Same tests on both.

## Unit tests (`tests/libslic3r/test_arachne.cpp`)
- `[ArachneOrderE17]` (new):
  - before: 7 of 8 test cases fail (17 of 122 assertions); only "a single perimeter keeps its order" passes;
  - after: 8 of 8 pass (122 assertions).
- Every case also checks that the order is a permutation of the input.
- `[ArachneStubs177]` and `[ArachneInnerCorner176]`: pass before and after.
- `[Perimeters]` (612 assertions) and `[Seams]` (509 assertions) in `fff_print_tests`: pass after.
- ctest after: 22 of 22 suites pass (`after/ctest.txt`).
- Benchmark `[ArachneOrderE17Benchmark]` (`*/benchmark.txt`): 1600 holes with an inner loop and a stub each, plus an
  open wall of 3900 junctions winding between them (4803 extrusions). 0.044 s before, 0.033 s after.

## G-code (MK4 0.4 mm, 0.20 mm SPEED unless the project sets its own; `master-vs-fix.txt`)
Columns:
- layers that differ in their moves;
- EbI: mm of external perimeter printed before the inner perimeter beside it;
- perimeter runs starting in air, and `pRev` (runs starting unanchored whose other end is held), each given as
  "all / with a gap of at least 0.3 mm past the layer below";
- travel.

| case | EbI before | EbI after |
|---|---|---|
| generated rings, 3 perimeters (#161) | 3386.5 mm (39 of 40 layers) | 0.0 |
| #161 funnel | 1416.6 mm | 0.0 |
| #159 holes, z 0.5 / 0.7 | 70.2 / 71.6 mm | 0.0 / 1.2 mm |
| #157 honeycomb | 4183.9 mm | 3286.6 mm |
| `seam_test_object` | 371.0 mm | 89.8 mm |

- **#158 at 0.6 mm, z 5.2** (`*/i158-n6-z5.2.*`):
  - before: the 10 mm line between the posts is the first extrusion of the layer, with both ends in the air;
  - after: it comes after the loops of both posts and starts at the end beside the post printed last.
- **What remains of EbI** is all inner runs shorter than 1 mm, printed after the external perimeter they touch. This is
  the #177 rule, kept on purpose:
  - the 1.2 mm on #159 at z 0.7;
  - the 106.1 mm on the #161 wera project (unchanged);
  - the 3286.6 mm on #157 honeycomb. Master's 889.8 mm from inner runs of 1 mm or more is gone there.
- **#160 spacer, z 5.2:** the 0.1 mm stub is already printed after the perimeter it touches on the base (since #177).
  It lies over air, which is not an ordering question. Unchanged.
- **#157 honeycomb, z 7.8:** the overhang loops in air are unchanged. The count goes from 77 to 78 starts at a gap of
  1.2 mm: the same loops, starting at other points.
- **Unchanged by construction, and confirmed:**
  - every Classic case (identical G-code);
  - the order of the closed loops with external perimeters first (EbI identical in every `-epf` case).
- **Travel:** −2.0 % to +1.3 % per case; −0.2 % in total.
- **Perimeter starts in air with a gap of at least 0.3 mm:**
  - one more on #157 honeycomb z 7.8 (77 to 78, all of them the overhang loops over air of that layer);
  - one fewer on each `extruder_idler_quads` variant (13 to 12; 12 to 11 with one perimeter);
  - none more elsewhere.
- **`pRev` with such a gap:** 2 to 1 on `extruder_idler_quads` and its variants, unchanged elsewhere.
- **Base check:** master `3eb457e631` slices every case exactly like the previous base `edacd1929c`.

## Round 1 vs round 2 (`round1-vs-round2.txt`)
Columns "m" are round 1 (head `b9bb2cbad0`), columns "f" are round 2.
- Round 2 turns an open line only when its first end touches nothing printed before it and its last end does. Round 1
  also turned a line to start near where the previous extrusion ended.
- Layers that differ from master: 1304 in 29 cases → 1057 in 20 cases. Nine cases now slice exactly like master, and no
  case differs that did not before.
- Round 2 vs round 1: 484 layers in 23 cases differ. Travel −0.2 % to +0.3 % per case; +0.01 % in total.
- EbI, starts in air and `pRev` with a gap of at least 0.3 mm are unchanged, with two exceptions on the
  `extruder_idler_quads` variants:
  - 2 more starts in air than round 1 (10 to 12), still one fewer than master;
  - EbI with external perimeters first is back to master's 13770.4 mm (13770.2 in round 1).

## Layer plots
`*/g-rings-z1.0.png`, `*/i158-n6-z5.2.png`: the layer below in grey, the layer coloured by print order (dark first), and a
red ring where a run starts off the layer below. `*.txt`: the runs of the layer in print order.

## Scripts (`scripts/`)
EbI and the other columns of the tables come from `scripts/e17metrics_s1.py` (G-code parsing in `gcodeparse.py`). It
needs shapely and numpy, for example run through `uv run --no-project --with shapely --with numpy`:
- one G-code file: `python3 -B scripts/e17metrics_s1.py scripts OUT.gcode[.gz] OUT.json [--layers z1,z2]`. EbI is
  `ext_before_inner_mm`; the worst layers are in `worst_ebi_layers`, and `--layers` adds the per-layer figures of the given layers under `details`.
- a table like `master-vs-fix.txt`: `python3 -B scripts/s1compare.py scripts RESULTS`, where `RESULTS/out-master/<case>/`
  and `RESULTS/out-fix/<case>/` hold `out.gcode.gz`. Set `A_DIR` and `B_DIR` to compare two other folders.
