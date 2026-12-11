# #774: a 2.x configuration with a 3.0-only key is classified as 3.0 and not migrated

- Base: `master` at `d61f8241ca`.
- Head: branch `epic/8-774-generator-line-decides` at `a2bf1ac6bae9b869482d02075572255ead06bd89`.
- Release build on Linux (x86_64). The "before" run uses the head tree with `src/slic3r-shared/src/Slic3r/Biz/Config/LegacyConfigImport.cpp` and `src/slic3r-shared/include/Slic3r/Biz/Config/LegacyConfigImport.hpp` taken from the base. These two files are the whole code change, so the new tests run on the base too.

## Reproducer
`repro.sh <slic3r-app-launcher> <output dir>`, run from the root of the source tree. It writes a 20 mm cube and four configurations, and for each one runs:

```
slic3r-app-launcher --load <name>.ini --export-gcode --output <name>.gcode cube.stl
```

The transcripts (`before/<name>.txt`, `after/<name>.txt`) have the first line of the configuration, the import report printed by the CLI, the exit code, and these options from the configuration block of the G-code.

| Configuration | Before | After |
|---|---|---|
| `issue_774.ini`: the minimal reproducer of the issue (2.9.7 line, MK4S, load 7 s, unload 3.5 s, `first_layer_solid_infill_speed = 30`) | taken as 3.0: `filament_change_time = 0`, brim `outer_only` with width 0, no warning | migrated from 2.x: `filament_change_time = 10.5`, brim width 0 turned off (`no_brim`, 5), `first_layer_solid_infill_speed = 30` kept, `check:` warning in the report |
| `key_of_3_0.ini`: the 2.9.7 fixture `legacy_2_9_7_mk4s_e2e.ini` (`first_layer_infill_speed = 37`) + `first_layer_solid_infill_speed = 30` | taken as 3.0: `filament_change_time = 0`, `first_layer_infill_speed = 37` (the 3.0 sparse speed) | migrated: `filament_change_time = 10.5`, `first_layer_solid_infill_speed = 30` kept with the warning, the 2.x `first_layer_infill_speed = 37` reported as not used (its 3.0 option is the solid speed, which the file sets) |
| `change_time_5.ini`: the fixture + `filament_change_time = 5` | taken as 3.0: 5, `first_layer_infill_speed = 37`, `first_layer_solid_infill_speed = 0` | migrated: 5 kept (not 10.5), the load and unload times say so, warning for `filament_change_time`; the 2.x first layer infill speed moved to `first_layer_solid_infill_speed = 37` |
| `no_generator_line.ini`: `key_of_3_0.ini` without its first line | taken as 3.0 | the same (unchanged: without a generator line the keys decide) |

## Tests
The new and changed tests, each run alone: `before/tests.txt` and `after/tests.txt`.

- `Legacy configuration of PrusaSlicer 2.x with a key new in PrusaSlicer 3.0 is migrated from 2.x`: fails before, passes after
- `Legacy configuration of PrusaSlicer 2.x keeps the values of its keys new in PrusaSlicer 3.0`: fails before, passes after
- `CLI slices a configuration with a key new in PrusaSlicer 3.0 and the 2.x filament times`: fails before, passes after
- `Legacy configuration without a generator line and with a key new in PrusaSlicer 3.0 is of 3.0`, and the existing tests whose fixtures were adapted (`Configuration block of PrusaSlicer 3.0 G-code is not migrated from 2.x`, `Import Config refuses G-code of PrusaSlicer 3.0`, `Legacy brim width of 0 in a 3.0 configuration is reported as the width`) and the other classification tests: pass before and after (the behaviour they guard does not change)

Full `ctest` on the head: `after/ctest.txt`, 100% tests passed, 0 tests failed out of 22.
