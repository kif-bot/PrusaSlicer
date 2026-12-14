# #222 combined merge-result build with #914

One build of the merge order that is planned: #925 (#914) first, then #913 (#222).

Stack:
- master 9a6959b2f5;
- #925 (#914) head a9d6c17da1 = master 9a6959b2f5 + #914;
- #913 (#222) head 2321b47649 (merges of master up to 9a6959b2f5, the favorites cleanup
  1e347c8743 and 1465e72710).

Built: c419df6297 (tree 5fc286f37d), `git merge --no-ff 2321b47649` on a9d6c17da1, without
conflicts. Not pushed; it only stands for the merge result.

One Release build tree, built incrementally; every file that differs from the earlier build of the
tree and from master 9a6959b2f5 was touched.

#913 (#222):
- `test-delete-user-preset.log`: `[DeleteUserPreset]`, 13/13 test cases, 267 assertions, with
  "A deleted user preset is no longer a favorite" (also the printer configurations of #227).
- `test-delete-keeps-edits.log`: `[DeleteKeepsEdits]`, 2/2 test cases, 41 assertions.
- `test-save-over.log`: `[SaveOverKeepsProjectCopy]`, 16 assertions.
- `test-217-favorites.log`: the favorite material tests of #898 (#217), 4/4 test cases, 38
  assertions.
- `test-favorite-printer-config.log`: `[FavoritePrinterConfig]` (#227), 10/10 test cases, 144
  assertions.
- `test-app-settings-advanced.log`: all `AppSettingsAdvanced*` test cases, 14/14, 88 assertions.

#925 (#914):
- `test-unsaved-changes-transfer.log`: `[UnsavedChangesTransfer]`, 2/2 test cases, 18 assertions.

Both:
- `test-preset-interactor-tag.log`: all `[PresetInteractor]` test cases, 34/34, 4738 assertions.
- `ctest-summary.log`: full ctest, 22/22 suites passed.

Logs: absolute paths made repo-relative, the build directory named `build`.
