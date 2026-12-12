# #227 review round 1

Head `fb33221928` (r0 was `5c92cb4610`), on master `bed1d7bd2c`. Commits of this round:
- `39145f1b93` Preset: Unstar a printer favorite of an older version with all its configurations (B1)
- `1d07a1c621` Preset: Keep a printer of the welcome wizard a favorite when it is added twice (S2, N1, N5)
- `fb33221928` Desktop: Name a setting which could not be read only once (N2)

## B1: the configurations the star of the printer list passes

The star (`LogicalPrinterSettingsButton`, which nothing creates today) collected the printer
configurations of its printer preset from `printer_presets()`. That list holds the printer presets
of the selected configuration only. A favorite of an older version, unstarred in the selected
configuration, then lost its star in the other configurations too. The star now passes
`PresetInteractor::printer_preset_config_ids()`, which lists every configuration of the bundle
that has the printer preset.

Test "A printer favorite of an older version unstarred in one configuration stays in the others"
(`PresetStatePersistenceTests.cpp`) uses the bundle of the application, with the CORE One INDX 8T
selected.

- `before/b1-reproducer.txt`: r0 sources, with the test collecting the configurations the way the
  r0 star did (`inputs/b1-reproducer-r0.cpp`). The list lacks the 4T, and after unstarring the 8T
  the 4T is no longer a favorite. Two checks fail.
- `after/b1.txt`: the head, with the new accessor. It passes.

## Other tests on the head

- `after/wizard.txt`: the welcome wizard adds the same printer twice and it stays a favorite. A
  second configuration of its preset is added, and an addition without a configuration does not
  widen a favorite. On r0 the guard was in the dialog and was not testable; there is no red run.
- `after/pin.txt`: the blind spot of the check for changes by an older version, pinned.
- `after/favorite-printer-config.txt`: `[FavoritePrinterConfig]` (10 test cases).
- `after/appsettingsadvanced.txt`: `AppSettingsAdvanced:*` (13 test cases).
- `after/persistence.txt`: `[AppConfig][Persistence]` (19 test cases).
- `after/ctest.txt`: the full test suite, 22/22 passed.
- `summary.txt`: the exit codes. `inputs/job.sh` is the script that produced them.
