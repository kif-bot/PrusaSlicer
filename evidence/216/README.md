# #216: the sheet picked for a physical printer reverts after Save

Branch `epic/24-216-physical-printer-sheet`, head `3e985526f5`, on fork master `c0e6e2a9d4`. Linux, Release.

- `aaf084d871` PhysicalPrinter: Keep the sheet selected for a physical printer (inverted id comparison in `PhysicalPrinterForm::edited_config()`, now `Biz::Preset::apply_selected_hw_items()`).
- `3e985526f5` PhysicalPrinter: Store the sheet picked in the physical printer form (the sheet combo box did not write the picked sheet back into the form's list).

Each defect alone loses the picked sheet.

## GUI

Desktop app on Xvfb, driven through the in-app test server (`--test`), fresh data folder, offline:

1. Welcome dialog > Choose a printer > Prusa CORE One & One+. The form offers the sheet "Satin".
2. Pick "PEI Smooth", press Save. The welcome dialog lists the printer with its sheet.
3. Finish. The stored printer file is read (`stored-sheet.txt`).
4. Printers > settings (cog) of the printer: the form shows the stored sheet.
5. Pick "PEI Textured", press Save, open the settings again. The printer file is read again.

- **before**: the five changed source files as on master `c0e6e2a9d4`, everything else as on the head, so the build differs from master only in code that this branch changes.
- **after**: the head.

| step | before | after |
|---|---|---|
| 1. add printer, default sheet | ![](before/1-form-default.png) | ![](after/1-form-default.png) |
| 2. PEI Smooth picked | ![](before/2-smooth-picked.png) | ![](after/2-smooth-picked.png) |
| 2. after Save | ![](before/3-saved.png) | ![](after/3-saved.png) |
| 4. settings opened | ![](before/5-settings-reopened.png) | ![](after/5-settings-reopened.png) |
| 5. PEI Textured picked | ![](before/6-textured-picked.png) | ![](after/6-textured-picked.png) |
| 5. settings opened again after Save | ![](before/7-settings-reopened-again.png) | ![](after/7-settings-reopened-again.png) |

Stored sheet in the printer file (`before/stored-sheet.txt`, `after/stored-sheet.txt`):

| | before | after |
|---|---|---|
| after step 2 (PEI Smooth) | `satin` | `pei_smooth` |
| after step 5 (PEI Textured) | `satin` | `pei_textured` |

On the before build the welcome dialog says "Satin sheet" after Save, and the settings show "Satin" both times.

Scripts: `scripts/gui-session.sh` starts the app and runs `scripts/steps/*.sh` in order; `scripts/before-after.sh` builds both variants and runs both sessions.

## Unit tests

`slic3r-shared-tests`, the two new test cases, on the head and on variants of it that undo one or both fixes (`scripts/variants.sh`; the variants are made with `sed` on the head sources):

| variant | "apply_selected_hw_items stores the selected tools and sheet" | "Physical printer form saves the sheet the user selects" |
|---|---|---|
| head | pass (`tests/head-biz.txt`) | pass (`tests/head-form.txt`) |
| old comparison (`==`) | **fails**: `"pei_satin" == "pei_smooth"` | **fails**: `"satin" == "cold"` |
| no write-back from the combo box | pass | **fails**: `"satin" == "cold"` |
| both undone (master behaviour) | **fails** | **fails** |

On master the combo box has no `selection_changed` callback at all, so the form test would stop one assertion earlier, at `REQUIRE(sheets->callbacks().selection_changed)`. The "no write-back" variant keeps an empty callback, so the test reaches the saved sheet.

## Full ctest on the head

`tests/head-ctest.txt`: 21 of 22 suites passed. `slic3r-shared-tests` had one failure, "Discovery stops a script at its limits and the scan goes on" (`GCodePostProcessorTests.cpp`): the memory-bomb plugin hit the 0.5 s discovery time limit before the 16 MiB memory limit, under the load of the parallel ctest. The test does not touch the changed code. Rerun on the same build: that test case passed 3 times out of 3 (`tests/lua-rerun.txt`), and the whole `slic3r-shared-tests` suite passed (`tests/head-shared-rerun.txt`). The full ctest of the first commit alone passed 22/22.

## Review round 1 (head `c801d0b371`)

`c801d0b371` PhysicalPrinter: Revalidate the physical printer form when its sheet changes. A picked sheet now updates the Save button and the warning of the form, as a picked nozzle does. Two more form tests: "Physical printer form saves the sheet it shows when the stored sheet is not offered" (a stored sheet that is not offered, e.g. removed by a vendor update: the combo box shows the first offered sheet and Save stores it) and "Picking a sheet in the physical printer form updates the Save button".

`r2/`: the same variants as above plus "no refresh" (the new `update_save_button_state()` call removed), all `[PhysicalPrinterForm]` tests per variant (`scripts/variants.sh`):

| variant | sheet the user selects | stored sheet not offered | Save button updated |
|---|---|---|---|
| head | pass | pass | pass |
| old comparison | **fails** (`"satin" == "cold"`) | **fails** (`"removed_sheet" == "cold"`) | pass |
| no write-back | **fails** | pass | pass |
| no refresh | pass | pass | **fails** |
| both undone | **fails** | **fails** | pass |

In "both undone" the variant keeps the callback with the refresh call, so the third test passes; on master the callback does not exist, so that test stops at `REQUIRE(sheets->callbacks().selection_changed)`.

Full ctest on `c801d0b371`: 22/22 suites passed (`r2/head-ctest.txt`). The GUI behaviour is unchanged by this round, so the screenshots above stay valid.
