# #914 round 1: transferred unsaved changes of a slot the selection does not have

Head: 467bc0dc092ae0630d70f8725dd5b5344633ed78
("Preset: Skip transferred unsaved changes of a slot the selection does not have"), on top of the
first round a1fd4a3405302cfc400e2c3fd80fc97f46cab9cc.

## Reproducer

Catch2 tests tagged `[UnsavedChangesTransfer]` in
`src/slic3r-shared/test/Slic3r/Biz/Preset/PresetInteractorTests.cpp`:

- "Transferred unsaved changes apply to a full preset selection" (round 0 test), now also checks
  that the transferred states are consumed: the next full selection gets the default value.
- "Transferred unsaved changes of a slot the full preset selection does not have are skipped" (new):
  selects the printer with the most tools (Prusa CORE One INDX 8T in the test bundle), modifies the
  print and the last tool and material slot, picks Transfer in the unsaved changes dialog without
  running the matching selection, then initializes a config container with the default presets,
  which has fewer slots. Expected: no crash, the selection keeps its slots, the print setting is
  applied, and the states are consumed.

## Before / after

Same build tree and the head tests. "Before" has `PresetInteractor.cpp` of round 0 (a1fd4a3405),
see `run.sh`. Release build without sanitizers; each run under `timeout 60`, and the exit status is
the last line of each output file.

| | Result |
|---|---|
| before | new test alone: SIGABRT, exit 134: [before/base-skipped-slots.txt](before/base-skipped-slots.txt) |
| before | `[UnsavedChangesTransfer]`: segmentation fault, exit 139: [before/base-UnsavedChangesTransfer.txt](before/base-UnsavedChangesTransfer.txt) |
| before | round 0 test alone: passed, exit 0: [before/base-full-selection.txt](before/base-full-selection.txt) |
| after | `[UnsavedChangesTransfer]`: both test cases passed, exit 0: [after/head-UnsavedChangesTransfer.txt](after/head-UnsavedChangesTransfer.txt) |
| after | `[PresetInteractor]`: 20 test cases passed: [after/head-PresetInteractor.txt](after/head-PresetInteractor.txt) |
| after | full ctest: 22/22 passed: [after/ctest.txt](after/ctest.txt) |

## Round 0 exit status

The round 0 job printed the exit statuses to its console only. The result lines are in
[round0-console.txt](round0-console.txt). `base [UnsavedChangesTransfer] exit 124` is the
`timeout 60` kill of the hanging loop on the base commit 53f5702a5a
(`../before/UnsavedChangesTransfer.txt`).
