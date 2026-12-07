# #117: a multi-part 3MF does not load as one object with multiple parts (`prusa3d/PrusaSlicer#15729`)

Fixed by the commit "Fix #15729: 3MF: Ask whether stacked objects of a 3MF are one multi-part object"
(PR: see the issue comment).

## Reproducer

`stacked.3mf` (written by `../116/files/gen3mf.py`) has three stacked boxes without configuration,
as a CAD export of one assembly. The report's file is not stored here because its licence is unknown.

1. Opened (drag and drop or Open project):
   - before (master `afbbc9faa5252ccfe3dad093641f729c72973958`, the loading code is the same as at the PR base `f4235160ee1b8e3d60e33b94ef068c5c18aa6166`): no question; three objects at their file coordinates, out of the bed
     (`before/open.png`).
   - after (PR head `457a05d19ac29faafc6a046b50866a5dbf59867f`): "Multi-part object detected" is asked as in 2.9.7; with Yes, one
     object with three parts lies on the bed, the parts keep their places (`after/open.png`).
2. Imported (Import, Ctrl+I):
   - before: no question; three objects arranged apart, two of them float at 25 and 50 mm
     (`before/import.png`).
   - after: the same question, with "Apply to all objects being loaded."; with Yes, one object with three
     parts (`after/import.png`).
3. Unit test `slic3r-shared-tests [GeometryOnly3mf]`, "Stacked objects of a 3MF without configuration may
   load as one multi-part object", for both paths and both answers: before, the question is never asked
   and the separate objects float (`before/unit-tests.txt`); after, all pass (`after/unit-tests.txt`).
   With No, each object lies on the bed; imported, they are then arranged.

## Review guards

The PR head also adds tests for cases found in review, all passing in `after/unit-tests.txt`: a 3MF added as
a part of an object, a body which is not built, a saved project imported as geometry, a reference body far from
the part, a plate laid out for a wider printer, and a sinking object. The command line keeps the place of such a
file (`slic3r-app-cli-tests`, "CLI keeps the place of the objects of a 3MF without configuration when told so").

## Root cause

2.9.7 asked this question for a 3MF without configuration whose objects have one volume each and touch
each other; 3.0 never asked.

![before import](before/import.png)
![after import](after/import.png)
