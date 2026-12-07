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
