# #683: The bridge over sparse infill averages opposite ends of its direction range

Owner decision (epic #15): option 2. Fix the wrap, and make a narrow bridge over a void cover what
the layers above it need. Two PRs, each with its own corpus run. The wrap fix never lands without
the widening.

- **Widening** (`epic/15-widen-narrow-bridge`, `a345ed590b`, "Bridges: Widen a bridge over a void
  over the layers above it").
- **Wrap fix** (`epic/15-bridge-angle-wrap`, `3cfa0d7ef1` on top of the widening, "Bridges:
  Average the bridge directions at both ends of their range as one").

Both are based on master `80209e5523`.

## Widening
In `bridge_over_infill()`, when the bridged area has no anchors (no sparse infill below, so the
bridge spans a void), the area handed to `construct_anchored_polygon` also takes the deep infill
area that the layers of the same cluster within one bridge-flow height above need, where it touches
the bridged area. One bridge layer then carries those layers. Bridges with anchors are unchanged.

## Wrap fix
`determine_bridging_angle` collects the votes of the window with ±PI shifts where the window reaches
past either end of [0.5 PI, 1.5 PI]. Before, the votes of the other end were added unshifted, so
0.5 PI and 1.5 PI averaged to PI, and the branch for a window past 1.5 PI never ran.

## Tests
`tests/fff_print/test_perimeters.cpp`, `Perimeters3` (counts bridge layers):
- "V shape, unscaled": unchanged, expects 2 bridge layers.
- "V shape, unscaled, rotated by 90 degrees" (new, widening): the same V turned about Z, expects 2.

`tests/fff_print/test_bridges.cpp`, "Bridge over a void crosses its short span" (new, wrap fix):
boxes of 0 % infill, 40 x 12 mm (bridge expected at 90 degrees) and 12 x 40 mm (expected at
0 degrees). The topmost bridge layer must be within 10 degrees.

| Build | V | rotated V | box 40 x 12 | box 12 x 40 |
|---|---|---|---|---|
| master | 2, pass | 3, fail | 2 degrees, fail | pass |
| master + wrap fix only | 3, fail | 3, fail | pass | pass |
| widening | 2, pass | 2, pass | 2 degrees, fail | pass |
| widening + wrap fix | 2, pass | 2, pass | pass | pass |

- The rows for master, the widening, and the widening with the wrap fix are in `tests-on-master.txt`,
  `tests-on-widening.txt` and `tests-on-wrap.txt`.
- The wrap fix alone was built only while debugging, and is not proposed.
- On master the V passes only through the bug, as described in #683. Its first solid layer, a
  0.5 x 12.5 mm strip over the void, is bridged at 150 degrees across the strip, and
  `construct_anchored_polygon` extends that to the whole void. Rotated by 90 degrees, the votes
  do not wrap, the bridge runs along the strip, and the next layer is bridged again.

ctest:
- widening: 22 of 22 suites pass. The `fff_print_tests` run without the scenario of the wrap fix
  passes, see `ctest-widening.txt`.
- wrap fix: 22 of 22 pass (`ctest-wrap.txt`).

## G-code corpus
The corpus and the tools are in `../e15-corpus/` (see `../132/README.md`). 50 models were sliced on
master `80209e5523` with the new tests, on the widening, and on the wrap fix.
`../e15-corpus/tools/zdiff.py` lists per layer the extrusion length per role that changes.

Widening against master (`changed-layers-widening-vs-master.txt`), 5 models:
- `i147-TPUDuckNoInfillBugSample` z 22.7 (0 % infill): the bridge covers one more line at its top
  end, 210 -> 233 mm, in the same direction (`sheets/widening-i147.png`).
- `i134` z 5.2 and `i137` z 4.6: the bridge infill changes by less than 0.3 % in the same
  directions.
- Perimeters of `i151-pi3b-hextop-stl` and support of `i160-usbadustcoverextended-grip`: these
  change by a millimetre or two from run to run, in steps the change does not touch.

Wrap fix against the widening (`changed-layers-wrap-vs-widening.txt`): two bridges change direction.
Both now cross a shorter span (`../e15-corpus/tools/blen.py` measures the bridge lines longer than
1 mm).
- `i149-hot-wheels-launcher-snug-bridges` z 28.4: 165 -> 90 degrees. The bridge now crosses the
  12.6 mm span of the rectangle instead of running along its 26.8 mm length (median line
  26.8 -> 12.6 mm; `sheets/wrap-i149.png`).
- `i133-Saxhllare-onshape_tesselated_fine` z 21.8: 120 -> 90 degrees, over a set of strips at
  different angles. The mean line is 5.4 -> 5.2 mm and the median 4.6 -> 4.1 mm
  (`sheets/wrap-i133.png`).

The rest of the changes are bridge length changes under 0.1 % (`i133`, `i134`, `i137`) and the
same run-to-run perimeter and support changes as above.

Sheets: left the base, right the head; blue the bridge infill, grey the rest of the layer
(`../e15-corpus/tools/bsheet.py`).
