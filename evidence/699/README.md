# #699 Higher gantry zones while dragging (sequential printing): evidence

Epic #7, follow-up of #98 (S5, PR #651) and #96 (owner decision Q2 A).

- After: branch `epic/7-699-gantry-zones`, head fb1c64a357, on master e6c120dae6.
- Before: master e6c120dae6.

## Setup

A CORE One project ("Prusa CORE One & One+ 0.4 HF", "0.20mm BALANCED @COREONE 0.4HF",
Prusament PLA) with `complete_objects` and two boxes in this model order, made by the CLI
without arranging (`tools/make_project.sh`), so the first box is printed first ("Seq.#: 1"):

| project | 1st box (X 95..125, Y 120..150 mm) | 2nd box (X 160..180, Y 40..60 mm) |
|---|---|---|
| `tall`  | 30 x 30 x 150 mm | 20 x 20 x 10 mm |
| `short` | 30 x 30 x 15 mm  | 20 x 20 x 10 mm |

The CORE One gantry model (`resources/data/printer_gantries/geometries.json`) has, above the
nozzle slice (height 0), convex extruder slices at 2 and 23 mm and gantry/ceiling boxes at 33,
120 and 170 mm. The 150 mm box is taller than all of them except 170 mm; the 15 mm box is taller
than the 2 mm slice only.

`tools/shots.py` drives the app through its test server on Xvfb (software OpenGL, 1600x1000),
top view, and takes each drag shot with the mouse button still down in the middle of the drag;
`tools/run.sh shots.py <out dir> <tall|short>` runs it from the root of a build workdir inside
the build environment (`tools/drv.py` is the helper of `evidence/98/tools`). The same script and
projects are used for both builds. The `compare-*.png` files crop the bed: before (left), after
(right). The full screenshots are in `before/` and `after/`.

## 1. Tall object, the short one is dragged: `compare-tall-2-drag-second.png`

The short box is printed after the tall one. Before: only the nozzle-level outline (white) around
the tall box. After: also the pale zones of the slices of 2, 23, 33 and 120 mm around it, the
zones where the short box may not be because that part of the extruder or gantry would pass over
the tall box while the short box is printed. Measured on the screenshot (about 2.29 px per mm):

- the 33 mm gantry box (Y -49..-19 around the nozzle): a band across the whole bed from Y 71 to
  131 mm, i.e. from 49 mm in front of the tall box to 19 mm in front of its back;
- the 120 mm box (Y -300..10): everything in front of Y 160 mm (10 mm behind the tall box), about
  three quarters of this bed for this placement: the short box at Y 40..60 is inside it. The CLI
  of the head build with `--export-gcode --fail-on-sequential-collision` on this project reports
  "Extruder will crash into 1.stl while printing 2.stl." and exits with 3; nothing showed this
  while placing the boxes before;
- the 23 mm slice: up to Y 171 mm (21 mm behind the box) and 98 mm in front of it;
- the 2 mm slice: 69 mm in front of the box, 40 mm left and 27 mm right of it.

The zones are clipped by the bed; places covered by several slices are less pale.

## 2. Tall object dragged, printed first: `compare-tall-3-drag-first.png`

The tall box is printed before the short one. Before: the reversed nozzle-level outline around
the short box. After: also the zones of the tall box itself, which move with it: where it would
trap the boxes printed after it (here the short box is in its 120 mm zone).

## 3. Short (15 mm) object: `compare-short-2-drag-second.png`, `compare-short-3-drag-first.png`

The 15 mm box is taller than the 2 mm extruder slice only, so the only addition is the zone of
that slice (69 mm in front of the box instead of the 37 mm of the nozzle slice); no gantry band.
The short box is outside that zone, and the same CLI run on this project exports the G-code
(exit 0). An object lower than every slice (on the CORE One, up to 2 mm) gets nothing extra
(unit tests).

## Geometry and agreement with the check

The zones come from the collision check's own preprocessing
(`Sequential::calc_NozzleUnreachableZone()` per slice: the hull of the part of the object above
the slice, decimated as the check decimates it, swept by the slice, by bounding boxes for a box
slice). `tests/fff_print/test_sequential_gantry_zones.cpp` compares them with
`check_sequential_conflict()` on the CORE One (tall objects of 1.5, 10, 26, 50, 150 and 200 mm)
and on the MK4S (3, 6, 9, 11.5, 20 and 40 mm), with a 5 mm square of 1 mm as the probe:

- a zone exactly for the slices the object is taller than;
- for every slice whose zone adds a place of its own (every slice of both printers, at some
  height; always the highest one the object is taller than): a probe there conflicts with the
  tall object printed first, does not when the object is 0.5 mm lower than that slice, and does
  not when the tall object is printed after the probe;
- along 12 rays from the object: the probe conflicts exactly when it overlaps the union of the
  nozzle outline and the zones, for every probe more than 0.3 mm from their boundary;
- a short object printed first has no zones and does not trap a tall one printed after it in a
  place of the 120 mm zone where the reverse order conflicts.

## Tests

On the head build fb1c64a357 (Release, a fresh build directory):

- `fff_print_tests "[SequentialPrint]"`: all tests passed, 7632 assertions in 22 test cases
  (`fff-sequentialprint.txt`); the 6 new cases one by one in `fff-gantry-zones.txt`.
- `slic3r-shared-tests "[SequentialClearance]"`: all tests passed, 351 assertions in 8 test
  cases (`shared-sequentialclearance.txt`).
- Full `ctest -j4`: 22 of 22 passed (`ctest.txt`).

The new tests use functions added by this branch, so they do not build on master; the GUI
screenshots above are the before/after comparison.
