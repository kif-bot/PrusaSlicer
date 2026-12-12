# #224 parts 1 and 2: warn about an unusual layer height or extrusion width

Branch `epic/24-224-sanity-warnings`, head 5995dc91a1, on PR #901 (10f4035ea3).

- **Base** is 10f4035ea3 (#901), not master. The changed sources (`Print.cpp`, `DisplayStrings.cpp`, CLI `ProcessActions.cpp`) are the base versions. `SlicingStatus.hpp` (new warning codes, unused by the base sources) and the tests are the head versions.
- **Head** is 5995dc91a1.
- Both were built in one Release build dir (`build`), the base first.
- Script: `scripts/job.sh`.

## Catch2 (`tests/fff_print/test_print.cpp`)

| test case | base | head |
|---|---|---|
| Validation warns about an unusual layer height or extrusion width | 12 of 33 assertions fail (`tests/base-validation.txt`) | 38/38 pass |
| A layer height up to 1.5 times the nozzle diameter slices | fails on the first `REQUIRE` (validation error) | 18/18 pass |
| Validation skips the widths of features not printed (#901) | 17/17 pass | 17/17 pass |

The slice test slices at 1.5 times the nozzle diameter (0.6 mm layers, 0.4 mm nozzle, 0.8 mm widths). It covers classic and Arachne perimeters, each plain, with ten times wide perimeters (4 mm), and with support and a raft.

Full `ctest` on the head: 22/22 suites passed (`tests/head-ctest.log`).

## Command line

These runs use the MK4S 0.4 HF profiles (0.20mm SPEED @MK4S 0.4HF, Prusament PLA) and a 20 mm cube. Script: `scripts/run-cli.sh`; transcripts: `cli/base`, `cli/head`.

| case | base | head |
|---|---|---|
| 1. layer height 0.5, every width 0.7 | error: layer height above the nozzle | **warning**, sliced (41 layers) |
| 2. layer height 0.5, profile widths (0.4-0.45) | errors: layer height, widths too low | errors: widths too low (explicit widths not above the layer height) |
| 3. layer height 0.5, automatic widths (all 0) | error: layer height | errors: widths too low, every role and support, with `layer_height` (new check of the resolved widths) |
| 4. layer height 0.7, every width 0.8 | error: layer height | error: layer height above 1.5 times the nozzle |
| 5. first layer height 0.5, first layer width 0.7 | error: first layer height | **warning**, sliced |
| 6. perimeter width 1.4 | error: width too large | **warning**, sliced |

Case 3 on the head would slice into a failure without the new check: an automatic width (0.45 mm, 0.4 mm for top infill and support) below a 0.5 mm layer height makes `Flow::with_spacing()` throw while filling.

The first layer width above ten times the nozzle diameter is still an error, raised in `ConfigValidation.cpp`. Its change is pending.
