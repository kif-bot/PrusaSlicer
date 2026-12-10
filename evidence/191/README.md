# #191 (part b): CLI reports conflicts of G-code paths

The model is the project attached to the upstream issue `prusa3d/PrusaSlicer#10486` (two objects,
Case.stl and lid_art.stl, organic support). The organic support of lid_art.stl is printed inside
Case.stl. Making the support avoid other objects is part (a) of #191 and is not in this change.

## Slicing the project from the command line

| File | Build | Conflict reported |
|---|---|---|
| `cli-2.9.7.txt` | PrusaSlicer 2.9.7 | yes: `gcode path conflicts found between Case.stl and lid_art.stl` |
| `cli-master.txt` | 3.0 master | no |
| `cli-fix.txt` | 3.0 master + this change | yes: `Warning: Conflicts in G-code paths have been detected at print height 0.20 mm. Please reposition the conflicting objects (Case.stl <-> lid_art.stl) further apart.` |

The 3.0 slicing already finds the conflict (`ConflictChecker`, warning code `GCodeConflict`) and the
desktop app shows it as a slicing warning with the same text. The command line printed only
sequential collisions. The count of the `Not precalculated` lines differs between runs of the same
build (issue #713), not because of this change.

The timestamps, the D-Bus and bed model messages and the output paths are removed from the logs.

## Tests

`slic3r-app-cli-tests "[sequential]"`:

- `test-master.txt`: the new tests with the master `ProcessActions.cpp`. The test of the
  conflict fails, no warning is printed.
- `test-fix.txt`: with this change, all 17 test cases pass.
