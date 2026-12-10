# #769 (E08 S5b): Offer the import of 2.x presets in the welcome dialog

## Review round 1 (head `1fc04b0af905092b76f2ac99fbb8138ea4708f1a`): the import starts after the welcome dialog

After the review, the import button only records the request. The import (the command of File >
Import > Import Presets from PrusaSlicer 2.9) starts when the welcome dialog is finished and closed,
so its plan sees the printers and physical printers that the dialog added, and its report opens
at once. The runs are in `r1/` (scripts in `r1/inputs/`, same throwaway profile setup as below;
`welcome.py import` now also finishes the welcome dialog: Offline, the "Prusa CORE One & One+"
printer, Save, Finish).

- `r1/legacy/` (fake 2.x data directory):
  - `legacy-01-welcome.png`: the offer, as before.
  - `legacy-02-requested.png`, `legacy-02-dialogs.json`: after the click, the offer says "The import
    of your PrusaSlicer 2.x presets opens when you finish this dialog. Nothing is imported before
    you confirm its report." and the button is disabled. No dialog opened (the dialog log is empty;
    the prepared answer is still pending), and no plan was made.
  - `legacy-03-printer-added.png`: the last screen of the welcome dialog, with the printer added.
  - `legacy-04-report.png`, `legacy-04-dialogs.json`: after "Finish", the folder dialog of the menu
    item ("Select the data folder of PrusaSlicer 2.9") opened, and the report of the plan opened
    at once: "Presets to import: 12 (renamed: 0), skipped: 6, physical printers: 1, printer
    configurations to add: 1", with Cancel and Import. Nothing is written before "Import".
  - `legacy-05-imported.png`: after "Import", the notification "Imported 12 presets and 1 physical
    printer from PrusaSlicer 2.9 (6 skipped)" with "Show report" and "Save report...".
- `r1/dismiss/`: "Don't show again" hides the offer, also after a restart (as before).
- `r1/none/`: no 2.x data directory, no offer (as before).

Tests of round 1 (`r1/tests/`):
- `head-LegacyImportOffer.log`: `[LegacyImportOffer]` on the r1 head: All tests passed (45
  assertions in 8 test cases), with the new cases: the folders are not searched when the user has
  presets, dismissed the offer or no preset bundle is loaded; the request starts nothing until the
  welcome dialog is finished, then the command once; "Don't show again" cancels it; a disabled
  command is reported; the key constant is the persisted setting.
- `base-appconfig.log`: on master, both AppConfig tests ("... is kept", "... changes no other
  setting") abort (no such setting). `LegacyImportOfferTests` does not compile on master.
- `head-ctest.log`: the full ctest on the r1 head (Linux, Release): 100% tests passed, 0 tests
  failed out of 22.

The runs below were made on the first head; the offer, the dismissal and the case without a 2.x
data directory look the same on the r1 head. Only the click behaves differently: the import no
longer starts inside the welcome dialog, so `after/legacy/legacy-02-after-click.png` (the
"ready to import" notification) shows the first head only.

## First head

Head: `6752aff714df28767c6963f25fa5198406874d4c` (branch `epic/8-s5b-welcome-import`), on master
`03a39a4f18`.

The application runs headless (Xvfb, software OpenGL) with the GUI test server. The scripts are in
`inputs/`:
- `run.sh` starts the application with `HOME` and `XDG_CONFIG_HOME` set to a new, throwaway profile
  folder. Both the 3.0 data directory and the search for PrusaSlicer 2.x data directories
  (`legacy_datadir_candidates()`) see only that folder, so no real user data is involved.
- `welcome.py` records the welcome dialog and clicks the offer's buttons.
- `job.sh` runs the scenarios.

The fake 2.x data directory is a copy of the committed test fixture
`src/slic3r-shared/test/data/legacy_2_9_7_datadir` (user presets of PrusaSlicer 2.9.7), placed at
`$XDG_CONFIG_HOME/PrusaSlicer`. Each scenario starts with a fresh 3.0 profile, so 3.0 has no user
presets. The file dialog is answered by the test dialog manager. The `.txt` files list the texts of
the GUI tree.

## Before (master `03a39a4f18`)

- `before/before-01-welcome.png`: a fresh 3.0 profile with the fake 2.x data directory. The welcome
  dialog has no import offer.

## After

- `after/legacy/` (fake 2.x data directory):
  - `legacy-01-welcome.png`: the first screen of the welcome dialog shows, right after the
    introduction, "Presets of PrusaSlicer 2.x were found on this computer. You can import them now,
    or later with File > Import." with the buttons "Import presets from PrusaSlicer 2.x..." and
    "Don't show again".
  - `legacy-02-dialogs.json`: the click on the import button opened the folder dialog of File >
    Import > Import Presets from PrusaSlicer 2.9, titled "Select the data folder of PrusaSlicer
    2.9". The button runs the menu's command; the flow is not duplicated. The test answered the
    dialog with the fake directory.
  - `legacy-02-after-click.png`: the import was planned, and nothing was written. The report dialog
    cannot open over the modal welcome dialog, so the existing notification of the import flow
    says "The presets of PrusaSlicer 2.9 are ready to import." and has "Show report". That is the
    behaviour of the menu item whenever another dialog is open.
- `after/dismiss/` (fake 2.x data directory):
  - `dismiss-01-welcome.png`: the offer is shown.
  - `dismiss-02-dismissed.png`: after "Don't show again" the offer is gone, and the app config has
    `"legacy_preset_import_offer_dismissed": true`.
  - `restart-01-welcome.png`: the application started again with the same profile. The welcome
    dialog shows again (it was not finished), but without the offer.
- `after/none/none-01-welcome.png`: no 2.x data directory, so no offer.

The `legacy_preset_import_offer_dismissed` value in the settings file of each profile after the
runs: legacy `false`, dismiss `true`, none `false`.

## Tests

- `tests/base-appconfig-roundtrip.log`: on master, the new test "Don't show again of the import
  offer of 2.x presets is kept" aborts (no such setting). `LegacyImportOfferTests` does not compile
  on master, because the function it tests is new.
- `tests/head-LegacyImportOffer.log`: `[LegacyImportOffer]` on the head: All tests passed (39
  assertions in 6 test cases).
- `tests/head-ctest.log`: the full ctest on the head (Linux, Release): 100% tests passed, 0 tests failed
  out of 22.
