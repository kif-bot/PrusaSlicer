# #639: a physical printer which cannot be saved looks saved and reverts after a restart

Fix: PR branch `fix/639-physical-printer-save-errors`, final head `6b132be7a4` on fork master
`c951518897`. Linux, Release, build dir `build`. Commits:

1. `2f3827820b` report a printer which cannot be saved or removed;
2. `e9990ad957` keep a printer file until its printer is stored under its uuid;
3. `8d4aa9dd35` delete a kept printer file before its printer is changed or removed;
4. `76ea0c182c` name the outcome of a printer save, test a migration which cannot be saved;
5. `6b132be7a4` test that a change which cannot be written keeps the printer in a file.

On the final head: focused tests pass (storage 202 assertions in 16 test cases, interactor 22,
migration 11, HwConfigMutation 177; nothing skipped, not run as root), and the full `ctest` with
`SLIC3R_TEST_REQUIRE_OFFSCREEN_GL=1` passes 22/22 suites (`r2/head/`).

All runs, in order:

| folder | code | purpose |
|---|---|---|
| `before/` | fork master `20de9d92f5`, the base when the PR was opened (tests of commit 1 and 2, checks of the result left out) | GUI and tests fail on master |
| `after/` | GUI: `db548b0752` on `20de9d92f5` (storage, interactor and dialogs equal `e9990ad957`); tests and `ctest`: `e9990ad957` | commits 1 and 2 |
| `r1/pre-r1` | tests of `76ea0c182c` on the storage of `e9990ad957` | the tests of commit 3 fail without it |
| `r1/no-keepgiven` | `76ea0c182c` without the `KeepGiven` branch | the `KeepGiven` test fails without it |
| `r1/head` | `76ea0c182c` | focused tests, `ctest` 22/22 |
| `r2/no-step1` | `6b132be7a4` without step 1 of a change | the test of commit 5 fails without it |
| `r2/head` | `6b132be7a4`, the final head | focused tests, `ctest` 22/22 |

The sections below describe the runs in this order.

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

## Kept printer files, `KeepGiven`, JSON message (commits 3 and 4, runs `r1/`)

Two commits on top of `e9990ad957`:

- `8d4aa9dd35`: a file not named by the uuid of its printer which is kept at the start (its
  `<uuid>.json` could not be written, or it could not be deleted) is remembered. A removal deletes it
  before `<uuid>.json` and reports a file which cannot be deleted. A change first writes the printer
  as it is held to `<uuid>.json`, then deletes the kept file, then writes the change. If any step
  fails, the reason is returned and the previous printer stays. Also: a fixed message when the
  printer cannot be converted to JSON, and the #566 wording of the comments.
- `76ea0c182c`: `create_or_save_physical_printer()` returns `Stored` or `Canceled` instead of a
  bool. The interactor tests use a data directory of their own (not the source tree). A test of a
  migrated printer whose file is read-only.

Runs (`scripts/build-test-r1.sh`, `scripts/variant-r1.sh`, Linux, Release, build dir `build`):

- **pre-r1**: the storage files of `e9990ad957` (`scripts/variant-pre-r1.diff`, applied to the
  head), with the new tests.
- **no-keepgiven**: the head without the `OnSaveFailure::KeepGiven` branch of `save_or_create()`
  (`scripts/variant-no-keepgiven.diff`).
- **head**: `76ea0c182c`.

| test | pre-r1 | no-keepgiven | head |
|---|---|---|---|
| A kept differently named printer file goes with a change or a removal of its printer: removed | fails: the copy stays, the printer is back at the next start | passes | passes |
| same: changed | fails: the copy with the old settings stays beside `<uuid>.json` | passes | passes |
| same: removed while the copy cannot be deleted (read-only folder) | fails: success reported, the printer leaves memory, the copy stays | passes | passes |
| A change of a printer whose differently named copy cannot be deleted is reported (in-place write, read-only folder) | fails: success reported, the copy stays | passes | passes |
| A migrated printer whose file cannot be written is held as migrated (`KeepGiven`) | passes (the branch is older) | fails: memory has the previous host | passes |
| A printer which cannot be converted to JSON is reported without its data | fails: the message of the library, quoting the byte | passes | passes |
| Interactor: a migrated physical printer whose file cannot be written is used as migrated | passes | passes | passes |

The interactor migration test checks the printer list and the file. It does not see what the storage
holds in memory, so it passes without the `KeepGiven` branch too; the storage test covers that branch.

Outputs: `r1/<run>/*-tests.txt`. On the head: storage 188 assertions in 16 test cases, interactor
22 assertions, migration 11 assertions, HwConfigMutation 177 assertions; nothing skipped, not run as
root. Full `ctest` with `SLIC3R_TEST_REQUIRE_OFFSCREEN_GL=1` on the head: 22/22 suites pass
(`r1/head/ctest-summary.txt`).

The GUI flows were not run again: the dialogs only changed how they tell a canceled save from a
stored printer (an enum instead of a bool), and the messages of a failed write now read "The file
<path> cannot be written." where the writer failed, instead of repeating it.

## A change which cannot be written keeps the printer in a file (commit 5, runs `r2/`)

Step 1 of a change of a printer that has a kept file: write the printer as it is held to
`<uuid>.json` before the kept file is deleted. The new section "the change cannot be written once the
copy is deleted" of "A kept differently named printer file goes with a change or a removal of its
printer" covers it. A file size limit leaves room for the printer as it is held, but not for the
change.

- **no-step1**: the final head without step 1 (`r2/scripts/variant-no-step1.diff`). Only that
  section fails: `<uuid>.json` does not exist and the reloaded storage has no printer, so the printer
  would be lost (`r2/no-step1/storage-tests.txt`, 1 of 16 test cases, 2 assertions).
- **head**: the final head `6b132be7a4`. Focused tests pass: storage 202 assertions in 16 test cases,
  interactor 22, migration 11, HwConfigMutation 177. The full `ctest` passes 22/22
  (`r2/head/ctest-summary.txt`). Script: `r2/scripts/build-test-r2.sh`.
