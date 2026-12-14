# #927: a new project discards leftover unsaved-change states

Head: e721af9e962021baa018f9d1f90e41c41eb30773
("Preset: Discard leftover unsaved changes when a config container is initialized"),
on master 3eb457e6319faca13cedf086c3194a1a5965cfcd. Owner decision A on #927.

## Reproducer

Catch2 tests tagged `[UnsavedChangesTransfer]` in
`src/slic3r-shared/test/Slic3r/Biz/Preset/PresetInteractorTests.cpp`. Each modifies the print setting
`brim_width` (5.0 to 7.0), picks Transfer in the unsaved changes dialog (test dialog manager), and
skips the matching selection, as after a failed physical printer switch or save:

- "A new project discards leftover transferred unsaved changes" (new): `ProjectInteractor::new_project()`
  must get the original value, and a later print selection the values of its preset.
- "A full preset selection discards leftover transferred unsaved changes": the full selection of a
  config container, as for a 3MF with geometry only.
- "A full preset selection with fewer slots discards leftover transferred unsaved changes": also
  leftover tool and material states of a printer with more slots.

## Before / after

Same build tree and the head tests. "Before" has `PresetInteractor.cpp` of master (3eb457e631),
see `run.sh`. Each run under `timeout 120`, the exit status is the last line of each file.

| | Result |
|---|---|
| before | `[UnsavedChangesTransfer]`: 3 of 3 test cases failed, the new presets got 7.0 instead of 5.0, exit 42: [before/base-UnsavedChangesTransfer.txt](before/base-UnsavedChangesTransfer.txt) |
| before | new project test alone: failed, exit 42: [before/base-new-project.txt](before/base-new-project.txt) |
| after | `[UnsavedChangesTransfer]`: 3 test cases passed, exit 0: [after/head-UnsavedChangesTransfer.txt](after/head-UnsavedChangesTransfer.txt) |
| after | `[PresetInteractor]`: 35 test cases passed: [after/head-PresetInteractor.txt](after/head-PresetInteractor.txt) |
| after | full ctest: 22/22 passed: [after/ctest.txt](after/ctest.txt) |
