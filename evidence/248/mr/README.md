# #248 (PR #978): build after merging master

This build covers PR #978 after master was merged into its branch.

- PR head before the merge: cf107b27a0
- master merged: 40fb171eca
- merge commit (new head, not pushed yet): a6f5ea80d4, parents cf107b27a0 and 40fb171eca
- The merge was clean: git merged it automatically, with no manual conflict resolution. master's #972 change to NSVGUtils.cpp merged without conflict.

## How it was built

`run.sh` ran on the merged tree. It does an incremental build (`cmake --build build -j8`), then `ctest -j4`. After that it runs the NSVGUtils test file, `[SVG]` and `[Emboss]`.

## Results

- Build: OK.
- Full ctest (`ctest.txt`): 22/22 passed, with no reruns. Total time 1298 s.
- NSVGUtils tests (`nsvgutils-tests.txt`, `-# "[#NSVGUtilsTests]"`): 18 cases passed (297 assertions).
- `[SVG]` in slic3r-shared-tests (`tag-svg-shared.txt`): 18 cases passed (297 assertions). These are the same 18 NSVGUtils cases.
- `[Emboss]` in slic3r-shared-tests (`tag-emboss-shared.txt`): 39 cases passed (750 assertions).
- `[Emboss]` in libslic3r_tests (`tag-emboss-libslic3r.txt`): 9 cases passed (49 assertions).
