# #246 (PR #981): build after merging master

This build covers PR #981 after master was merged into its branch. That master already contains #977, #978 and #983.

- PR head before the merge: 45835b6cbc
- master merged: d6006372b0
- merge commit (new head, not pushed yet): a639844319, with parents 45835b6cbc and d6006372b0

## Manual conflict resolution

Exactly one hunk needed a manual fix: `src/slic3r-biz-algorithms/CMakeLists.txt`, in the source list of `slic3r-biz-algorithms-tests`, after `ConvexHullAboveTests.cpp`.

- This PR added `test/Slic3r/Biz/Algorithms/LengthUnitTests.cpp` there.
- master (#957) added `test/Slic3r/Biz/Algorithms/ClipperUtilsTests.cpp` at the same spot.
- Resolution: keep both lines, LengthUnitTests.cpp first, then ClipperUtilsTests.cpp.
- Nothing else changed in that file.

Git merged everything else automatically. That includes `FileLoadingLogic.cpp`, which #977 also changes, the slic3r-shared CMakeLists, and `resources/localization/list.txt`.

## How it was built

`run.sh` ran on the merged tree. It does an incremental build (`cmake --build build -j8`) and then `ctest -j4`. After that it runs each tag on every test binary that has it, plus the UnitsChoice test file.

## Results

- Build: OK.
- Full ctest (`ctest.txt`): 22/22 passed, with no reruns. Total time 1057 s.
- `[LengthUnit]`:
  - slic3r-biz-algorithms-tests: 4 cases passed, 21 assertions.
  - slic3r-shared-tests: 6 cases passed, 60 assertions.
- `[FileOpen]`, slic3r-shared-tests: 64 cases passed, 805 assertions.
- `[3mf]`:
  - slic3r-shared-tests: 27 cases passed, 1025 assertions.
  - libslic3r_tests: 2 cases passed, 8 assertions.
- `[Painting]`, slic3r-shared-tests: 10 cases passed, 731 assertions.
- UnitsChoice test file (`-# "[#UnitsChoiceTests]"`), which holds the units-dialog choice tests: 6 cases passed, 60 assertions.
  - UnitsDialog itself is a wx dialog with no unit tests of its own.
  - Its choices are driven through this test file.
- Both test files in the resolved CMake hunk are built and run (`algorithms-both-files.txt`):
  - Command: `-# "[#ClipperUtilsTests],[#LengthUnitTests]"` on slic3r-biz-algorithms-tests.
  - Result: 6 cases passed (4 LengthUnit and 2 ClipperUtils), 26 assertions.
