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
