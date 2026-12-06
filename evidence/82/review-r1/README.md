# #82: review round 1 of the PR

Before: e500abdb23 (head reviewed in round 1). After: 27bb54a76a (new head of `epic/3-cli-multi-bed`).

## CLI transcript (`run-r1.sh`)
`run-r1.sh <cli-binary> <work-dir>` uses `make_models.py` of the parent directory and the same MK4
profiles as `../run.sh`. It saves the four 200x90 mm plates as a two-bed project and runs:

| Scenario | before | after |
|---|---|---|
| 1. `--bed 2 project.3mf`, `--bed=1,2 project.3mf` | `--bed` takes `project.3mf` as a bed number, exit 105 | the beds are exported |
| 2a. `-o first.gcode` (bare file name) | "Path does not exists", exit 1 | `first.gcode` written |
| 2b. format `job.bgcode`, `-o out/job` | ASCII G-code | binary G-code, as configured |
| 3a. format `part{bed_number - bed_number}.gcode` | bed 1 written, bed 2 fails | error before slicing, nothing written |
| 3b. bed 1 to `real/part.gcode`, bed 2 to `alias/part.gcode`, `alias` a symbolic link to `real` | both "exported", bed 2 overwrote bed 1, exit 0 | error, nothing written |

## Tests
- `launcher-tests.txt`: new `slic3r-app-launcher-tests` (`--bed` with a following input file, real argv).
  Before: 3 of 5 assertions fail. After: all pass.
- `cli-tests.txt`: `slic3r-app-cli-tests` with the tests of the new head. Before: 8 of 38 test cases fail
  (every new or changed one; only the sections that e500abdb23 already handled pass, e.g. refusing
  a project with objects on the beds of two printers), plus the model export test added last. After: all 39 test cases pass.
  Placement, printer groups and `--center` with leading empty beds are covered by these tests only
  (they need hand-made 3MF projects).

The full ctest suite passes on the new head (16/16).
