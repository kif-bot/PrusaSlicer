# #222 round 2: review fixes

Review round 2 of PR #913. One commit on branch `epic/24-222-delete-user-preset`, on top of
4579a3838e:

- f0dfbf7bc2 `Preset: Select only a system preset of the same type when a user preset is deleted`
  (F1, and the two assertions of nit N-d)

## Runs

One Release build tree.

"Before" is 4579a3838e (round 1) with the r2 version of `PresetInteractorTests.cpp`
(f0dfbf7bc2); the test file uses no new API.

- `before/test-same-type.log`: "A deleted user material without its system preset falls back to
  one of the same type" fails in the new section "a user material of that type too", 1 of 27
  assertions (exit 42): the user material "Prusament X" is selected, not a system material.
- `before/test-delete-keeps-edits.log`: `[DeleteKeepsEdits]` passes (41 assertions). The new
  assertions (the printer edit after deleting the print preset, the tool print override after
  deleting the printer preset) check behaviour round 1 already has; they were missing tests only.

"After" is the head f0dfbf7bc2:

- `after/test-same-type.log`: passes, 27 assertions in both sections.
- `after/test-delete-keeps-edits.log`: 2/2 test cases, 41 assertions.
- `after/test-delete-user-preset.log`: `[DeleteUserPreset]`, 12/12 test cases, 233 assertions.
- `after/test-preset-interactor-tag.log`: all `[PresetInteractor]` test cases (27), 4648
  assertions.
- `after/ctest-summary.log`: full ctest, 22/22 suites passed.

No GUI run: no dialog code changed.

Logs: absolute paths made repo-relative, the build directory named `build`.
