# #224 policy, round 2

Head 6ad6b8aade ("CLI: Expect a warning for a first layer width above ten times the nozzle") on 24f57fd58b ("Print: Warn about a first layer width above ten times the nozzle"), stacked on #901 (10f4035ea3).

- **Base:** a mix of earlier commits, built with the head tests:
  - `Print.cpp` of a5d9ec9d2d, before the check of the resolved widths.
  - `ConfigValidation.cpp`, `SlicingStatus.hpp` and `DisplayStrings.cpp` of c94de12ab9, where a first layer width above 10 times the nozzle is still an error.
- **Head:** 24f57fd58b. The first full `ctest` had 21 of 22 suites passing. The one failure was a stale CLI case, fixed in 6ad6b8aade.
- **Build:** one Release build dir (`build`). Scripts: `scripts/run.sh` for base, head and full `ctest`; `scripts/run2.sh` for the CLI test fix.

## Catch2

| test case | base | head |
|---|---|---|
| Automatic widths below a layer height of 1.1 times the nozzle diameter are refused | 2 of 2 fail | 1/1 |
| Validation warns … / section "first layer extrusion width of 11 times the nozzle diameter" | 4 of 6 fail | 6/6 |
| `[ConfigValidation]` | 131/131 | 131/131 |
| `[Print]` (all validation and slicing cases of #224 and #901) | – | 127/127 |
| CLI `[config_validation]` (6ad6b8aade) | – | 56/56 |

- **Automatic widths at 1.1 times the nozzle:** the layer height is 0.44 on a 0.4 nozzle and every width is automatic.
  - Base: validation passes, then slicing throws `Invalid spacing supplied to Flow::with_spacing()` (`tests/base-auto-1.1.txt`).
  - Head: validation refuses it. There are two errors, `InsufficientExtrusionWidth` on `top_infill_extrusion_width` and on `support_material_extrusion_width`. Both default to 1 times the nozzle, 0.4, which is below 0.44.
  - This is the derived rule: the 1.5 times limit holds only when the widths are above the layer height.
- **First layer width of 11 times the nozzle** (4.4 mm and 1100%):
  - Base: an error, with no warning.
  - Head: a warning, `ExtrusionWidthAboveUsual` on `first_layer_extrusion_width`, with no error.

## Full `ctest`

- At 24f57fd58b: 21/22 suites passed (`tests/head-ctest-24f57fd58b.log`). The failing suite was `slic3r-app-cli-tests`, case "CLI refuses values out of the range of their definitions": it still expected `first_layer_extrusion_width = 5` to be refused.
- At 6ad6b8aade: that case moved to its own test, which expects the warning, exit code 0 and written G-code. `slic3r-app-cli-tests` passed (`tests/head2-ctest-cli.log`).
- 6ad6b8aade changes only that test file, so the other 21 suites still apply.

## Command line

A 20 mm cube with the MK4S 0.4 HF profiles. Script: `scripts/run-cli.sh`. Transcripts: `cli/base`, `cli/head`.

| case | base | head |
|---|---|---|
| first layer width 4.4 (11 times) | error: width too large, no G-code | warning `first_layer_extrusion_width`, sliced (100 layers) |
| layer height 0.44, automatic widths | warning on `layer_height`, then `Flow::with_spacing()` throws: "Fatal slicing error", exit 1 | errors: width too low, `top_infill_extrusion_width` and `support_material_extrusion_width`, exit 1 |
| perimeter width 1.4 (3.5 times) | warning `perimeter_extrusion_width`, sliced | warning `perimeter_extrusion_width`, sliced |
| layer height 0.7 (1.75 times), widths 0.8 | error: layer height above 1.5 times the nozzle | error: layer height above 1.5 times the nozzle |
