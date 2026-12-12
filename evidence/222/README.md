# #222: delete a user preset from its settings dialog

Upstream `prusa3d/PrusaSlicer#16390`. Change: commit 7f9ced5b6e on branch
`epic/24-222-delete-user-preset` (base: master bed1d7bd2c).

## Tests

Catch2 test cases in `src/slic3r-shared/test/Slic3r/Biz/Preset/PresetInteractorTests.cpp`:

- `[SaveOverKeepsProjectCopy]` "A project keeps a user preset another one is saved over":
  project A saves the print preset "Target", project B saves another print preset over that
  name. Project A must keep its "Target" as a runtime preset of its own and select it again.
  This covers the save flow that exists on master, so it runs there as well.
- `[DeleteUserPreset]`: deleting user print, printer and material presets (files removed,
  lists fall back to the system preset, a system preset is refused); "A project keeps a deleted
  user preset" (sections: print preset, printer preset, each with the presets selected with
  it); "A user preset another one inherits from is not deleted". These use the new
  `PresetInteractor::delete_user_preset()`, so they cannot be built against master.

## Runs

One Release build tree. "Before" is master bed1d7bd2c with only the save-over test case
added (the rest of the test file and the sources as on master); "after" is the change.

- `before/test-save-over.log`: master. Fails at `REQUIRE( kept != nullptr )`, exit 42: the copy
  `delete_preset()` made for project A went into a copy of the project context and was lost.
- `before/test-delete-user-preset.log`: master has no such test cases ("No test cases
  matched", exit 2); the API does not exist there.
- `after/test-save-over.log`: passes (13 assertions).
- `after/test-delete-user-preset.log`: all 5 test cases pass (80 assertions).
- `after/test-preset-interactor-tag.log`: all `[PresetInteractor]` test cases pass (20 test
  cases, 4492 assertions).
- `after/ctest-summary.log`: full ctest, 22/22 suites passed.

## GUI (`gui/`)

The desktop app under Xvfb with a fresh data directory, offline, Prusa CORE One & One+, driven
through the app's test mode (`--test`). The wx "Save preset" name dialog was answered with OK
(default name "... - Copy").

- `07-print-system.png`: print settings dialog, system preset: "Delete preset" is disabled.
- `10-print-user.png`: after saving the user preset "(User) 0.20mm BALANCED - Copy" (layer
  height 0.15 mm): "Delete preset" is enabled.
- `11-print-confirm.png`: the confirmation.
- `12-print-deleted.png`: after "Yes": the system preset is selected again (layer height
  0.2 mm), the button is disabled, and the file `print-0.20mm BALANCED - Copy.yaml` is gone from
  the user presets.
- `13-printer-system.png`, `14-printer-user.png`, `15-printer-confirm.png`: the same in the
  printer settings dialog for a user printer preset.
- `17-printer-deleted-p2.png`: a second project which also used that user printer preset
  deletes it; its file is removed.
- `18-project1-keeps.png`: the first project keeps its own copy of the deleted printer preset,
  with the print and material presets selected with it, shown as "(From 3mf)" like presets
  loaded from a project file.
- `21-material-system.png`, `22-material-user.png`, `23-material-confirm.png`,
  `24-material-deleted.png`: the same in the material settings dialog for a user filament
  preset.

Logs: absolute paths made repo-relative, the build directory named `build`.
