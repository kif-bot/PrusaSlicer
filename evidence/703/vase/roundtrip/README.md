# #703 / #771: a plain spiral vase in saved files (`--save` / `--load` round trip)

Decision (coordinator, option 1): the vase mode layer is applied only to the configuration that is
sliced. `--save`, Export Config (#776, which writes the `--save` JSON) and the 3MF writer store what
the user set: a plain `spiral_vase = 1` and no added layer.

- Before: master `3d958113f3` + #771 round 1 (`8dada488ba`), run by the coordinator.
- After: #771 head `1fa27ba13a` on master `164688ef92`
  (`Config: Save a plain spiral vase as it was set`).

`scripts/rt.sh <slicer> legacy_2_9_7_mk4s_full.ini <out>` (the coordinator's script; the after run
adds a comparison of the G-code commands without comments) slices a 20 mm cube with the default
printer (Prusa CORE One):

- Case A: the default 3.0 configuration with a plain `spiral_vase = true` in its print values
  (`set_spiral_vase.py`): direct slice, `--save`, slice of the saved JSON, second `--save`.
- Case B: the 2.9.7 configuration of the MK4S with `spiral_vase = 1` (legacy import), the same steps.

| | before | after |
|---|---|---|
| A: `--save` JSON | `print_settings.spiral_vase = true` **plus an added** `macro_overrides["com.prusa3d.slicer.printmodes.vase_mode"]` | `print_settings.spiral_vase = true`, no `macro_overrides` (what was set) |
| A: direct slice vs slice of the saved JSON | same toolpaths | same toolpaths (1983 G-code commands identical) |
| B: `--save` JSON | `spiral_vase = false` + the vase mode layer | unchanged: `spiral_vase = false` + the vase mode layer |
| B: direct slice vs slice of the saved JSON | same toolpaths | same toolpaths (1318 G-code commands identical) |
| G-code commands, before vs after | | identical for A-direct, A-roundtrip, B-direct, B-roundtrip |

The G-code files differ only in generated ids and the date of the metadata block. A second `--save`
of the saved JSON differs only in `preset.hw_config.config_id` for case A, on both commits (a
generated id, not related to vase mode).

## Tests (`tests/`)

On the head (`tests/tests.txt`): domain `[FDMConfig]`, fff `[SpiralVase]`, CLI
`CLI slices spiral vase of a configuration file in vase mode` (with `--save` and 3MF: plain value, no
layer, same G-code commands), CLI `CLI saves the vase mode of a PrusaSlicer 2.x configuration as the
vase mode layer` (case B), CLI `[legacy_config]`, shared `Legacy spiral_vase is converted to the vase
mode layer` and `[3mf]`: all pass. Full ctest with `SLIC3R_TEST_REQUIRE_OFFSCREEN_GL=1` (`-j4`):
22 of 22 suites pass (`tests/ctest.txt`).

Old-head variant (`tests/old-head-variant/`): the same tree with the configuration file and the 3MF
writer back on `build_print_config()` (`variant.txt`), which is the behaviour of the round 1 head.
The CLI test of case A fails twice: the `--save` JSON (line 395) and the 3MF (line 423) have the
vase mode layer. Everything else passes there, as expected: the G-code was the same before, and
case B does not change. The domain check of `build_saved_config()` needs the new function, so it
cannot run on the old head.
