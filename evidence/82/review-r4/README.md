# #82: review round 4 of the PR

Before: d24636da5d (head reviewed in round 4). After: 5625b72439 (new head of `epic/3-cli-multi-bed`,
commits `CLI: Do not keep the reserved output files open` and `CLI: Reserve a symbolic link to a
file that cannot be created as itself`). Base: 415eddc52e (master), for comparison.

## CLI transcript (`run-r4.sh`)
`run-r4.sh <cli-binary> <work-dir>` uses `../make_models.py` and the same two-bed project as the
earlier rounds. All runs are as an ordinary (non-root) user on Linux.

| Finding | Scenario | base | before | after |
|---|---|---|---|---|
| Blocking 1 | `ulimit -n 64`, `--export-obj -o out/` of 100 small models | 100 OBJ files | `Cannot create the output file out/model_60.obj: Too many open files. Nothing was exported.`, exit 1 | 100 OBJ files, exit 0 |
| Blocking 2 (single output) | `out/job.gcode` is a link to `retired/job.gcode`, `out/retired` does not exist; `--output-filename-format stage.gcode -o out/job.gcode` | G-code written, the link replaced | `Cannot create the output file out/job.gcode: No such file or directory`, exit 1 | G-code written, the link replaced, as on base |
| Blocking 2 (two beds) | the same link; format `{if bed_number == 1}job{else}sub/../job{endif}.gcode`, `-o out/` | not applicable (no `bed_number`, base slices one bed) | both beds fail to create their file, exit 1 | collision, nothing written, the link kept, exit 1 |

| base (415eddc52e) | before (d24636da5d) | after (5625b72439) |
|---|---|---|
| ![base](base/cli-transcript.png) | ![before](before/cli-transcript.png) | ![after](after/cli-transcript.png) |

## Tests
- `before/cli-tests.txt`: the new tests built against d24636da5d (test sources only):
  - `Output file reservations reserve more files than can be open at once`: a child process lowers
    its descriptor limit to 8 above the open descriptors and reserves 64 files; the old
    reservations kept one descriptor per created file and failed.
  - `Output file reservations reserve a symbolic link to a file that cannot be created as the
    link`: the link was a failure.
  - `CLI replaces a symbolic link to a file in a removed directory by the G-code`: the single
    export failed before slicing.
  - The two-bed section `A symbolic link to a file in a removed directory and its other name are
    one file` passes on both heads (before: both beds fail, nothing is written); it guards the
    collision now that such a link can be reserved.
- `after/cli-tests.txt`: the new tests pass; the CLI suite passes (53 test cases, 541 assertions).
- `after/ctest-summary.txt`: full ctest on the new head, 16/16 suites passed in the parallel run.

No macOS or Windows run: the Windows code paths (identity by volume serial number and file index,
removal through a handle opened without following reparse points) were checked by reading only.
