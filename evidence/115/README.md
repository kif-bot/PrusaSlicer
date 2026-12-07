# #115: objects on the beds of a second printer group move along Y when reopened (`prusa3d/PrusaSlicer#16220`)

**Not reproducible** on master `afbbc9faa5252ccfe3dad093641f729c72973958`.

## What was tried

1. Unit test `slic3r-shared-tests [ProjectLoadPlacement]` (added by the E11 PR as a guard): projects with
   one, two and three printer groups of CORE One, CORE One L and MK4S, with the real bed models of the
   printers, one or two beds per group and an object in the centre of each bed, are saved and opened again.
   Every object keeps its offset and its bed, and the beds keep their positions. All 10 combinations pass
   on master (`before/round-trip-tests.txt`, the `SAVED` lines list the saved bed and object positions).
2. The steps of the report in the application: a new project with a second printer group (CORE One),
   a cube imported onto the bed of the second group, saved, opened again and saved under a new name.
   Both saved files contain the same object and bed positions (`before/saved-positions.txt`), and the
   reopened project shows the cube on the bed of the second group (`before/reopened.png`).
3. The fixtures of step 1 were opened in the application, saved and opened again: no position changed.

The bed placement code did not change between the alpha the report names and master. The report is on
macOS and mentions printers which are not in the test bundle, so a printer-specific bed model may still
matter; the guard test covers the printers of the bundle.

![saved](before/saved.png)
![reopened](before/reopened.png)
