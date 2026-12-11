# #772 Generic gantry zone while dragging on printers without a gantry model: evidence

Epic #7, follow-up of #699 (PR #765).

- After: branch `epic/7-772-generic-gantry-zone`, head a084f3e5ca, on master bed1d7bd2c.
- Before: master bed1d7bd2c. The same build tree was used with the four production files of the
  change put back to master and the new tests kept (`tools/redgreen.sh`), then with the head files.

## Setup

An Original Prusa MK2.5S project ("Prusa MK2.5S 0.4", "0.20mm NORMAL @MK2.5 0.4", "Prusament PLA
@MK2.5_MK3 0.4") with `complete_objects` and two boxes in this model order, made by the CLI without
arranging (`tools/make_project.sh`), so the first box is printed first ("Seq.#: 1"). The MK2.5S has
no entry in `resources/data/printer_gantries/geometries.json`, so the collision check uses its
generic model: the nozzle, a box of `extruder_clearance_radius` at 1 mm, and a gantry box over the
whole bed at `extruder_clearance_height`, `2 * extruder_clearance_radius` deep. The profile has
`extruder_clearance_height = 20` and `extruder_clearance_radius = 20` (from the G-code, `before/cli.txt`).

| project  | 1st box (X 95..125, Y 120..150 mm) | 2nd box                              |
|----------|------------------------------------|--------------------------------------|
| `tall`   | 30 x 30 x 60 mm                    | 20 x 20 x 10 mm at X 160..180, Y 40..60 |
| `short`  | 30 x 30 x 15 mm                    | 20 x 20 x 10 mm at X 160..180, Y 40..60 |
| `inband` | 30 x 30 x 60 mm                    | 20 x 20 x 10 mm at X 190..210, Y 95..115 (CLI only) |

`tools/shots.py` drives the app through its test server on Xvfb (software OpenGL, 1600x1000), top
view, and takes each drag shot with the mouse button still down in the middle of the drag;
`tools/run.sh shots.py <out dir> <variant>` runs it from the root of a build workdir inside the
build environment (`tools/drv.py` is the helper of `evidence/699/tools`). The same scripts and
projects are used for both builds. The `compare-*.png` files crop the bed: before (left), after
(right). The full screenshots are in `before/` and `after/`.

## 1. Tall object, the short one is dragged: `compare-tall-2-drag-second.png`

The short box is printed after the 60 mm box and is dragged from X 170, Y 45 mm to X 200, Y 100 mm.
Before: only the outline of the clearance radius (white) around the tall box. After: also the pale
zone of the generic gantry box: a band across the whole bed (clipped to the bed) from Y 100 to
170 mm, i.e. the tall box (Y 120..150) widened by the clearance radius of 20 mm on both sides
(measured on the screenshot, about 2.29 px per mm). The dragged box enters the band at the end of
the drag. With the short box placed in the band (`inband`), the CLI of the head build with
`--export-gcode --fail-on-sequential-collision` reports "Extruder will crash into 1.stl while
printing 2.stl." and exits with 3 (`after/cli.txt`); before, nothing showed this while placing it.

## 2. Tall object dragged, printed first: `compare-tall-3-drag-first.png`

The tall box is printed before the short one and is dragged. Before: the reversed outline around
the short box. After: also the band of the tall box itself, which moves with it: where it would trap
the boxes printed after it.

## 3. Short (15 mm) object: `compare-short-2-drag-second.png`, `compare-short-3-drag-first.png`

The 15 mm box is lower than `extruder_clearance_height`: no band, before and after the same. The
CLI exports both `tall` and `short` (exit 0): the 2nd box at Y 40..60 is outside the band.

## Geometry and agreement with the check

`sequential_clearance_shape()` lists, for a printer without a gantry model, the gantry box of the
check's own printer geometry at the height the check uses (`sequential_generic_gantry_height()`,
shared with the generic model), and the plate. The plater draws it with the code of #765 (zone from
`Sequential::calc_NozzleUnreachableZone()` with the check's preprocessing of the hull, same caching,
one fill per bed, clipped by the plate). Printers with a gantry model are unchanged. The lower
slices of the generic model (nozzle, the 1 mm box) are left to the outline of the clearance radius,
as before.

`tests/fff_print/test_sequential_gantry_zones.cpp` (`[SequentialPrint]`):

- the shape of a printer without a gantry model has exactly the generic box at the clearance height
  (equal to the check's slice), the check's plate, also when the height is 1 mm (both boxes there);
- on a custom printer (no `printer_model`, clearance radius 10 mm, height 20 mm), for tall objects
  of 30 mm and exactly 20 mm: the zone spans the footprint swept by the box; probes in the band left
  and right of the object conflict with it printed first and not printed after; probes above and
  below the band do not; probes along a line across the band conflict exactly when they overlap
  the zone (for probes more than 0.3 mm from its boundary); an object of 15 mm has no zone and
  traps nothing.

`src/slic3r-shared/test/Slic3r/App/Plater/SequentialClearanceTests.cpp` (`[SequentialClearance]`):
on a project whose printer has no gantry model, 10 mm boxes get no zone, a 20 mm box printed
before the moving one gets one, and the fill of the bed is a band across the whole plate, the depth
of the box plus the clearance radius on both sides.

## Test results

| | before (master + new tests) | after (head) |
|---|---|---|
| fff_print `[SequentialPrint]` | 2 of 31 test cases fail (4 assertions) | all pass (8014 assertions) |
| slic3r-shared `[SequentialClearance]` | 1 of 13 test cases fails | all pass (477 assertions) |
| ctest, all suites | | 22 / 22 pass |

Transcripts: `before/` and `after/` (`fff-sequentialprint.txt`, `shared-sequentialclearance.txt`),
`after/ctest.txt`.
