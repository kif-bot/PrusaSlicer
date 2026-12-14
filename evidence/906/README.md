# #906 The check's nozzle-level zone on printers without a gantry model: evidence

Epic #7, follow-up of #772 (PR #904). Owner decision A: on a printer without a gantry model the
plater draws the check's own zone at the nozzle level, the bounding box of the object widened by
`extruder_clearance_radius` plus the nozzle square, instead of the round offset of 2.7. The corners
look boxy instead of round; this look change is intended.

- After: branch `epic/7-906-check-zone-outline`, head 708d517a88, on master 0f82746e90.
- Before: master 0f82746e90. The same build tree was used with the production files of the change
  put back to master and base variants of the new tests (`tools/redgreen.sh`, `tools/mkbase.py`),
  then with the head files again.

## Setup

An Original Prusa MK2.5S project ("Prusa MK2.5S 0.4", "0.20mm NORMAL @MK2.5 0.4", "Prusament PLA
@MK2.5_MK3 0.4") with `complete_objects` and three 10 mm tall objects in this model order, made by
the CLI without arranging (`tools/make_project.sh`):

| object | shape                   | place (mm)                                                      |
|--------|-------------------------|-----------------------------------------------------------------|
| 1.stl  | 20 x 20 mm box          | X 50..70, Y 110..130                                            |
| 2.stl  | cylinder of 20 mm       | X 150..170, Y 110..130                                          |
| 3.stl  | 10 x 10 mm box          | `plain`: X 105..115, Y 40..50; `corner`: X 86..96, Y 146..156   |

The MK2.5S has no gantry model, so the collision check uses its generic model: the nozzle (a 10 mm
square) at the nozzle level, a box of `extruder_clearance_radius` at 1 mm, which sweeps the
bounding box of the part of the object above 1 mm, and a gantry box over the whole bed at
`extruder_clearance_height`. The profile has `extruder_clearance_radius = 20` and
`extruder_clearance_height = 20` (`after/cli-plain.txt`). In the `corner` project the small box lies
in the corner of the check's zone of the 20 mm box (16 mm from its corner along X and Y, 22.6 mm
diagonally), outside the round outline of 20 mm.

`tools/shots.py` drives the app through its test server on Xvfb (software OpenGL, 1600x1000), top
view, and takes each drag shot with the mouse button still down at the end of the drag;
`tools/run.sh shots.py <out dir> <variant>` runs it from the root of a build workdir inside the
build environment (`tools/drv.py` is the helper of `evidence/699/tools`). The same scripts and
projects are used for both builds. The `compare-*.png` files crop the bed (`tools/compare.py`):
before (left), after (right). The full screenshots are in `before/` and `after/`.

## 1. The last object is dragged: `compare-plain-2-drag-last.png`

The small box is printed after the 20 mm box and the cylinder and is dragged from Y 45 to Y 75 mm.
Before: round outlines, the hull grown by 20 mm (a rounded square around the box, a circle of
30 mm around the cylinder). After: the check's zone, the bounding box of each object widened by
20 mm with sharp corners, a 60 mm square around both the box and the cylinder.

## 2. In the corner of the zone: `compare-corner-2-drag-last.png`

The small box of the `corner` project, held by the mouse. Before: it lies outside the round outline
of the 20 mm box, so the plater shows room there. The CLI of both builds with `--export-gcode
--fail-on-sequential-collision` reports "Extruder will crash into 1.stl while printing 3.stl." and
exits with 3 (`before/cli-corner.txt`, `after/cli-corner.txt`; the check is unchanged). After: the
small box overlaps the corner of the drawn zone, as the check says.

## 3. The first object is dragged: `compare-plain-3-drag-first.png`

The 20 mm box, printed before the others, is dragged from Y 120 to Y 70 mm. The outlines around the
cylinder and the small box are those of the reversed shape (where an object printed before them may
not be). Before: round. After: their hulls swept by the box of the clearance radius: a 50 mm square
around the small box, a square with corners rounded by the cylinder (radius 10 mm) around the
cylinder. The check sweeps the bounding box of the object printed first, here the dragged box, so
for a box this is exactly the check; for a dragged object whose hull is not its bounding rectangle
the corners of its bounding box reach further than its hull (documented at
`reversed_sequential_clearance_shape()`).

## Geometry and agreement with the check

`sequential_clearance_shape()` of a printer without a gantry model now takes the lower slices of the
check's own generic geometry (`sequential_printer_geometry()`): the nozzle as `nozzle_polygons` and
the box of 1 mm as `nozzle_boxes`; the gantry box at the clearance height stays the higher slice of
#772. The outline of an instance (`sequential_clearance_outline(instance, shape)`, which the plater's
cache now calls) is the zone of the nozzle around the hull at the nozzle level
(`Sequential::calc_NozzleUnreachableZone()` with the check's preprocessing) plus, for each box, the
zone the check builds around the hull above the box (`sequential_gantry_zone()`). An object lower
than 1 mm has the nozzle zone only, as in the check. Printers with a gantry model have no nozzle
boxes and keep the outline of the hull, unchanged.

`tests/fff_print/test_sequential_clearance.cpp` (`[SequentialPrint]`), on a custom printer (no
`printer_model`) and on the MK2.5S, clearance radius 20 mm, objects 5 mm tall:

- probes at the corners: a 5 mm square on each diagonal of a 20 mm square and of a 20 mm cylinder,
  3 mm inside the corner of the check's zone and outside the round outline, conflicts in the check
  and overlaps the drawn outline (both print orders for the square); 2 mm beyond the corner it does
  neither;
- probes along 16 rays (axes, diagonals and between them) from the square and the cylinder, for
  objects printed before and after the probe: a probe more than 0.3 mm from the boundary of the
  drawn outline conflicts exactly when it overlaps it (`check_outline_rays()`, shared with the
  existing test of the gantry printers);
- a plate of 0.5 mm has the zone of the nozzle only (5 mm), in the check and in the outline;
- the shape lists the nozzle and the 1 mm box of the generic model; the reversed shape sweeps the
  hull by the box; missing gantry data falls back to the generic shape; printers with a gantry model
  (CORE One, MK4, MINI) have no nozzle boxes;
- an object 1045 mm from its origin keeps its whole zone on a generic printer, within the range of
  the coordinates.

`src/slic3r-shared/test/Slic3r/App/Plater/SequentialClearanceTests.cpp` (`[SequentialClearance]`):
on a project whose printer has no gantry model, the outline of the cache around a 20 mm box printed
before the moving one is the 60 mm square with its corners, which the round outline does not cover;
the same around a box printed after it; a wider radius computes it again. On the CORE One and the
MK4 the outlines stay those of the nozzle slice of the hulls.

## Test results

| run | build | result |
|-----|-------|--------|
| `[SequentialPrint]` fff_print_tests | before (base variant of the tests) | 1 of 33 test cases failed, 963 assertions: all corner probes (16 + 8 reversed), the ray probes off the round outline, the 0.5 mm plate (`before/fff-sequentialprint.txt`) |
| `[SequentialPrint]` fff_print_tests | after | 33 test cases, 14640 assertions passed (`after/fff-sequentialprint.txt`) |
| `[SequentialClearance]` slic3r-shared-tests | before | 1 of 15 test cases failed, 9 assertions: the corners and areas of the generic outline (`before/shared-sequentialclearance.txt`) |
| `[SequentialClearance]` slic3r-shared-tests | after | 15 test cases, 620 assertions passed (`after/shared-sequentialclearance.txt`) |
| ctest, 22 suites | after | 21 passed; slic3r-shared-tests failed 1 of 1560 test cases in each of two runs, a different timing test each time ("LoadingProgressDialog cancel stops the loading jobs" in `after/ctest-run1.txt`, "Slice N beds", a 5 s limit for slicing 5 beds, in `after/ctest.txt`); each passed 3 of 3 runs alone (`after/flake-*-alone.txt`). Neither touches sequential printing. |

The new tests take about 17 s together (`--durations` in `after/fff-sequentialprint.txt`).
