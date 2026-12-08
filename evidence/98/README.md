# #98 Sequential print order and extruder clearance in the plater: evidence

Epic #7, slice S5 (#98 and the UI part of #99), PR #651.

- Current: branch `epic/7-s5-gui-parity` head 23cdfc2048 (review round 5
  fixes), on master 9aad4e85e6. The `after/` and `compare-*.png` files were
  made on 9198264100 (round 1, on master eecc40906c). Rounds 2 to 5 change
  the decimation of the solver only where it used to never end, to leave the
  coordinate range or to grow more than 10 % beyond the object (not the boxes
  of the screenshots), and the master commits in between do not touch the
  plater scene, so the screenshots are unchanged.
- Before: master 3d56913680 (`before/`). The master commits since then do not
  touch the plater scene, the arrange dialog or sequential printing.
- Round 0 (head 271559ef43) had the same screenshots except for the details
  listed under "Round 1" below.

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

The screenshots are cropped to the bed, the dialog or the bed with the tabs.
`compare-*.png` puts the before (left) and after (right) crops side by side.

## 1. Print order numbers: `compare-1-numbers.png`

Before: no numbers. After: "Seq.#: N" on each object, in the planned print
order (the model order A, C, B): A 1, C 2, B 3.

## 2. Clearance outline while C (printed 2nd) is dragged: `compare-2-drag-middle-object.png`

The shot is taken with the mouse button still down, in the middle of the drag.
Before: nothing is drawn. After: the nozzle-level zone of the CORE One (slice
X -33..27, Y -37..19 mm around the nozzle) around the other two objects:

- around A, printed before C: the zone of the slice. Measured on the screenshot
  (about 2.28 px per mm), it reaches 33 mm left, 27 mm right, 37 mm in front of
  and 19 mm behind A.
- around B, printed after C: the zone of the slice turned by 180 degrees, 27 mm
  left, 33 mm right, 19 mm in front of and 37 mm behind B.

The zone is built by the collision check's own preprocessing
(`Sequential::calc_NozzleUnreachableZone()`): the check decimates the hull of
each object, which grows it (in 0.5 % steps, usually one step) until it
contains the hull, or falls back to a polygon known to contain it, and
replaces a hull decimated to three vertices by its bounding rectangle, and it
works in steps of 0.1 mm. For these boxes this is not visible at screen
scale.

What the outline is, and what the tests found: the forward and the reversed
outlines are nozzle-level guides, not a general promise. For the tested
cases, a triangle and an asymmetric pentagon as the stationary object and a
5 mm square as the moved one, probed along 16 rays in both print orders, the
check reports a nozzle-level conflict when the square overlaps the outline
and none when it does not, for every probe outside a band of 0.3 mm around
the outline. Within that band they need not agree to the bit: the check
works in solver steps of 0.1 mm (truncated integers), and it does not turn
the nozzle slice for the reversed outline but reflects the test. The check
sees the moved object as it decimates it: usually its hull grown by a 0.5 %
step, but grown further, or replaced by a polygon that contains it, when one
step does not contain the hull, and a triangle as its bounding rectangle.
The higher slices of the gantry, which apply to taller objects, are not
drawn.

## 3. Clearance outline while B (printed last) is dragged: `compare-4-drag-last-object.png`

After: A and C are both printed before B, so both get the zone of the
(unturned) nozzle slice.

## 4. Arrange dialog: `compare-5-arrange-dialog.png`

After: in sequential mode, the dialog says (string of 2.9.7) "Sequential
printing is active. Arrange algorithm will use geometry of the printer to
optimize objects placement and avoid collisions with the gantry." The help
lists A and D only: the two "Arrange selection" lines (Shift+A, Shift+D) are
left out, as both arrange the whole active printer in sequential mode. Before:
no note, and the four help lines.

## 5. New project in the middle of a drag: `switch-project-during-drag.png`

Head only (left to right): C dragged with the mouse button down, outlines
shown; Ctrl+N opens a new project during the drag; back on the first tab,
no outline is left in its scene.

## Round 1

Changes after the first review, shown by the current files:

- The outline is the check's zone (decimated hull), not the Minkowski sum of
  the raw hull (`fff_print_tests` probes it against the check, see below).
- An unprintable instance dragged alone shows no outline, and only the
  printable moved instances decide the before/after direction (unit tests).
- The arrange dialog help leaves out the Shift lines in sequential mode.
- The outlines and clearance shapes are cleared on a project switch, on a
  printer value or preset change and when a move ends after a switch; the
  outlines of deleted instances are dropped on deletion; the numbers are
  cached per project.

## Round 2

- The decimation of the solver (shared by the check, the arrange and the
  outline) always ends now. It used to grow the decimated hull about the
  center of its bounding box until it contained the original hull, without a
  bound; for a hull with a vertex just off a kept diagonal edge through that
  center, such as 0,0 60,0 100,25 100,100 50,50.1 (mm), it never did, and the
  check and the arrange hung (before this PR as well), and so did a drag next
  to such an object. The growth is bounded, with the convex hull of the
  original as the fallback (tests below).
- The outlines are described as nozzle-level guides, verified outside a band
  of 0.3 mm (section 2), instead of agreeing exactly.

## Round 3

- The growth of the decimation scaled 32-bit coordinates in place, so for the
  hull above it overflowed (at step 750) before the step bound of round 2
  took effect, and the truncation-safe growth of the arrange did the same for
  that hull without its vertex at 50,50.1. A guard now computes each step in
  64-bit and double first and stops the growth before any coordinate passes
  half the range of the coordinate type less 1 mm (about 1072.7 mm); the loop
  then takes its fallback (the convex hull, or the bounding rectangle grown by
  0.2 mm). Steps within the bound give the same polygons as before.
- Section 2 gives the agreement of the outline and the check as the result
  for the tested cases, and allows for further growth or a fallback of the
  decimated hull.

## Round 4

- A hull whose growth never ends still grew up to the coordinate bound of
  round 3 before its fallback. The round 4 review reported that, for a plate
  of 240 mm on the CORE One L, a zone built from such a near-limit polygon with
  the nozzle slice would leave the range of the 32-bit Clipper. On the round 3
  path the unsuccessful growth is replaced by the convex hull of the input
  before the zone is built, so the fixture of that plate shows the bounded
  outline and the end of the check and the arrange (see Round 5), not a
  near-limit polygon reaching Clipper. The growth
  now also stops when it would go more than 10 % of the larger side of the
  object (at least 10 mm) beyond its bounding box, and takes the same
  fallback. Over 4000 random convex hulls of 1 to 300 mm the growth went a
  median of 0.5 % of the size beyond it, 90 % within 2.3 % and 99 % within
  22 %; 119 of 7778 decimations (1.5 %, thin parts and kept edges near the
  center, which grew up to 140 % of their size) now take the fallback, the
  others give the same polygon as before.
- The check rejects a polygon whose coordinates plus those of an extruder
  slice would leave the range of Clipper; for a plate-sized object on the
  bundled printers the zones stay within about 800 mm of the instance, against
  about 1073 mm. Round 5 corrects what the plater then draws.

## Round 5

- One ceiling, `Sequential::SEQ_CLIPPER_MAX_COORDINATE` = 65536 × 16383
  units (the range test of the bundled Clipper in its 32-bit mode), is used by
  both the range check of the solver's zones and the plater's fallback; round
  4 used half the 32-bit range, slightly above it.
- When the check rejects an object as too large, the plater draws the raw
  zone (the Minkowski sum of the raw hull and the nozzle slice) instead. It
  omits the outline only when the raw hull plus the nozzle slice also fails
  that guard. If only the preprocessed hull is rejected, the plater still
  draws the raw zone.
- A new `[SequentialPrint]` case takes a 10 mm square that fits the CORE One
  bed but lies about 1045 mm from its instance origin: the check throws
  `ObjectTooLargeException` (which `Print` reports as a warning, not a crash),
  the arrange ends with `ObjectTooLarge`, and the plater has no outline for it.
- The plate of 240 mm on the CORE One L shows that the outline is bounded and
  contains the plate, and that the check and the arrange of it end. It does
  not show a polygon near the limit reaching Clipper: the growth stops at the
  relative bound long before that.

## Tests

On the head build 23cdfc2048 (Release, `prusaslicer3-u26`, a fresh build
directory on master 9aad4e85e6):

- `libseqarrange_tests "exclude:[NotWorking]" "exclude:[Slow]"`: all tests
  passed, 19973 assertions in 28 test cases. Besides the cases of rounds 2 and
  3 (the hull of round 2 decimated without and with extra safety, the
  coordinate guard, and that hull without its vertex at 50,50.1 ending with
  extra safety in the grown bounding rectangle), they include the guard
  relative to the original polygon (10 mm and 10 %), the growth of the kept
  vertices of the hull above stopping after 36 steps within that bound
  (against about 475 with only the coordinate bound), the decimation of the
  hull staying within it, a polygon beyond the coordinate bound taken as its
  convex hull, the range check of the zones, and the comparison of 4000 random
  convex hulls with the growth without bounds, and the range check at the
  ceiling of Clipper (passing at it, failing one unit above).
- In a separate build (round 4, on head 02c55eb601) with `-fsanitize=undefined,float-cast-overflow
  -fno-sanitize-recover=float-cast-overflow,signed-integer-overflow`: the
  `[Sequential Arrangement Preprocessing]` cases of `libseqarrange_tests`, all
  6 passed (19025 assertions); and each `[SequentialPrint]` case of
  `fff_print_tests` on its own: 13 of 15 passed with no float-cast or signed
  overflow, including the hulls of rounds 2 and 4 and the probes. The other
  two slice a whole print and stop at a signed overflow in the slicer's
  `PrintObject::bridge_over_infill()` (an integer `AlignedBox` distance in its
  AABB tree), outside this change. The only other reports are recoverable
  loads of uninitialized `JoinType`/`EndType` fields in the `PolyNode` copy
  constructor of the bundled Clipper.
- `fff_print_tests "[SequentialPrint]"`: all tests passed, 3221 assertions in
  16 test cases. They include the object far from its origin of round 5, and the plate of 240 mm on the CORE One L above,
  whose outlines contain it and stay within 60 mm of it and whose check and
  arrange end, and the hull of round 2: its forward and reversed outlines
  contain it, the check of it with a small square at its dropped vertex ends
  in a conflict, and the sequential arrange of the two ends. They include the
  triangular plate of the review (printed first at 100, 100 with legs of 60
  mm, a 5 mm square printed after it at X and Y 160..165: in conflict and
  inside the outline), and probes along 16 rays from a triangle and from an
  asymmetric pentagon, for later and for earlier objects: a 5 mm square
  conflicts when it overlaps the outline and does not when it does not, for
  every probe more than 0.3 mm from the boundary, with probes on both sides of
  the boundary on every ray, at most 1.6 mm apart.
- `slic3r-shared-tests "[SequentialClearance]"`: all tests passed, 239
  assertions in 5 test cases.
- Full `ctest -j16`: 22 of 22 passed, see `ctest.txt`.
