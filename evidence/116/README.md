# #116: objects of a 3MF are placed high above the plate (`prusa3d/PrusaSlicer#15594`)

Fixed by the commit "Fix #15594: 3MF: Place the geometry of a 3MF without configuration on the bed"
(PR: see the issue comment).

## Reproducer

`files/far.3mf` is written by `files/gen3mf.py`: a 3MF without configuration, like a CAD export,
with a 30 x 40 x 35 mm part at x 183..213, y -140..-100, z 262..297 (the report's file has the same
kind of placement; it is not stored here because its licence is unknown).

1. Opened (drag and drop or Open project), on a CORE One:
   - before (master `afbbc9faa5252ccfe3dad093641f729c72973958`, the loading code is the same as at the PR base `f4235160ee1b8e3d60e33b94ef068c5c18aa6166`): the part stays at its file coordinates, out of the bed and 262 mm above
     the plate (`before/open.png`, "Out of bed").
   - after (PR head `53a8ae845938a0ed508b514ab81f9ae8f2599df0`): the part lies on the bed, centred on it (`after/open.png`).
2. Imported (Import, Ctrl+I): before and after, the part lies on the bed (`before/import.png`,
   `after/import.png`).
3. Unit test `slic3r-shared-tests [GeometryOnly3mf]`, "A 3MF without configuration far from the origin
   lands on the bed", run on master `afbbc9faa5` with only the tests added, and on the PR head: before, the opened
   part is at z 262..297 and not on any bed (`before/unit-tests.txt`); after, all pass
   (`after/unit-tests.txt`).

## Root cause

A 3MF without PrusaSlicer configuration is opened as a project with geometry only, and its objects kept
the coordinates of the file. 2.9.7 centred such objects on the bed and put each of them on the bed.

![before open](before/open.png)
![after open](after/open.png)
