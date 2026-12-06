# #82: review round 3 of the PR

Before: d473213c42 (head reviewed in round 3). After: d24636da5d (new head of `epic/3-cli-multi-bed`,
commits `CLI: Remove the reserved output files before writing them` and `CLI: Follow symbolic
links to missing files when reserving outputs`). Base: 415eddc52e (master), for the permissions
scenario only.

## CLI transcript (`run-r3.sh`)
`run-r3.sh <cli-binary> <work-dir>` uses `../make_models.py` and the same two-bed project as
`../review-r2/run-r2.sh`. All runs are as an ordinary (non-root) user on Linux.

| Finding | Scenario | before | after |
|---|---|---|---|
| Blocking 1 | Export A writes `out/job.gcode` and fails while slicing (a cube with no perimeters, solid layers or infill). Export B (emulated in the script) waits for an empty `out/job.gcode` and replaces it with its result through a temporary file and a rename | B finds A's empty file and replaces it with its result; A fails and removes B's result: `out` is empty | No empty file is in place while A slices (the reservations end before slicing), so B never acts; nothing of A remains. The removal of a replaced file is covered by unit tests (below). |
| Blocking 2 | `out/alias.gcode` is a symbolic link to the missing `out/part.gcode`; format `{if bed_number == 1}part{else}alias{endif}.gcode` and the swapped format | link second: collision, nothing written; link first: bed 1 fails, bed 2 written to `part.gcode` | collision in both orders, nothing written, link kept |
| Should-fix 1 | `umask 0222`, `--export-stl`/`--export-obj`/`--export-3mf`/`--export-gcode` into a writable folder | STL, OBJ and 3MF fail (the writers reopen the empty file created by the reservation, which has mode 0444); G-code succeeds | all succeed and write mode-0444 files, as on master (`base/cli-transcript-umask.txt`) |

In the transcript, the SLA archive is not part of the umask scenario: the CLI cannot select an SLA
printer by name in a fresh profile folder. The test case below covers the SLA archive export with
the profiles the test suite resolves.

## Tests
- `before/cli-tests.txt`: the CLI tests of the new head built against d473213c42 (test sources
  only): 5 of 50 test cases fail, 11 assertions:
  - `Output file reservations remove only the empty files they created` (4 sections): another
    writer moves its own empty file onto the created file, moves its result onto it, writes into
    it, or replaces it with a symbolic link. The old cleanup removed each by its path.
  - `Output file reservations find one file under several names`: the link to a missing file
    reserved first, and a chain of relative links reserved first.
  - `Output file reservations leave the symbolic links they follow`.
  - `CLI names the bed outputs by the output filename format`: the link-first format writes
    `part.gcode`.
  - `CLI writers create their output files as without the output check`: STL, OBJ and 3MF exports
    under umask 0222 fail. The G-code and SLA sections pass on both: those exporters move a
    temporary file into place.
- `after/cli-tests.txt`: all 50 test cases pass (517 assertions).
- `after/ctest-summary.txt`: full ctest on the new head. 15/16 suites passed in the parallel run.
  `slic3r-shared-tests` failed on its "Slice N beds" case, which waits at most 5 s for slicing
  under the load of the parallel run; it passed when rerun alone. That suite has no round-3
  changes.

The POSIX window between comparing the created file with the name and unlinking it has no
deterministic reproducer; the PR description explains it.
