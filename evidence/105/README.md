# #105, #101 (CLI): --load of 2.x configurations (E08 slice 2)

Before: fork master `0c6aaad790` (the base of the stack). After: `164cf6e92562c54afe5e2df3b534201da403a114` (PR #593, stacked on #581 at
`53f08515ca`).

## CLI executable

`inputs/run.sh` runs the CLI executable of the build (`slic3r-app-launcher`, Linux, Release). Staging:
a folder `e08ev/` next to the build folder `build-prusaslicer3-u26/` of the source tree, with
`run.sh`, `print.ini` (from `inputs/`), `cube.stl` (a 20 mm cube), and from
`src/slic3r-shared/test/data/` of the fix: `legacy_2_9_7_mk4s_e2e.ini`, `legacy_2_9_7_mk4s_full.ini`,
`legacy_2_9_7_mk4s.gcode`, `legacy_2_9_7_mk4s.bgcode` (exported by PrusaSlicer 2.9.7 from
`legacy_2_9_7_mk4s_e2e.ini`).

| --load | before (`before-cli.txt`) | after (`after-cli.txt`) |
|---|---|---|
| one 2.x INI | JSON parse error, exit 1 | imported, the 3 approximated values listed; G-code with `retract_length = 0.77`, `layer_height = 0.15`, `perimeters = 4`, `filament_change_time = 10.5` |
| two INIs | `--load: At Most 1 required but received 2`, exit 114 | the later values (`layer_height = 0.1`, `perimeters = 5`) replace the earlier ones |
| 2.9.7 ASCII G-code | JSON parse error, exit 1 | imported, same values as the INI |
| 2.9.7 binary G-code | JSON parse error, exit 1 | imported, same values as the INI |

The lines of `after-cli.txt` about the bed model (`mk4_bed.stl`) are left out: the executable runs from
the build tree without installed resources; slicing does not use the bed model.

## Tests

`CLILegacyConfigTests.cpp` (`[legacy_config]`, 6 cases) compares the configuration block of the G-code
with the block that PrusaSlicer 2.9.7 (built from the public release tag) wrote for the same
configuration and cube (`legacy_2_9_7_mk4s_e2e.expected`): every option both versions write has the
2.9.7 value, except the documented conversions listed in the test.

Review round 1: `before-review-round-1.txt` is the output of the four new cases (different printer
technologies, 2.x with 3.0, thumbnails replaced by a later file, fewer extruders than the printer) built
with the source of `a61f9c74f3`: all fail (the extruder case on an out-of-range index). All pass on the
fix.

On `164cf6e92562c54afe5e2df3b534201da403a114`: all 55 `[config]` cases, the 6 `[legacy_config]` cases and the whole `ctest` (18 test
executables) pass.
