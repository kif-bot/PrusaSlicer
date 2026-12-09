# #232 and #234: Grid support on the build plate only puts pads into holes of the object

## Result
Reproduced on master `d77966b7fb` and fixed by the PR for #232 and #234 (branch
`epic/25-grid-support-object-holes`, fix `8110a22336`). 2.9.7 prints the same pads: an old bug,
not a 3.0 regression.

With grid or snug support on the build plate only, `project_support_to_grid`
(`SupportMaterial.cpp`) trims the support projected down to a layer by the area covered by the
layers below (`buildplate_covered`) instead of by the layer itself. On the first layer nothing is
below, so nothing is trimmed, and the closing of the support grid fills holes of the object with
support islands that have nothing above them.

The fix trims by the current layer as well, as is done without build-plate-only. Without
build-plate-only the trimming is the same as before.

## Project of #232 on the build plate only (first layer, z 0.2)
| master | fix | 2.9.7 |
|---|---|---|
| ![master](before/i232-first-layer.png) | ![fix](after/i232-first-layer.png) | ![2.9.7](2.9.7/i232-first-layer.png) |

First-layer support 1172.6 -> 1114.2 mm. #234 has the same cause, see `../234`.

## Test
`tests/fff_print/test_support_material.cpp`, "SupportMaterial: Grid support on the build plate
only stays out of holes of the object": a thin-walled frame with a 6x6 mm hole, surrounded by an
overhanging rim 2.7 mm above the bed, grid support on the build plate only. No first-layer support
may be in the hole. Master: 19 points of the support in the hole (`master-test.txt`); fix: passes
(`head-test.txt`). All 22 ctest suites pass with the fix.

## G-code corpus
`changed-layers.txt`, one run of master against one run of the fix:
- the issue projects of epic #25 as saved (i233 crashes on load on both, a separate problem), and
  #232 with support on the build plate only (`issue-i232bp`);
- nine standard test models with snug, grid and organic support and a 5 mm outer brim;
- three of them also with support on the build plate only and a 3 mm brim.

Changed by the fix: only the first layer of `issue-i232bp` and `issue-i234`. Layers 1 and 2 are
identical G-code (`layer-checks.txt`), and from the third layer up every run of the fix matches
a master result (`repeat-runs.txt`).

The other differences are not caused by the fix:
- `A_upsidedown-grid`, `overhang-snug`: no support on the build plate only, so the trimming is
  the same as on master. `A_upsidedown-organic`, `issue-i230`: organic support, which does not
  use the changed code. All four differ between runs of master (`../236/repeat-runs.txt`).
- `overhang-snug-bp` and layers 27–28 of `issue-i234`: repeated runs of master and of the fix give
  the same results from the third layer up (`repeat-runs.txt`).

Print test: not done (label `needs-print-test`). The change only removes first-layer support in
holes with nothing above it.
