# #105, #101 (CLI): --load of 2.x configurations (E08 slice 2)

Base ("before"): fork master `0c6aaad790`. Fix ("after"): branch `epic/8-legacy-import-cli`, stacked on
#581 (slice 1).

`inputs/run.sh` runs the CLI executable of the build (`slic3r-app-launcher`) with:
- `--load legacy_2_9_7_mk4s_e2e.ini`: the 2.9.7 MK4S configuration with non-default values of common
  options (`src/slic3r-shared/test/data/`), a 20 mm cube;
- `--load legacy_2_9_7_mk4s_full.ini --load inputs/print.ini`: the 2.9.7 MK4S system configuration
  and a print configuration with three values.

| | before (`before-cli.txt`) | after (`after-cli.txt`) |
|---|---|---|
| one 2.x INI | JSON parse error, exit 1 | imported, the 3 approximated values listed, G-code with `retract_length = 0.77`, `layer_height = 0.15`, `perimeters = 4`, `filament_change_time = 10.5` |
| two `--load` | `--load: At Most 1 required but received 2`, exit 114 | the later values (`layer_height = 0.1`, `perimeters = 5`) replace the earlier ones |

The lines of `after-cli.txt` about the bed model (`mk4_bed.stl`) are left out: the executable runs from the
build tree without installed resources; slicing does not use the bed model.

Tests: `CLILegacyConfigTests.cpp` (`[legacy_config]`, 5 cases) compares the configuration block of the
G-code with the block that PrusaSlicer 2.9.7 (built from the public release tag) wrote for the same
configuration and cube (`legacy_2_9_7_mk4s_e2e.expected`): every option both versions write has the 2.9.7
value, except the documented conversions listed in the test. The whole `ctest` (18 test executables) passes
on the stack.
