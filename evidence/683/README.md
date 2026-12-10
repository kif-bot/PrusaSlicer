# #683: The bridge over sparse infill averages opposite ends of its direction range

Owner decision (epic #15): option 2. Fix the wrap, and make a narrow bridge over a void cover what
the layers above it need. It comes as two PRs, each with its own corpus run. The wrap fix never
lands without the widening.

- **Widening**, #714 (`epic/15-widen-narrow-bridge`):
  - `054cc0dedb` "Bridges: Widen a bridge over a void over the layers above it";
  - `0e957510cf` "Bridges: Keep the widening of a bridge over a void to that void" (review round 1).
- **Wrap fix**, #715 (`epic/15-bridge-angle-wrap`, on top of the widening):
  - `ead9f8bfe9` "Bridges: Average the bridge directions at both ends of their range as one";
  - `1c21dd217c` "Bridges: Average a direction window ending at its range end with the other end"
    (review round 1).

Both are based on master `80209e5523`. All results below are from these heads.

## Widening
This applies in `bridge_over_infill()` when the bridged area has no anchors (no sparse infill below,
so the bridge spans a void). The area handed to `construct_anchored_polygon` then also takes the
area that the candidates of the layers above need, if all of the following hold:
- the layers above are in the same cluster, within the bridge height their own jobs use to leave
  out the bridges below them;
- the candidates are of the same region;
- the part of that area lies in the deep infill area, over the void of the layer below (internal
  surfaces without infill lines) and within this region on this layer;
- the part overlaps the bridged area. Whole parts are taken, with their holes.

One bridge layer then carries those layers. Bridges with anchors are unchanged.

## Wrap fix
`determine_bridging_angle` sums the votes of the window. Wherever the window reaches past an end of
[0.5 PI, 1.5 PI], or ends exactly at one, it also takes the votes at the other end, shifted by ±PI.
Before:
- the votes of the other end were added unshifted, so 0.5 PI and 1.5 PI averaged to PI;
- the branch for a window past 1.5 PI never ran.

## Tests
`tests/fff_print/test_perimeters.cpp`, `Perimeters3`, counts bridge layers:
- "V shape, unscaled": unchanged, expects 2 bridge layers.
- "V shape, unscaled, rotated by 90 degrees" (new, widening): the same V turned about Z, expects 2.

`tests/fff_print/test_bridges.cpp`, "Bridge over a void crosses its short span" (new, wrap fix),
uses boxes of 0 % infill:
- 40 x 12 mm, with the bridge expected at 90 degrees;
- 12 x 40 mm, with the bridge expected at 0 degrees.

The topmost bridge layer must be within 10 degrees of the expected direction.

| Build | V | rotated V | box 40 x 12 | box 12 x 40 |
|---|---|---|---|---|
| master | 2, pass | 3, fail | 2 degrees, fail | pass |
| master + wrap fix only | 3, fail | 3, fail | pass | pass |
| widening | 2, pass | 2, pass | 2 degrees, fail | pass |
| widening + wrap fix | 2, pass | 2, pass | pass | pass |

- The rows for master, the widening, and the widening with the wrap fix are in
  `tests-on-master.txt`, `tests-on-widening.txt` and `tests-on-wrap.txt`.
- The wrap fix alone was built only while debugging, and is not proposed.
- On master the V passes only through the bug described in #683. Its first solid layer, a
  0.5 x 12.5 mm strip over the void, is bridged at 150 degrees across the strip, and
  `construct_anchored_polygon` extends that to the whole void. Rotated by 90 degrees, the votes do
  not wrap, the bridge runs along the strip, and the next layer is bridged again.

ctest:
- **widening:** `fff_print_tests` passes without the scenario of the wrap fix, which only the wrap fix
  passes. The other 21 suites are the same code as on the stack (`ctest-widening.txt`).
- **wrap fix on top of the widening:** 22 of 22 suites pass in one run (`ctest-wrap.txt`).

## G-code corpus
The corpus and the tools are in `../e15-corpus/` (see `../132/README.md`). 50 models were sliced on
three builds: master `80209e5523` with the new tests, the widening, and the wrap fix.
- `../e15-corpus/tools/zdiff.py` lists per layer the extrusion length per role that changes.
- `bridge-directions.txt` has, for every layer whose bridge infill changes, the main directions of
  the bridge lines in 1-degree bins with their share of the length, and the mean and median length
  of the lines over 1 mm (`../e15-corpus/tools/bdir.py`). For an even count of lines, the median
  is the upper of the two middle values.

**Widening against master** (`changed-layers-widening-vs-master.txt`):
- `i147-TPUDuckNoInfillBugSample` z 22.7 (0 % infill): the bridge covers one more line at its top
  end, 210 -> 233 mm, in the same direction, 159 degrees (`sheets/widening-i147.png`).
- `i134` z 5.2: the bridge changes by 13 mm out of 70 m, in the same direction.
- Perimeters and support of a few models change by a millimetre or two from run to run, in steps the
  change does not touch.

**Wrap fix against the widening** (`changed-layers-wrap-vs-widening.txt`). Two bridges change their
main direction, and both now cross a shorter span:
- `i149-hot-wheels-launcher-snug-bridges` z 28.4: 176 -> 90 degrees. The bridge now crosses the
  12.6 mm span of the rectangle instead of running along its 26.8 mm length. The median line goes
  26.8 -> 12.6 mm (`sheets/wrap-i149.png`).
- `i133-Saxhllare-onshape_tesselated_fine` z 21.8: 123 -> 103 degrees, over a set of strips at
  different angles. The mean line goes 5.4 -> 5.2 mm and the median 4.6 -> 4.1 mm
  (`sheets/wrap-i133.png`).

Smaller changes:
- `i133-Saxhllare-Saxhllare` z 16.89: one of its bridges turns 112 -> 107 degrees, with the same line
  lengths.
- `i137` z 4.6: one of its bridges turns 10 -> 11 degrees.
- The bridge lengths of `i133-Saxhllare-Saxhllare` z 3.83 (+0.13 %), `i134` and `i137` change by
  0.13 % or less, in the same directions.

Sheets: left the base, right the head; blue is the bridge infill, grey the rest of the layer
(`../e15-corpus/tools/bsheet.py`).
