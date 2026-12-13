# #914: Applying transferred unsaved changes without a kind loops forever

Fixing commit: a1fd4a3405302cfc400e2c3fd80fc97f46cab9cc
("Preset: Apply transferred unsaved changes without looping forever"), on master 53f5702a5a.

## Reproducer

Catch2 test `"Transferred unsaved changes apply to a full preset selection"`
(`[PresetInteractor][preset][UnsavedChangesTransfer]`) in
`src/slic3r-shared/test/Slic3r/Biz/Preset/PresetInteractorTests.cpp`:

1. A new project; the print setting `brim_width` is modified.
2. `PresetSelectionCheck::can_select_print_preset()` shows the unsaved changes dialog (test dialog
   manager) and the user picks **Transfer**, so a Transfer state for the print preset is stored.
3. `PresetInteractor::initialize_config_container_with_default()` runs the full preset selection
   (`fill_config_container_with_selected_preset(..., printer_only = false)`), as for a new project.
4. Expected: it returns and the new selection has the transferred `brim_width`.

## Before / after

Both runs use the same build tree and the head test; "before" has `PresetInteractor.cpp` of the base
commit (53f5702a5a), see `run.sh`. The test binary ran under `timeout 60`.

| | Result |
|---|---|
| before | `slic3r-shared-tests "[UnsavedChangesTransfer]"`: killed after 60 s (exit 124), the test never finished: [before/UnsavedChangesTransfer.txt](before/UnsavedChangesTransfer.txt) |
| after | passed, 4 assertions: [after/UnsavedChangesTransfer.txt](after/UnsavedChangesTransfer.txt) |
| after | `[PresetInteractor]`: all 19 test cases passed: [after/PresetInteractor.txt](after/PresetInteractor.txt) |
| after | full ctest: 22/22 passed: [after/ctest.txt](after/ctest.txt) |
