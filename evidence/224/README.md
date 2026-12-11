# #224 part 4: width checks for features that are not printed

Fix: branch `epic/24-224-unprinted-feature-widths`, commit e8142c30d1 ("Print: Skip the width
checks of features that are not printed"), on master dd20c77d4b. Upstream report:
`prusa3d/PrusaSlicer#4190`.

`Print::validate()` checked `top_infill_extrusion_width` and `infill_extrusion_width` of every
region, also when the region prints no top solid infill (no top solid layers, not spiral vase) or
no sparse infill (`fill_density` 0). The GUI disables these fields then, so slicing failed with an
error the user could not fix. The fix skips those two checks under the conditions the slicer uses
(`LayerRegion::prepare_fill_surfaces()`, `group_fills()`); the other widths stay checked.

## Builds
- before: Release build in which `src/libslic3r/src/libslic3r/Print.cpp` is as on master
  dd20c77d4b (the build tree also held an unrelated, unmerged change to the GUI preset favorites,
  which does not touch slicing or validation). For the unit test, the head test file was built
  against the master `Print.cpp`.
- after: Release build of the head e8142c30d1.

## Unit test
`tests/fff_print/test_print.cpp`, "Validation skips the widths of features not printed": a 20 mm
cube, 0.4 mm nozzle, 0.3 mm layer height, a width of 0.3 mm (not above the layer height).

| | before | after |
|---|---|---|
| top infill width, top solid layers 4 (control) | error | error |
| top infill width, top solid layers 0 | **error** | passes |
| same, `top_solid_min_thickness` 0.7 | **error** | passes |
| top infill width, spiral vase, top solid layers 0 (control) | error | error |
| infill width, density 15% (control) | error | error |
| infill width, density 0% | **error** | passes |
| solid infill width, top and bottom solid layers 0 (control) | error | error |

- `tests/base-test.txt`: before, 3 of 12 assertions fail (the three bold rows).
- `tests/head-test.txt`: after, all 12 assertions pass.
- `tests/head-ctest.log`: full `ctest -j4` on the head, 22/22 suites passed.

## Command line
`scripts/run-cli.sh BUILD_DIR OUT_DIR` slices `scripts/cube20.stl` (a generated 20 mm cube) with
the profiles "Prusa MK4S 0.4 HF", "0.20mm SPEED @MK4S 0.4HF" and "Prusament PLA @MK4S HF0.4@MK4S
0.4", at a 0.3 mm layer height. The transcripts keep the messages of the run without the D-Bus
and bed model noise of a headless run; for an exported G-code they add the width comments of the
header and the number of `;TYPE:` markers of top solid and internal infill.

| run | options | before | after |
|---|---|---|---|
| 1-top-off | `--top-solid-layers 0 --top-solid-min-thickness 0 --top-infill-extrusion-width 0.3` | error | sliced, no top solid infill |
| 2-top-on | `--top-solid-layers 4 --top-solid-min-thickness 0 --top-infill-extrusion-width 0.3` | error | error |
| 3-sparse-off | `--fill-density 0% --infill-extrusion-width 0.3` | error | sliced, no internal infill |
| 4-sparse-on | `--fill-density 15% --infill-extrusion-width 0.3` | error | error |

The error in every failing run: "Extrusion width is too low to be printable at current layer
height. See config keys: top_infill_extrusion_width" (or `infill_extrusion_width`). Transcripts:
`before/`, `after/`.
