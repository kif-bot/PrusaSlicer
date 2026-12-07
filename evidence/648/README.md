# #648: objects of a 3MF without configuration end up out of the bed

## Reproducer
1. Unit test `A 3MF without configuration around the origin is centred although a part lies on the bed`
   in `src/slic3r-shared/test/Slic3r/Biz/FileOpen/GeometryOnly3mfPlacementTests.cpp`: a housing
   around the bed corner (the CAD origin) with a small part that lies on the bed is opened.
   - `before/placement-tests.txt`: master `3d56913680` with only the test added, 3 checks fail
     (an instance is out of the bed, the assembly is not centred).
   - `after/placement-tests.txt`: with the fix, all 9 placement test cases pass.
2. The desktop application opens the 3MF attached to upstream `prusa3d/PrusaSlicer#15698`
   (`Enclosure Supported.3mf`, a fresh profile, Prusa CORE One & One+ 0.4 HF; the dialogs answered
   with "No" to the multi-part question and "OK").
   - `before/open.png`: master `3d56913680`, "Enclosure" and two "Support" objects are under
     "Out of bed".
   - `after/open.png`: the fix, all five objects are on Bed 1.

## Root cause
`place_geometry_on_bed()` kept the XY layout of the file as soon as one printable instance lay on
the bed. Two small parts of this assembly, which is modelled around its origin, lie on the bed by
chance, so the rest stayed in front of and beside the bed. The fix keeps the layout only when the
printable geometry also starts in the bed (a plate laid out for a wider printer); any other file is
centred, as 2.9.7 did.

## Review rounds
- Round 1: a plate of a wider printer with its origin in the middle reached in front of the bed and
  was centred, moving its object on the bed off it. The fix centres only an assembly that fits.
  `review/r1-before.txt`: the first head, the new test fails (both cubes out of the bed);
  `review/r1-after.txt`: 10 cases pass.
- Round 2: the fit was checked against the bounding box of the bed with a tolerance; on a round bed,
  or for an assembly 0.0008 mm wider than a rectangular bed, centring still moved an object off the
  bed. The fix centres only when every printable instance then lies on the bed, decided with the
  bed contour as bed tracking does. `review/r2-before.txt`: the round 1 head, the round bed and the
  slightly wider plate fail (this run had a wrong Y expectation for the narrower plate, which is
  centred in Y too; the failures with `overhang := -1.0` come from it, corrected before the after
  run); `review/r2-after.txt`: all 13 placement cases pass (master `033a2c37e3`
  with the PR, full ctest 20/20).
- Round 3: the anchor (a printable instance on the bed) was decided with the bed contour before the
  objects were put on the bed, and the centred placement was checked before it too. A rotated
  object below a round bed lost its anchor and was moved off the bed; a tapered object whose wider
  base reaches the bed only once it is raised passed the check and ended colliding. The fix keeps
  the anchor of master (an instance in the bounding box of the bed), tries the centring for real
  (moved and put on the bed) and keeps it only when bed tracking's collision data of every printable
  instance is inside the bed; otherwise the offsets are restored. `review/r3-before.txt`: the round 2
  head fails both new cases; `review/r3-after.txt`: all 15 placement cases pass; slic3r-shared
  suite passes (the rest of ctest passed on the same build before the test-only correction).
