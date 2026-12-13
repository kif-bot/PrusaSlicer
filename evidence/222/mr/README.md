# #222 merge-result build

The head 1e347c8743 of `epic/24-222-delete-user-preset`: round 2 (f0dfbf7bc2), two merges of
master (8a4167bc46 with #898; a267c6ab36 up to master 53f5702a5a with #883, #909, #903 and #902),
and 1e347c8743 `Preset: Remove the favorites of a deleted user preset`.

One Release build tree, built incrementally after an earlier tree of master 53f5702a5a with two
other open PRs; every file that differs from the head was touched.

- `test-favorites-deleted.log`: "A deleted user preset is no longer a favorite" (new), material
  and printer sections, 30 assertions.
- `test-217-favorites.log`: the favorite tests of #898 (#217), 5 test cases, 40 assertions.
- `test-delete-user-preset.log`: `[DeleteUserPreset]`, 13/13 test cases, 263 assertions.
- `test-delete-keeps-edits.log`: `[DeleteKeepsEdits]`, 2/2 test cases, 41 assertions.
- `test-save-over.log`: `[SaveOverKeepsProjectCopy]`, 16 assertions.
- `test-preset-interactor-tag.log`: all `[PresetInteractor]` test cases (32), 4716 assertions.
- `ctest-summary.log`: full ctest, 22/22 suites passed.

Logs: absolute paths made repo-relative, the build directory named `build`.
