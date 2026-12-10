# #703: configuration values that 2.9.7 rejected are sliced

Base: `master` `80209e5523` (the code involved is unchanged up to `a37dad5526`, the base of the PR).
Head: the PR branch `epic/703-config-validation`.

## CLI (`before/`, `after/`)

`scripts/repro.sh <slicer> <dir>` slices a 20 mm cube (`before/cube.stl`) with the default printer and each value of the issue. `summary.txt` lists the exit code, whether G-code was written, the extrusion moves with negative E and the total E.

| Case | master | head |
|---|---|---|
| default | exit 0, E 1451 mm | exit 0, E 1451 mm |
| `--extrusion-multiplier -1` | exit 0, 3833 moves with negative E | exit 1, "A setting must be greater than zero." |
| `--filament-diameter 0.2` | exit 0, E 95529 mm | exit 1, "Filament diameter must be at least 1 mm." |
| `--bridge-flow-ratio 0` | exit 134, `terminate` on `FlowErrorNegativeFlow` | exit 1, "A setting must be greater than zero." |
| `--extruder-clearance-radius 0 --extruder-clearance-height 0 --complete-objects --duplicate 2` | exit 0 | exit 1, both keys reported |
| `--perimeters -2` | exit 0 | exit 1, "Allowed range: 0 to 10000" |
| `--infill-every-layers 0` | exit 0 | exit 1, "Minimum: 1" |
| `--layer-height 0` | exit 1, "Layer height too small" | exit 1, range error and "Layer height too small" |

## Desktop app (`gui/`)

`scripts/gui-steps.sh <build dir> gui/extrusion-multiplier-minus-1.3mf <dir>` opens the project (a cube on the Prusa CORE One with `extrusion_multiplier = -1`) headless with the test server, clicks Slice and captures the screen.

- master: `gui/before-sliced.png`, the bed is sliced and Export is offered.
- head: `gui/after-invalid-settings.png`, the invalid settings dialog names `extrusion_multiplier`, the bed is marked invalid and Slice is disabled.

## Tests

- `before/unit-tests-on-master.txt`: the new `[ConfigValidation]` fff tests on master, with `scripts/test_config_validation_base.cpp` (the same cases, adapted to the error codes master has): 18 of 45 assertions fail.
- `tests/`: on the head, the fff `[ConfigValidation]` tests, the CLI `[config_validation]` tests, the domain range test, the shipped presets test (71106 preset checks, 203 printer/print compositions, no failure), the perimeter tests and the full ctest (22 of 22 suites pass, with `SLIC3R_TEST_REQUIRE_OFFSCREEN_GL=1`).
- `scripts/each-case.sh` runs each test case of a binary in its own process; on the head all 249 fff test cases pass.

## Round 1 (`r1/`)

Base: `master` `7a5c142bc5`. Head: `5e5fd04d0a` (`epic/703-config-validation`).

### CLI (`r1/before-master/cli/`, `r1/after/cli/`)

`r1/scripts/repro-r1.sh <slicer> <dir>` slices the 20 mm cube with the default printer and each value of the review round.

| Case | master | head |
|---|---|---|
| default | exit 0, E 1451 mm | exit 0, E 1451 mm |
| organic supports, `--support-material-extrusion-width -0.5` | exit 134, `terminate` on `FlowErrorNegativeSpacing` | exit 1, "A setting is out of its allowed range. Minimum: 0" |
| organic supports, `--support-material-extrusion-width 0.01` | exit 134, `terminate` on `FlowErrorNegativeSpacing` | exit 1, "No valid extrusion flow results from the current settings." |
| `--wipe-tower-width 0` (single material, no wipe tower) | exit 0 | exit 0 (the r0 head rejected it) |
| `--first-layer-extrusion-width 5` | exit 0 | exit 1, "Extrusion width is too large to be printable with the nozzle diameter." |
| `--solid-infill-speed 0 --first-layer-solid-infill-speed -10%` | exit 0 | exit 1, "Minimum: 0" for `first_layer_solid_infill_speed` |
| `--fill-density 100% --fill-pattern lightning` | exit 0, E 1368 mm | exit 1, "The selected fill pattern is not supposed to work at 100% density." (`fill_pattern`, `fill_density`) |
| `--fill-density 100% --fill-pattern rectilinear` | exit 0, E 3452 mm | exit 0, E 3452 mm |

`r1/after/r0-cases/`: the round 0 cases on the head, all still rejected with exit 1.

### Tests

- `r1/before-master/fff-round1.txt`: the new fff cases on master (`r1/scripts/test_config_validation_base.cpp`, "Round 1" test case with the master error codes): 5 of 16 assertions fail.
- `r1/before-master/shared-*.txt`: the new `BackgroundProcess` tests on master. A throwing update escapes the `BackgroundProcess` constructor, both organic support widths throw `FlowErrorNegativeSpacing` out of `SlicingInteractor::update_process()`, and a `std::runtime_error` in the slicing thread aborts the test binary (exit 134, #723).
- `r1/tests/`: on the head, fff `[ConfigValidation]` (95 assertions, 9 test cases), CLI `[config_validation]` (56 assertions, 6 test cases), shared `[ConfigValidation]` (4 test cases: the shipped presets with 71106 raw preset checks and 203 printer/print compositions through `Print::update()`, no preset rejected; the three `BackgroundProcess` tests), domain (74 test cases) and the full ctest with `SLIC3R_TEST_REQUIRE_OFFSCREEN_GL=1` (22 of 22 suites pass).
- `r1/scripts/`: the scripts of the runs (`DEPS_PREFIX` is the prefix of the dependencies).

## Round 2 (`r2/`)

Base: `master` `28e1fe1444` (includes #733). Head: `7e551ec21e`.

- `r2/tests/fff-config-validation.txt`: fff `[ConfigValidation]`, 135 assertions in 12 test cases. New in this round:
  - "The values of a tool the print does not use are not checked": tool 2 overrides `fill_density` with a sparse pattern. On an unused tool, `100%` and `150%` pass and `100%` slices. When tool 2 prints the infill, they are rejected with `tool_indices` {1} (tool 2).
  - "A print value invalid for every tool names no tool".
  - "A change of a value as it is set only is checked on the next update": `10%` to `-10%` of an automatic solid infill speed.
  - Firmware retraction with a filament `wipe` override is rejected.
- `r2/tests/`: CLI `[config_validation]` 56 assertions in 6 test cases, shared `[ConfigValidation]` 4 test cases (shipped presets: 71106 raw preset checks, 203 compositions, none rejected), domain 74 test cases. All pass.
- `r2/tests/ctest-full.txt`: the full ctest with `SLIC3R_TEST_REQUIRE_OFFSCREEN_GL=1`, run separately with `-j2` (the run inside `r2/scripts/r2.sh` was stopped by the memory limit of the build server): 22 of 22 suites pass.
- `r2/after/cli/`: the round 1 CLI cases on the head, unchanged from round 1.
