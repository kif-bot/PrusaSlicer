# #965 round 2: merge-result build of the PR head

This is the build of PR #988 at head `0520bc9448`, with master `40fb171eca` merged in (`5fbc02ac66`). It follows review round 1.

## Build

- **Tree:** the PR head, Release (`results/build_type.txt`). `results/files.sha256` gives the hashes of the PR's six files; they equal the blobs of `0520bc9448`.
- **Build tree:** the one used in `evidence/965`, last built at `b991e7528b`.
- **What was rebuilt:** the job touched the files changed since then (`scripts/r2_touch.txt`: the master merge and the round 2 commits) and built everything. That was 553 compile steps (`results/compiled_units.txt`).
- **Script:** `scripts/job_r2.sh`.

## Results

New test cases, one by one (`results/tests.txt`, `results/tests_summary.txt`): all 6 pass.

- "CLI encodes the G-code by the name of the output": 42 assertions. Round 2 adds an upper-case `--output` (`result.BGCODE` binary, `result.GCODE` ASCII) and two beds with `print.bgcode` (binary) and `print.gcode` (ASCII).
- "CLI writes an ASCII G-code for a printer without binary G-code support": 43 assertions. Round 2 adds `result.GCODE`; ASCII is now checked as G-code text.
- "The output file name follows the binary G-code support of the printer": 30 assertions. Round 2 adds a `.bgcode` extension made by a placeholder expression, and the error-state name with support.
- The remaining three cases are unchanged.

Full suite (`results/ctest.txt`, `results/ctest_rerun.txt`), with `ctest -j4 --timeout 1800` and `SLIC3R_TEST_REQUIRE_OFFSCREEN_GL=1`:

- 21 of 22 suites passed. `slic3r-shared-tests` took 1666 s.
- `slic3r-app-cli-tests` hit the 1800 s timeout on the heavily loaded machine. Rerun alone in the same job with a 5400 s timeout, it passed in 1168 s.

So all 22 suites pass.

## Issue cases

The issue cases on the head (`scripts/repro30.sh` of `evidence/965`) give the same exit codes, file names and encodings as in round 1 for every case (`results/runs_head.jsonl`, `results/compare_round1.txt`).
