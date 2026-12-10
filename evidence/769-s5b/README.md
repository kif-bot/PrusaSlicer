# #769 (E08 S5b): Offer the import of 2.x presets in the welcome dialog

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
