# #82: CLI with several occupied beds

Fixed by the PR of branch `epic/3-cli-multi-bed` (base `master` 415eddc52e). Owner decision: see #82.

## Reproducer
- `run.sh` runs seven CLI scenarios with self-made box models (`make_models.py`) on a Prusa MK4
  (250x210 mm bed) and lists the exported files with the number of objects (`M486 A` lines) in each
  G-code. Profiles: `--printer-profile "Prusa MK4 0.4" --print-profile "0.20mm SPEED @MK4 0.4"
  --material-profile "Prusament PLA @MK4 0.4"`, shown as `<MK4 profiles>`.
- `cli-tests.txt`: the new reproducer tests of `src/slic3r-app-cli/test/Slic3r/App/CLI/CLIMultiBedTests.cpp`.
  Before: the four reproducers (built into the base commit) fail. After: all multi-bed tests pass
  (11 test cases, 80 assertions) and the `[ResultExport]` tests of `slic3r-shared-tests` pass.

## Before (base 415eddc52e): `before/`
1. `--merge` of four plates: one G-code with 2 of the 4 plates, exit code 0.
2. Multi-bed 3MF: one G-code with the first bed only, exit code 0.
3. `--bed` does not exist.
4. `{bed_number}` is not a known placeholder (the name falls back to the project name).
5. `--dont-arrange` with a cube outside of the bed: G-code with 1 of 2 cubes, exit code 0.
6. `--arrange-rotations` does not exist.
7. Two inputs into one `--output` file: the second overwrites the first, exit code 0.

## After (PR head): `after/`
1. `merge_bed1.gcode` and `merge_bed2.gcode`, 2 plates each.
2. One G-code per bed, `_bed1`/`_bed2` appended to the name made from the output filename format.
3. `--bed 2` writes exactly the requested file; a bed that does not exist is an error.
4. `plate1.gcode`, `plate2.gcode` (no suffix when the format uses `{bed_number}`).
5. Error naming the object outside of the bed, nothing written, exit code 1.
   (Transcript updated for review round 1: the message now says "not on any bed"; in scenario 6 the
   bar partially outside of the bed fails that bed.)
6. Without the flag the bar does not fit (as before); with `--arrange-rotations` it is rotated onto the bed.
7. Error before slicing, nothing written, exit code 1.

The full ctest suite passes on the PR head (16/16).

Review round 1 of the PR: `review-r1/`. Review round 2: `review-r2/`.
