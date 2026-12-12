# #227: a printer favorite stars every configuration of its printer preset

Fix: branch `epic/24-227-printer-favorite-per-config`, commit `0281407ae8`
("Preset: Keep a printer favorite to its printer configuration"), head `5c92cb4610`,
on master `bed1d7bd2c`.

The CORE One INDX 4T and 8T (`c1indx-4t`, `c1indx-8t`) are two printer configurations of one
printer preset (`COREONE_INDX`). Printer favorites were keyed by the printer preset id only, so a
favorite in 8T was a favorite in 4T too, and removing it from one removed it from both.

## Reproducer (unit test)

`src/slic3r-shared/test/Slic3r/App/AppSettingsAdvancedTests.cpp`, test
"AppSettingsAdvanced: a printer favorite is one of its printer configurations".
The base commit has a toggle without the list of printer configurations, so the "before" run uses
the same steps written for that signature: `inputs/AppSettingsAdvancedTests.before.cpp`
(the test file of the base commit plus the reproducer at its end).

- `before/reproducer.txt`: master sources of all changed files, test fails. Starring 8T makes
  4T a favorite too (`CHECK_FALSE(contains(COREONE_INDX, c1indx-4t))` fails); starring 4T then
  removes the favorite from both (the two `CHECK`s after it fail).
- `after/green-repro.txt`: the head, the reproducer passes.
- `after/green-appsettingsadvanced.txt`: all `AppSettingsAdvanced:*` tests (12 test cases). These
  include older favorites (no stored configuration) starring every configuration, removing such a
  favorite in one configuration keeping it in the others, the JSON round trip, and favorites that an
  older version changed since.
- `after/green-persistence.txt`: all `[AppConfig][Persistence]` tests (19 test cases). One of them
  reads a settings file of an older version, unstars 4T, saves, and reads it after a restart.
- `after/ctest.txt`: the full test suite on the head, 22/22 passed.
- `summary.txt`: the exit codes. `inputs/job.sh` is the script that produced them.

## GUI

The printer list in this version of 3.0 lists physical printers and has no star. The star button
of the printer list (`LogicalPrinterSettingsButton`) is still compiled, but nothing creates it.
So a "star 8T, see 4T" GUI check is not possible. The one GUI path that writes printer favorites
is the welcome wizard. It makes each printer it sets up a favorite.

`gui/` is the head build, driven headless through the in-app test server
(`inputs/gui/run-8t-only.sh`, `inputs/gui/steps-8t-only.json`). The wizard sets up a CORE One
INDX 8T only:

- `gui/1-wizard-8t.png`: the wizard with the 8T added.
- `gui/2-printer-list.png`: the printer list after Finish, with the 8T only.
- `gui/settings-after-wizard.txt`: the favorites in the settings file. The INDX printer preset is a
  favorite in the 8T configuration only (`printer_favorite_configs`). The members that older
  versions read (`printer_favorite_presets`, `printer_favorite_config_ids`) are still written. The
  file also lists the printer configurations of the profile; the 4T is one of them, and it is not
  a favorite.
