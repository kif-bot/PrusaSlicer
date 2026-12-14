# #222 combined merge-result build with #914, on master edacd1929c

The merge order that is planned, on the master of the build: #925 (#914) first, then #913
(#222). It replaces `../mr2/`: master edacd1929c changed `src/slic3r-shared/CMakeLists.txt`
(#890 adds test sources and links `${CMAKE_DL_LIBS}` into `slic3r-shared-tests`), as #913 does.

Stack:
- master edacd1929c;
- `git merge --no-ff a9d6c17da1`: #925 (#914), its head;
- `git merge --no-ff 2321b47649`: #913 (#222), its head.

Built: 3ff78fb6f1 (tree 24540a403a), both merges without conflicts. Not pushed; it only stands
for the merge result. The PR heads are unchanged.

One Release build tree, built incrementally after the build of `../mr2/` (c419df6297); every file
that differs from it or from 2321b47649, and `src/slic3r-shared/CMakeLists.txt`, was touched, and
CMake ran again.

#913 (#222):
- `test-delete-user-preset.log`: `[DeleteUserPreset]`, 13/13 test cases, 267 assertions.
- `test-delete-keeps-edits.log`: `[DeleteKeepsEdits]`, 2/2 test cases, 41 assertions.
- `test-save-over.log`: `[SaveOverKeepsProjectCopy]`, 16 assertions.
- `test-217-favorites.log`: the favorite material tests of #898 (#217), 4/4, 38 assertions.
- `test-favorite-printer-config.log`: `[FavoritePrinterConfig]` (#227), 10/10, 144 assertions.
- `test-app-settings-advanced.log`: `AppSettingsAdvanced*`, 14/14, 88 assertions.

#925 (#914):
- `test-unsaved-changes-transfer.log`: `[UnsavedChangesTransfer]`, 2/2, 18 assertions.

Both:
- `test-preset-interactor-tag.log`: `[PresetInteractor]`, 34/34, 4738 assertions.

Tests that came with master edacd1929c:
- `test-http-curl.log`: `[HttpCurl]` (#890, with the stop tests), 15/15, 145 assertions.
- `test-arachne.log`: `test_arachne.cpp` (#933), 29/29, 87 assertions.
- `test-multi.log`: `test_multi.cpp`, 16/16, 1874 assertions.

- `ctest-summary.log`: full ctest, 22/22 suites passed.

Logs: absolute paths made repo-relative, the build directory named `build`.
