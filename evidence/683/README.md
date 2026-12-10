# #683: The bridge over sparse infill averages opposite ends of its direction range

Owner decision (epic #15): option 2. Fix the wrap, and make a narrow bridge over a void cover what
the layers above it need. It comes as two PRs, each with its own corpus run. The wrap fix never
lands without the widening.

- **Widening**, #714 (`epic/15-widen-narrow-bridge`):
  - `054cc0dedb` "Bridges: Widen a bridge over a void over the layers above it";
  - `0e957510cf` "Bridges: Keep the widening of a bridge over a void to that void" (review round 1);
  - `5921481435` "Bridges: Look ahead past a layer whose bridge does not reach, and keep the widening to
    its void" (review round 2).
- **Wrap fix**, #715 (`epic/15-bridge-angle-wrap`, on top of the widening):
  - `ca76d25d2a` "Bridges: Average the bridge directions at both ends of their range as one";
  - `94656c846b` "Bridges: Average a direction window ending at its range end with the other end"
    (review round 1).
  These are `ead9f8bfe9` and `1c21dd217c` rebased onto the widening of round 2, unchanged.

Both are based on master `80209e5523`. The sections up to the corpus are from the heads before review
round 2 of the widening; see "Widening, review round 2" at the end for what changed since.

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
- `i134` z 5.2: the bridge changes by 13 mm out of 70 m, in the same direction. This layer varies
  between runs of the same build (`run-to-run.txt`).
- Perimeters and support of a few models change by a millimetre or two from run to run, in steps the
  change does not touch (`run-to-run.txt`).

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
- `i133-Saxhllare-Saxhllare` z 3.83: the bridge length changes by +0.13 %; the main direction stays
  19 degrees, while the 93-degree bin (5 %) drops out of the main directions and the 90-degree bin
  rises to 9 %.
- `i137` z 4.6 and `i134` z 2.2 and 5.2 change, but they vary just as much between runs of the
  same build (`run-to-run.txt`), so they are not changes of the wrap fix. The earlier reading of
  `i137` as a turn of 10 -> 11 degrees was such a variation.

Sheets: left the base, right the head; blue is the bridge infill, grey the rest of the layer
(`../e15-corpus/tools/bsheet.py`).

## Widening, review round 2
Review round 2 found two problems:
- The look-ahead stopped at the first layer above whose bridge height did not reach down to this
  layer. A later layer, with a greater bridge height, could still reach it. The scan now goes on up
  to the greatest bridge height of the cluster. The job of each layer sorts its candidates stably,
  so that its first candidate, which gives the bridge height, is the one the look-ahead takes.
- The widening limits applied only to the area handed to `construct_anchored_polygon`, whose lines
  can run on to anchors beyond them. The widening now takes only the parts of the void and of the
  region that the surface lies over. What it adds to the reconstructed bridge is cut to that void,
  with 2 spacings to anchor on its walls, and to the region. The bridge as without the widening is
  kept whole.

Results of `5921481435`:
- `tests-on-widening-r3.txt`: `Perimeters3` passes, the rotated V included.
- `fff-on-widening-r3.txt`: `fff_print_tests` without the scenario of the wrap fix passes
  (243 test cases).
- `changed-layers-widening-r3-vs-r2.txt`: the corpus against round 2. Only `i134`, `i137`, `i151`
  and `i160` change, and `run-to-run.txt` shows the same layers change between runs of one build.
  `i147`, the change of the widening, is identical.


Results of the stack, the wrap fix rebased onto `5921481435` (head `94656c846b`):
- `tests-on-stack-r3.txt`: `Perimeters3` and "Bridge over a void crosses its short span" pass.
- `ctest-stack-r3.txt`: 22 of 22 suites pass in one run.
- `changed-layers-stack-r3-vs-widening-r3.txt`: the corpus against the widening of round 3. The bridge
  changes of `i133-Saxhllare-onshape_tesselated_fine`, `i133-Saxhllare-Saxhllare` and `i149` are the
  same as before the rebase, to the millimetre; the rest are the run-to-run variations above.

## Widening, review round 3
Review round 3 found that smoothing the bridge (opening and closing by a spacing) ran after the
widening was cut to its limit, and could fill again a narrow gap that the cut left, such as a small
island of another region. In `20e7528513` the bridge as without the widening and the widened one
are smoothed each on its own; the widened one is then cut to the limit, opened again to drop what
the cut leaves too thin (opening only takes away), and joined to the other. The collision check
with the neighbouring bridges now sees this joined bridge. A bridge without a widening is built and
smoothed as before. The wrap fix is rebased onto it unchanged: `326b5b25d4`, `198024db7e`.

- `tests-on-widening-r4.txt`, `fff-on-widening-r4.txt`: `Perimeters3` passes, and the 243 FFF test
  cases without the wrap scenario pass.
- `tests-on-stack-r4.txt`, `ctest-stack-r4.txt`: the stack passes both scenarios and 22 of 22 suites.
- `changed-layers-r4.txt`: the widening against round 3 changes only `i134` z 2.2 and 5.2, the
  support and perimeters of the `i151` variants and the support of `i160`. `run-to-run.txt` shows
  the `i134` layers, and the same model variants and roles, varying between runs of one build. The
  stack against the widening changes the same bridges of `i133` and `i149` as before, to the
  millimetre, besides those variations.

## Widening, review round 4
Review round 4 found that the opening of the widened bridge, with mitred corners, can reach a little
past the widening limit. In `2504cd4517` the widened bridge is cut to the limit again after the
opening. The wrap fix is rebased onto it unchanged: `68be68f6ec`, `7badb36052`.

- `tests-on-widening-r5.txt`, `fff-on-widening-r5.txt`: `Perimeters3` and the 243 FFF test cases
  without the wrap scenario pass.
- `tests-on-stack-r5.txt`, `ctest-stack-r5.txt`: the stack passes both scenarios and 22 of 22 suites
  (run with one test at a time; a parallel run was stopped by the build machine's memory limit).
- `changed-layers-r5.txt`: the widening against round 4 changes only `i134` z 2.2 and 5.2, the
  perimeters of `i151-pi3b-hextop-stl` and the support of `i160`, which vary between runs of one
  build (`run-to-run.txt`). The stack against the widening changes the same bridges of `i133` and
  `i149` as before, to the millimetre, besides those variations.

**Arc moves (2026-12-10):** the tools read only `G1`; the corpus has `G2`/`G3` arcs. The final sheets were rerun arc-aware (`*-arcs.txt`, `../e15-corpus/ARCS.md`): no verdict changes; the counts and lengths that move are listed there. Results of earlier review rounds are `G1`-only and superseded.
