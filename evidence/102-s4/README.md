# #102 (desktop): import of 2.9 presets and config bundles from the File menu (E08 slice S4a)

Head: `358e56d4f2aae139666de5596440e5d0e3322ae7` (PR #691 after the fixes of review round 3), on
master `d77966b7fb`. Round 3 changes no dialog, so no screenshot was taken again. Each run below
names the head it ran on:

- `before/`: master `d77966b7fb`.
- `after/`, `after-restart/`, `password-hint/`: head `9aa7febb74` (after the fixes of review round 1).
- `bundle/`: head `3e25a184ff` (after the fixes of review round 2).

The application runs headless (Xvfb, software OpenGL) with the GUI test server; the scripts are in
`inputs/` (`run.sh` starts the application with a new profile, `gui.py` drives it through the test
server). The folder picker is answered by the test dialog manager (`after/folder-picker-log.json`).
The imported data folder is a throwaway copy of the committed fixture
`src/slic3r-shared/test/data/legacy_2_9_7_datadir/` at `/tmp/legacy-2.9`; no real data folder is used.

## Before (master `d77966b7fb`)

- `before/file-import-menu.png`, `before/menu-items.txt` (`inputs/menu.py`): File > Import has only
  "Import STL/3MF" and "Import ZIP archive"; "Import Config Bundle..." and "Import Presets from
  PrusaSlicer 2.9..." are absent. Nothing in the application imports 2.x presets.

## After (head `9aa7febb74`), `inputs/job.sh`: import, then a restart

- `after/01-file-import-menu.png`: File > Import with the two new items under a separator.
- `after/02-report-dialog.png` (+ `.txt`, the texts of the GUI tree): the report dialog after "Import
  Presets from PrusaSlicer 2.9..." and the folder picker. Summary "Presets to import: 12 (renamed: 0),
  skipped: 6, physical printers: 1, printer configurations to add: 1."; each row shows the kind, the
  name, the outcome (problems in the warning colour), the reason and the dropped values (indented).
- `after/03-report-only-problems.png`: the "Only problems" filter: skipped rows, rows with dropped
  values, and (since round 1) presets whose compatibility condition is not imported, e.g. "My Quality".
- `after/04-notification.png`: after Import, the dialog closes, the import is written and loaded again
  on the main thread, and the notification "Imported 12 presets
  and 1 physical printer from PrusaSlicer 2.9 (6 skipped)" with "Show report" and "Save report...".
- `after/05-result-report.png`: "Show report": the same dialog, read only, on the result ("Imported"
  outcomes, Close instead of Cancel/Import). `06-after-close.png`: closed.
- `after/profile-files.txt`: the files written into the profile of the application: the 12 user
  presets, `printer_configs.json` and the physical printer.
- After a restart of the application with the same profile (`after-restart/`):
  - `10-restart-main.png`: the application starts normally.
  - `11-printer-card.png`: the printer list of the bed lists the imported physical printer "My MK3S
    Link" (PrusaLink - Prusa MK3S & MK3S+ 0.4).
  - `12-physical-printer-selected.png`: the physical printer selected for the bed.
  - `13-print-presets.png`: the print presets of the printer end with "(User) My Quality", the
    imported print preset.
  - `14-filaments.png`: the filament list searched for "My": the imported "(User) My nGen", "(User) My
    Prusament" and "(User) My Edge".

## Password hint, `inputs/job-hint.sh`

A copy of the fixture where "My MK3S Link" keeps its password in the password store of the system
(PrusaSlicer 2.9 writes `printhost_password = stored` then):

- `password-hint/20-report-password-hint.png`: the hint, in the warning colour, as the first item of
  the scrolling list (since round 1: a long hint no longer pushes the buttons out of the dialog):
  "PrusaSlicer 2.9 kept the password of the physical printers "My MK3S Link" in the password store of
  the system, it is not imported. Enter the password again in the settings of the physical printer."
- `password-hint/21-after-cancel.png`: Cancel closes the dialog, nothing is written.

## Config bundle (head `3e25a184ff`), `inputs/job-bundle.sh`

File > Import > Import Config Bundle... with a throwaway copy of the committed fixture
`src/slic3r-shared/test/data/legacy_2_9_7_bundle.ini` at `/tmp/legacy-2.9-bundle.ini`, answered in
the file dialog by the test dialog manager (`inputs/bundle.py`), in a new profile:

- `bundle/01-file-import-menu.png`: File > Import.
- `bundle/02-plan-dialog.png` (+ `.txt`): the plan of the bundle: "Presets to import: 5 (renamed: 0),
  skipped: 1, physical printers: 1, printer configurations to add: 1."
- `bundle/03-notification.png` (+ `.txt`): after Import, the Regular notification "Imported 5 presets
  and 1 physical printer from PrusaSlicer 2.9 (1 skipped)" with "Show report" and "Save report...".
  Every written preset, the printer configuration and the physical printer are loaded again, so the
  notification has no "could not be loaded" warning line (checked after the reload since round 2,
  the printer configurations since round 3).
- `bundle/04-result-report.png` (+ `.txt`): "Show report": the result, read only.
- `bundle/profile-files.txt`: the files written: 5 user presets, `printer_configs.json` and the
  physical printer.

Tests on head `9aa7febb74`: `[legacy_import_dialog]` (12 cases), `[PhysicalPrinterInteractor]` and
`[HwConfigMutation]` pass (988 assertions in 23 cases); the whole `ctest` run passes (22 of 22).

Tests on head `3e25a184ff`: `[legacy_import_dialog]` (14 cases, 248 assertions),
`[PhysicalPrinterInteractor]` (3 cases), `[HwConfigMutation]` (10 cases), `[PresetInteractor]`
(11 cases, with "Save Preset does not replace a preset file that is not a loaded preset") pass; the
whole `ctest` run passes (22 of 22).

Tests on head `358e56d4f2`: `[legacy_import_dialog]` (14 cases, 252 assertions),
`[PhysicalPrinterInteractor]` (4 cases, 29 assertions), `[HwConfigMutation]` (10 cases),
`[PresetInteractor]` (11 cases) pass; the whole `ctest` run passes (22 of 22).
