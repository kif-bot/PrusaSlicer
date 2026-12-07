# #572, #573, #579: import of 2.x configurations (E08 slice 1)

Base ("before"): fork master `0c6aaad790`. Fix ("after"): `497bdf5fc0` (branch
`epic/8-legacy-import-converter`).

Fixtures: configurations saved by PrusaSlicer 2.9.7 built from the public release tag
(`src/slic3r-shared/test/data/legacy_2_9_7_*.ini`): all options at their defaults, and the
Original Prusa MK4S / SL1S system presets.

Reproducer: `reproducer/LegacyImportReproTests.cpp` uses only the API that exists on the base
(`Biz::load_config_from_legacy_file()`). It was added to the base build. The fix branch has the
same cases in `src/slic3r-shared/test/Slic3r/Biz/Config/LegacyConfigImportTests.cpp`, together with
the cases for the new import report.

| Test case | Issue | before | after |
|---|---|---|---|
| Legacy single extruder retraction is imported | #572 | `retract_length` 2 instead of 0.77, `max_layer_height` 0 instead of 0.33, `min_layer_height` 0.07 instead of 0.11, `wipe` off | imported |
| Legacy first layer infill speed is the solid infill speed | #579 | `first_layer_solid_infill_speed` 0 instead of 37 | 37 |
| Legacy invalid value does not abort the import | #573 | the load fails for `perimeters = three`, an empty `printhost_authorization_type`, `layer_height = thin`, `thumbnails = 16x16/XYZ` | loaded, the value is reported, the default is used |
| Legacy import survives any broken value | #573 | 1066 of the mutated files fail to load (every value of the fixtures replaced by an empty, a non-numeric, an out-of-range or a truncated list value) | all load |
| Legacy single extruder filament overrides are not enabled | guard | passes | passes |

- `before/legacy-import-tests.txt`: the failures on the base (the first failures of each case, and
  a count of the mutation failures per fixture and value).
- `after/legacy-import-tests.txt`: all 18 `[legacy_import]` cases pass on the fix.
- `after/report-sample.txt`: the report of the MK4S configuration with values that PrusaSlicer 3.0
  cannot import as they are (hidden test case `[.legacy_import_report]`).

The whole test suite (`ctest`, 18 test executables) passes on the fix.

## Review round 1 fixes

Heads: `ad3866dd07` (the findings of round 1) and `d586e608d8` (found while testing the CLI
import of slice 2). Branch `epic/8-legacy-import-converter`.

| Finding | Test case (fix branch) | before | after |
|---|---|---|---|
| A broken number list (`retract_length = x?y`) set 0 without a report | Legacy number list that cannot be read keeps the default | 0 mm, no report | reported as invalid, 2.9.7 default 2 mm |
| `perimeters = nil` aborted the load, `ensure_vertical_shell_thickness = enabledd` asserted | Legacy nil of an option that cannot be nil is reported; Legacy vertical shell thickness of another slicer is reported | load fails / assertion | reported, the rest loads |
| The 2.x migration rewrote the configuration block of a 3.0 G-code (`filament_change_time` 12 s → 0, first layer infill speeds) | Configuration block of PrusaSlicer 3.0 G-code is not migrated from 2.x | migrated | kept as written |
| Custom G-code with a placeholder 3.0 does not have was imported silently | Legacy custom G-code using a removed placeholder is reported | not reported | reported as "check" |
| The accounting test passed for an empty report | Legacy import accounts for every key | duplicates only | every key of the file is imported, reported or a dropped default |
| A missing `brim_separation` was filled before the migration could derive it | Legacy brim separation follows the elephant foot compensation | 0 | 0.2 |
| ASCII and binary G-code inputs were not tested | Legacy G-code configuration block is imported | — | `legacy_2_9_7_mk4s.gcode` / `.bgcode` exported by 2.9.7, every key accounted for |
| The 2.x configuration block that 3.0 writes into the G-code had the 2.9.7 defaults for 13 per-extruder values of a single extruder printer (e.g. `retract_length = 2` for an MK4S that retracts 0.7 mm; the G-code moves were right) | Legacy single extruder configuration survives the configuration block of G-code | `round2/before-legacy-block.txt` (`d586e608d8` without its fix in `ConfigLegacy.cpp`) | passes |

- `round2/after-config-tests.txt`: the 26 `[legacy_import]` cases and all 39 `[config]` cases pass
  on `d586e608d8`.
- The whole test suite (`ctest`, 18 test executables) passes on the fix, run on `f83eb9d719`;
  `d586e608d8` only adds the G-code fixture case to it.

## Review round 2 fixes

Head `271742b066`. All 44 `[config]` cases and the whole `ctest` (18 test executables) pass on it.

| Finding | Test case | after |
|---|---|---|
| A number with extra text (`0.77mm`, `1,`) was imported silently | Legacy number with extra text is read as by PrusaSlicer 2.9.7 and reported | read as 2.9.7 read it (what the user printed with), reported as approximated with the value read |
| `[filament_load_time_0]` (legacy index syntax) was not found; a string literal was taken for a name | Legacy removed placeholder in the legacy index syntax is reported | reported; a string literal is not |
| Preset keys (`compatible_printers_condition`, `default_print_profile`, ...) counted as imported | Legacy preset descriptions are not imported | listed as `preset_keys` |
| An invalid `brim_separation` followed the elephant foot compensation | Legacy invalid brim separation keeps the default | 0, reported as invalid |
| With two tools and an override on the first only, the configuration block gave both tools the override | Configuration block keeps the print value of a tool without an override | `round2/before-multi-tool-block.txt` (without the fix in `ConfigLegacy.cpp`): fails; passes with it |

## Review rounds 3 and 4 fixes

Heads `be2a5a2a47` (round 3) and `a1e309e499` (round 4). All 45 `[config]` cases pass on `a1e309e499`.

| Finding | Test case | after |
|---|---|---|
| A number with extra text of a key the migration changes was reported with the migrated value (`first_layer_infill_speed = 37 mm/s` as read as 0) | Legacy number with extra text is read as by PrusaSlicer 2.9.7 and reported | the number read (37) in the explanation; the 3.0 option holding it and its value (`first_layer_solid_infill_speed = 37`, `brim_type = no_brim` for `brim_width = 0 mm`) |
| `{local filament_load_time_0 = 5}` was taken for the legacy index syntax | Legacy removed placeholder in the legacy index syntax is reported | not reported; `[option_N]` is checked in `[...]` only |
| A brace in a regex literal hid a later `[filament_load_time_0]` | same | reported |
| An exact older spelling (`first_layer_height_ratio`) got the extra-text report of the inexact value | Legacy number with extra text is reported for its own key only | not reported |

The whole `ctest` (18 test executables) passes on `be2a5a2a47`.

## Review round 5 fix

Head `a0fbffcc15`: `brim_type = no_brim` with `brim_width = 3 mm` is reported as the width 3 (test "Legacy brim width with extra text is reported as the width"); only a width of 0 is reported as `brim_type`. All 46 `[config]` cases pass on the head; the whole `ctest` (18 test executables) passed with the source of the head before its last test-only change.

## Review round 6 fix and final state

Head `53f08515ca`: a brim width is reported as `brim_type` when the migration turns the brim off (width <= 0, parsed before the migration, only when the migration runs): `-1 mm` → `brim_type = no_brim`; `0 mm` in a configuration written by PrusaSlicer 3.0 → the width 0. Review round 7: ready.

On `53f08515ca`: all 47 `[config]` cases and the whole `ctest` (18 test executables, Linux, Release) pass.
