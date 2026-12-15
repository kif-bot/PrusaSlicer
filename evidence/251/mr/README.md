# #251 (PR #983): build after merging master

This build covers PR #983 after master was merged into its branch.

- PR head before the merge: 4eed2a5296
- master merged: 40fb171eca
- merge commit (new head, not pushed yet): b5deb988d1, parents 4eed2a5296 and 40fb171eca
- The merge was clean: git merged it automatically, with no manual conflict resolution.

## How it was built

`run.sh` ran on the merged tree. It does an incremental build (`cmake --build build -j8`), then `ctest -j4`. After that it runs the PR's tests and `[3mf]`.

## Results

- Build: OK.
- Full ctest (`ctest.txt`): 22/22 passed, with no reruns. Total time 677 s.
- `[MergeObjectVolumes],[MeshBoolean]` in slic3r-biz-cgal-algorithms-tests (`cgal-tests.txt`): 7 cases passed (32 assertions). These cover the round trip and the rounding-fold repair.
- `[MeshExportLogic]` in slic3r-shared-tests (`meshexport-tests.txt`): 7 cases passed (73 assertions).
- `[3mf]`:
  - slic3r-shared-tests (`tag-3mf-shared.txt`): 20 cases passed (419 assertions).
  - libslic3r_tests (`tag-3mf-libslic3r.txt`): 2 cases passed (8 assertions).
