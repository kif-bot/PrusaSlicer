# #245 (PR #977): build after merging master

This build covers PR #977 after master was merged into its branch.

- PR head before the merge: d6805cb8f8
- master merged: 40fb171eca
- merge commit (new head, not pushed yet): f6b21c2cd6, parents d6805cb8f8 and 40fb171eca, tree 355accad9e
- The merge was clean: git merged it automatically, with no manual conflict resolution. FileLoadingLogic.cpp, which master's #951 also changed, merged without conflict.

## How it was built

`run.sh` ran on the merged tree. It does an incremental build (`cmake --build build -j8`), then `ctest -j4`. After that it runs the tags `[3mf]`, `[Painting]` and `[FileOpen]` on every test binary that has them.

## Results

- Build: OK.
- Full ctest (`ctest.txt`): 21/22.
  - slic3r-shared-tests had 1 failed case out of 1635: "Discovery stops a script at its limits and the scan goes on". The memory-bomb plugin hit the 0.5 s time limit before the 16 MiB memory limit.
  - That is known flake #827 (plugin discovery memory bomb hits the time limit under load).
- Rerun of the failed test (`ctest-rerun.txt`, `ctest --rerun-failed`): slic3r-shared-tests passed, 1/1.
- So the result is 22/22, with #827 rerun once.
- Tags (`tag-*.txt`):
  - `[3mf]`: slic3r-shared-tests passed 27 cases (1025 assertions); libslic3r_tests passed 2 cases (8 assertions).
  - `[Painting]`: slic3r-shared-tests passed 10 cases (731 assertions).
  - `[FileOpen]`: slic3r-shared-tests passed 58 cases (745 assertions).
  - `[Emboss]` (added after master's #972 changed PrusaFile.cpp and 3MFTests.cpp; `emboss.sh`, a separate job that rebuilt the same merged head incrementally): slic3r-shared-tests passed 21 cases (453 assertions); libslic3r_tests passed 9 cases (49 assertions).
  - slic3r-shared-wx-tests skip these tags without a display, so their logs are not included.
- The tag logs come from the rerun job, on the same build tree.

## Earlier attempts on the same build tree

- The first attempt built fine. The out-of-memory killer then stopped it during ctest, because the machine was under memory pressure from other jobs.
- A second attempt exited before it ran anything.
- Neither attempt produced results, and neither one is used here.
