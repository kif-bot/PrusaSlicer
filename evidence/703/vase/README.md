# #703 rows 18–21: spiral vase set as a plain print value

Base: `master` `e6c120dae6` (built and run before the rebase; the code involved is unchanged up to `03a39a4f18`, the base of the PR).
Head: branch `epic/703-spiral-vase` `d1d5aef5f4`.

## The model

`naca_example.3mf`, the vase mode project of `prusa3d/PrusaSlicer#15578` (fork #214), saved by
PrusaSlicer 2.9.6. It is not stored here: download it from the upstream issue. Its printer (a
Creality Ender-3 S1 Pro copy) has no profile in the 3.0 bundle, so `scripts/mesh_from_3mf.py` takes
its mesh (a 240 mm tall wing).

## CLI (`before/cli-summary.txt`, `after/cli-summary.txt`)

`scripts/vase.sh <slicer> naca_example.3mf src/slic3r-shared/test/data/legacy_2_9_7_mk4s_full.ini <dir>`
slices with the default printer (Prusa CORE One) and reports, per G-code, the spiral layers: every
extrusion of a spiral layer has a Z move (written by the spiral vase filter), a flat layer has
extrusions without one. The last layer is flat in vase mode too: the spiral ends there.

The 3.0 configuration is the default one saved with `--save`, with `spiral_vase = true` set in its
print values (`scripts/set_spiral_vase.py`). The print preset keeps 2 perimeters, 15 % infill and
5 top layers.

| Case | master | head |
|---|---|---|
| 1. 2.9.7 configuration with `spiral_vase = 1` (legacy import; wing at 90 % for the MK4S) | 717 of 721 layers spiral | identical G-code (only generated ids differ) |
| 2. 3.0 configuration (`--load`), wing | **0 of 1200 layers spiral** | 1197 of 1201 layers spiral, flat only below (3 bottom layers) and the last layer |
| 2. 3.0 configuration (`--load`), 20 mm cube | **0 of 100 layers spiral**, 1072 mm of filament | 97 of 101 layers spiral, 354 mm of filament |
| 3. 3.0 3MF project of case 2 (written and sliced by the same commit) | **0 of 1200 layers spiral** | 1197 of 1201 layers spiral |
| 3. the 3MF written by master (`before/native-spiral-vase-written-by-base.3mf`), sliced by the head | – | 1197 of 1201 layers spiral (`after/cross-3mf-written-by-base.txt`) |

On master the infill and the second perimeter are on every layer, and the G-code export leaves the
spiral out on every such layer: the "vase" is an ordinary print. On the head the configuration
slices with the vase mode layer, as the vase mode of the desktop app does.

The G-code configuration block has the values of the presets, without the macro layers, on both
commits: `spiral_vase = 1`, `perimeters = 2` for cases 2 and 3, and `spiral_vase = 0`,
`perimeters = 3` for the legacy import of case 1 (pre-existing, filed separately). The geometry
above is what was printed.

`before/2-native-config-cube.gcode` and `after/2-native-config-cube.gcode` are the cube G-codes.
`after/native-spiral-vase-written-by-head.3mf` keeps `spiral_vase = true` in its print values and
adds the vase mode layer (`macro_overrides`).

## Tests (`before/tests.txt`, `after/tests.txt`)

The new tests that compile on master, run on master:
- domain `The print configuration of a printer slices spiral vase in vase mode`: fails (no vase mode layer);
- CLI `CLI slices spiral vase of a configuration file in vase mode`: fails (0 spiral layers of 100);
- fff `Base: spiral vase rejects a print mode that prints what the spiral cannot`: fails (no error); the
  head test of this check names the new error codes, master has none;
- fff `The vase mode layer prints a spiral over incompatible print values` and the shared
  `Legacy spiral_vase is converted to the vase mode layer`: pass on both (unchanged behaviour of the
  vase mode layer and of the legacy import).

On the head all of them pass, with the unit test of `Domain::apply_vase_mode_layer()`.
Full ctest on the head with `SLIC3R_TEST_REQUIRE_OFFSCREEN_GL=1`: 22 of 22 suites pass (`after/ctest.txt`).

The master run used the new test files of the head with the tests of the new API left out, plus
`scripts/test_shells_base_variant.cpp`.
