# #639: a physical printer which cannot be saved looks saved and reverts after a restart

Fix: PR branch `fix/639-physical-printer-save-errors`, head `e9990ad957`: commits `2f3827820b`
(report a printer which cannot be saved or removed) and `e9990ad957` (keep a printer file until
its printer is stored under its uuid), on fork master `c951518897`. Linux, Release.

- **before**: fork master `20de9d92f5`.
- **after**: GUI run on the fix on the same base `20de9d92f5` (`8aa703dd27`, `db548b0752`; the code
  is the same as on the head). Unit tests and the full `ctest`: on the head `e9990ad957`.

## GUI, steps of #639

Desktop app on Xvfb, driven through the in-app test server (`--test`), a fresh data folder:

1. First start: welcome dialog, offline, one printer (Prusa CORE One & One+) saved as a physical
   printer.
2. Printers > settings (cog) of the printer > rename it to "Office printer".
3. Make its file `<data folder>/physical_printer/<uuid>.json` read-only (`chmod 0400`).
4. Press Save.
5. Restart the app on the same data folder and open the printer list.

In test mode the application's message dialogs are not shown but answered and logged; the log of
step 4 is `dialogs.json`.

| step | before | after |
|---|---|---|
| 2. edited | ![](before/1-edited.png) | ![](after/1-edited.png) |
| 4. Save pressed | ![](before/2-save-pressed.png) | ![](after/2-save-pressed.png) |
| printer list / settings | ![](before/3-list.png) | ![](after/3-list.png) |
| 5. after a restart | ![](before/4-restarted-list.png) | ![](after/4-restarted-list.png) |

- **before**: the dialog closes, the printer card and the list show "Office printer", no dialog is
  logged (`before/dialogs.json` is empty; only the log file has an error). After the restart the
  printer has its previous name again.
- **after**: an error dialog is logged (`after/dialogs.json`): "The printer could not be saved: The
  file <data folder>/physical_printer/<uuid>.json cannot be written: Permission denied". The
  settings stay open with the edited name, so the user can fix the file and press Save again; the
  printer card and the list keep the stored name, which is also the name after the restart.

The scripts are in `scripts/` (`gui-session.sh` starts the app, `gui-before-*.sh` are the steps of
the before run; the after run used the same steps with the head build).

## Unit tests

Run with `slic3r-shared-tests` on both builds: `[PhysicalPrinterStorage]`, "A physical printer
which cannot be stored is reported and stays as stored" (`ProjectInteractorTests`) and "A stored
physical printer file which cannot be loaded is kept and reported" (`HwConfigMutationTests`).

Master's `save_or_create()`, `remove_one()`, `save_physical_printer()`,
`create_or_save_physical_printer()` and `remove_uuid()` return no failure, so for the before run the
checks of the returned result are left out (`scripts/master-variant.py`, resulting diff
`scripts/master-variant-tests.diff`); every check of the stored printers, the printer list, the
selection and the files stays. The base run used the tests of `8aa703dd27`; the head only changed
how the interactor test restores the permissions of the shared test folder afterwards.

| test | before | after |
|---|---|---|
| A printer whose save fails keeps its previous file (save cut by a file size limit) | fails: memory has the new host | passes |
| A printer whose file cannot be written is reported and kept as stored (read-only file) | fails: memory has the new host | passes |
| A new printer which cannot be written to a read-only folder is reported and not stored | fails: the printer is held in memory | passes |
| A printer whose file cannot be deleted is reported and kept (read-only folder) | fails: removed from memory, back at the next start | passes |
| A differently named printer file is kept while the file of its uuid cannot be written | fails: **the file is deleted and the printer is lost** | passes |
| Interactor: edit of a read-only printer file | fails: `create_or_save_physical_printer()` returns true, list and selection show the new name | passes |
| Interactor: new printer in a read-only folder | fails: the list grows | passes |
| Interactor: removal from a read-only folder | fails: the printer leaves the list and the selection (the fixture's cleanup then asserts, as the printer is gone) | passes |
| HwConfigMutation: printer whose file is taken by a file which cannot be moved aside, removed | fails: removed from memory, back at the next start | passes |

Outputs: `before/*-tests.txt`, `after/*-tests.txt` (storage 121 assertions in 12 test cases,
interactor 19 assertions, HwConfigMutation 177 assertions; nothing skipped, not run as root).
Full `ctest` with `SLIC3R_TEST_REQUIRE_OFFSCREEN_GL=1` on the head `e9990ad957`: 22/22 suites pass
(`after/ctest-summary.txt`).
