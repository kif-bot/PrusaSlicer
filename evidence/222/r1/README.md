# #222 round 1: review fixes

Review round 1 of PR #913. Commits on branch `epic/24-222-delete-user-preset`, on top of the
first commit 7f9ced5b6e:

- 666b23f17f `Preset: Skip a favorite printer preset which no longer exists` (S1)
- be16c0ba34 `Preset: Keep the other unsaved edits when a user preset is deleted` (B1, S2, S3, S4,
  nits)
- 4579a3838e `Preset: Name a preset which is not deleted as the user sees it` (found by the new
  tests: the errors named user presets by their ids)

## Runs

One Release build tree.

"Before" is 7f9ced5b6e (the first round of the PR) with the r1 version of
`PresetInteractorTests.cpp` (be16c0ba34); the test file uses no new API. The last commit's test
changes came after this run, so the "before" logs show the be16c0ba34 tests.

- `before/test-delete-keeps-edits.log`: `[DeleteKeepsEdits]` fails, 8 of 36 assertions (exit 42):
  - deleting the slot 0 material resets the unsaved temperature of slot 1;
  - deleting the print preset resets the unsaved material temperature and tool print override;
  - deleting the printer preset resets the unsaved material temperature and print brim width.
- `before/test-delete-user-preset.log`: `[DeleteUserPreset]`, 6 of 12 test cases fail:
  - the edits above, and the slot 2 edit of the multi-slot case;
  - a file with two presets and two files with the same id are deleted, not refused;
  - a material without its system preset falls back to a material of another type;
  - "Another config container…": an assertion of that version of the test (the deleting
    container offers the project copy as a project preset, which is intended; the test was fixed
    in 4579a3838e).

"After" is the head 4579a3838e:

- `after/test-delete-keeps-edits.log`: 2/2 test cases, 36 assertions.
- `after/test-delete-user-preset.log`: 12/12 test cases, 212 assertions.
- `after/test-save-over.log`: `[SaveOverKeepsProjectCopy]` passes (16 assertions, now also the
  tool print and material copies).
- `after/test-preset-interactor-tag.log`: all `[PresetInteractor]` test cases (27).
- `after/test-preset-state-persistence-tag.log`: all `[PresetStatePersistence]` test cases (48),
  with "A favorite printer preset which does not exist is skipped".
- `after/ctest-summary.log`: full ctest, 22/22 suites passed.

No GUI run: the only dialog change is a null check of the printer dialog's delete button.
The GUI screenshots of the first round are in `../gui/`.

Logs: absolute paths made repo-relative, the build directory named `build`.
