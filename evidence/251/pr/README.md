# #251 PR: test runs for `epic/27-251-csg-repair`

All runs use the same Linux build container and a release build. Generated models only. The upstream project file is not used because it has no licence. Each run builds the test targets and runs the cgal tests `[MergeObjectVolumes],[MeshBoolean]` and the shared tests `[MeshExportLogic]`. The green run also builds everything and runs the full `ctest -j4`.

| run | tree | cgal tests | shared tests | ctest |
|---|---|---|---|---|
| `red/` | master `3eb457e631` plus the PR's test files, without `RoundingFoldRepairTests.cpp` (it needs the new API) | chain A **fails**: `merged.has_value()` false | **fails**: files 3, 4, 5 self-intersect; exports 4, 5, 6 fall back (warning, volume stays 5341.6 mm³, all holes lost); the warning test gets the generic text | – |
| `c1/` | first commit `084f0f69f6` plus the PR's `MeshExportLogicTests.cpp` | pass (28 assertions, 6 test cases) | **fails**: files 3 and 5 self-intersect, but every merge succeeds with no warning; the warning test gets the generic text | – |
| `green/` | head `4132f36280` | pass (28 assertions, 6 test cases) | pass (42 assertions, 2 test cases) | 22/22 passed |

## Threshold sweep
`thresholds/sweep.txt` comes from a debug build of an earlier head of this branch. That build logged every call of the repair with each threshold, on the files of the export-rounds test. Each block shows:
- the input: faces, closed, self-intersecting pairs, and the first pairs with their area and position;
- the mesh after `remove_almost_degenerate_faces`, in double and after the conversion to float;
- the guard verdict.

The instrumentation is not part of the branch.

| export file (distance from origin, pairs) | 0.001 mm | 0.01 mm | 0.02 mm | 0.05 mm |
|---|---|---|---|---|
| file 3 (~320 mm, 22 pairs) | rejected (1 pair left) | accepted, 6612 → 3144 faces, volume unchanged | accepted, 2972 faces, volume unchanged | accepted, 2118 faces, +0.026 mm³ |
| file 4 (~400 mm, 14 pairs) | accepted, 7012 → 6878 faces, volume unchanged | accepted, 4746 faces, volume unchanged | accepted, 4416 faces, +0.0001 mm³ | accepted, 2722 faces, +0.046 mm³ |
| file 5 (~520 mm, 13 pairs) | rejected (1 pair left) | rejected (1 pair left) | accepted, 8014 → 5812 faces, +0.0004 mm³ | accepted, 3238 faces, +0.065 mm³ |
| file 5 after import (3 pairs) | rejected | rejected | accepted, +0.0003 mm³ | accepted, +0.066 mm³ |

The files drift further from the origin in every round (fork issue #982), so later rounds have larger float steps. The branch uses 0.01 mm. It retries once with 0.02 mm, only when the guard rejects the 0.01 mm result.
