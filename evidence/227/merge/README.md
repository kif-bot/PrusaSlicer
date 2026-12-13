# #227: merges of master

Branch `epic/24-227-printer-favorite-per-config`, head `961ab15aa0`.

## `first/`: merge `539639c388` of master `0d10f92d03` (with #898, #217)

Conflicts, resolved by keeping both sides:
- `AppSettingsAdvanced.hpp`: the `PrinterFavoriteConfigs` type of this branch, and the comment #898
  added to `MaterialFavoritePresets`, side by side.
- `AppSettingsAdvancedTests.cpp`: both branches appended test cases at the end; all of them are
  kept.

The other files merged automatically. `DesktopApp.cpp` runs #898's
`use_root_ids_for_material_favorites()` at startup, as on master.

Build and tests on the merge: `[preset]` (54 test cases), `AppSettingsAdvanced:*` (14),
`[FavoritePrinterConfig]` (10), `[AppConfig][Persistence]` (19), `A favorite material*` (2), all
passed. The full ctest passed 22/22 (`first/ctest.txt`).

## `second/`: merge `961ab15aa0` of master `53f5702a5a` (with #909, #903, #902)

No conflicts. Incremental build of the files that changed, then the same tests plus
`Preset Collection Evaluator`, all passed. The full ctest passed 22/22 (`second/ctest.txt`).
`summary.txt` in each folder has the exit codes.
