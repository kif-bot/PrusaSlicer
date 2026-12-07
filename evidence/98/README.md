# #98 Sequential print order and extruder clearance in the plater: evidence

Epic #7, slice S5 (#98 and the UI part of #99). Branch `epic/7-s5-gui-parity`
head 271559ef43, on master 3d56913680. Before: master 3d56913680.

## Setup

A CORE One project ("Prusa CORE One & One+ 0.4 HF", "0.20mm BALANCED
@COREONE 0.4HF", Prusament PLA) with `complete_objects` and three boxes, made
by the CLI and arranged by its sequential arrange (`tools/make_project.sh`):
A 40x30x15 mm, B 25x25x40 mm, C 30x20x10 mm, merged in the order A, C, B (the
object list shows this order). The same project file is opened by both builds.
`tools/shots.py` drives the app through its test server on Xvfb (software
OpenGL, 1600x1000): top view, then the steps below. `tools/drv.py` is the helper
of `evidence/522/reproducer` with a configurable display and test server port
(`resize_main()` is not used). `tools/run.sh shots.py <out dir> [project]` runs
it from the root of a build workdir inside the build environment.

The screenshots are cropped to the bed or to the dialog. `compare-*.png` puts
the before (left) and after (right) crops side by side.

## 1. Print order numbers: `compare-1-numbers.png`

Before: no numbers. After: "Seq.#: N" on each object, in the G-code order (the
model order A, C, B): A 1, C 2, B 3.

## 2. Clearance outline while C (printed 2nd) is dragged: `compare-2-drag-middle-object.png`

The shot is taken with the mouse button still down, in the middle of the drag.
Before: nothing is drawn. After: the outline of the CORE One nozzle slice
(X -33..27, Y -37..19 mm around the nozzle) around the other two objects:

- around A, printed before C: the hull swept by the slice. Measured on the
  screenshot (about 2.28 px per mm), it reaches 33 mm left, 27 mm right, 37 mm
  in front of and 19 mm behind A.
- around B, printed after C: the hull swept by the slice turned by 180 degrees,
  27 mm left, 33 mm right, 19 mm in front of and 37 mm behind B.

The collision check of sequential printing finds a conflict exactly when C
enters one of them (the unit tests below check both directions against
`check_sequential_conflict()`).

## 3. Clearance outline while B (printed last) is dragged: `compare-4-drag-last-object.png`

After: A and C are both printed before B, so both get the zone of the
(unturned) nozzle slice.

## 4. Arrange dialog: `compare-5-arrange-dialog.png`

After: in sequential mode, the dialog says (string of 2.9.7) "Sequential
printing is active. Arrange algorithm will use geometry of the printer to
optimize objects placement and avoid collisions with the gantry." Before: no
note.

## Tests

On the head build (Release, `prusaslicer3-u26`):

- `fff_print_tests "[SequentialPrint]"`: all tests passed, 373 assertions in
  12 test cases (the new `test_sequential_clearance.cpp` and the existing
  sequential print tests).
- `slic3r-shared-tests "[SequentialClearance]"`: all tests passed, 172
  assertions in 4 test cases.
- Full `ctest -j12`: see `ctest.txt`.
