# #136: The first solid layer above a bridge ignores the bridge direction

## Result
Reproduced on master `d77966b7fb` and fixed by #694 (`b0a87ae1e8`, `a20ea155f8` after review round 1, `235b71f353` after review round 2, `b3bf5a91e8` after review round 3, `d3270b7608` after review round 4, and `66988cd2f9` after review round 5, the head). 2.9.7 has the same code
and the same behaviour (see the triage on #136).

An internal solid layer is filled at `fill_angle`, plus 90 degrees on every other layer. Its
direction does not depend on the bridge below it. When the two happen to be close, the first solid
layer runs along the bridge lines, between them, instead of across them. On the model of #136 the
bridge at z 1.62 runs at 38 degrees and the solid layer above it at 45.

With the fix, `group_fills` (`Fill.cpp`) splits the internal solid surfaces of a layer by the
bridges of the layer below:
- the part over a bridge, grown by 3 solid spacings, is filled across that bridge;
- the split is made only when the layer's own direction is less than 60 degrees from the bridge
  (otherwise it already crosses it);
- the split is made only when the part survives a shrink by 2 spacings on each side (so it is
  wider than 4 spacings) and its lines across the bridge would be 4 mm long (see round 4 below for
  how that is measured). Shorter lines are dropped by the ensuring fill (`FillEnsuring`,
  `MAX_LINE_LENGTH_TO_FILTER`), which then fills along the contour, so the part would end up
  parallel to the bridge anyway.

The part of the surface resting on each bridge is reserved for that bridge, also when the layer
already crosses it. A part laid across one bridge grows its margin only outside the other bridges
(review round 1). A part that would be too narrow to fill (4 spacings or less) is not split off.
Where the reservation leaves a narrow strip of the rest of the surface next to a part, the parts
are trimmed back around that strip, so that the strip joins the rest of the surface instead of
going to gap fill along its length (review round 2). On a bridge, the strip is grown into the parts
until its lines can be 4 mm long; where it still cannot lay lines, the parts next to it are given
up and filled with the rest of the surface at the layer's direction (review round 3, see below).
The rest of the surface keeps the layer's direction. Parts over bridges of
different directions each cross their own bridge.

Owner decision (epic #15): the change covers the solid layer above both internal bridges (over
sparse infill) and external bridges (over air). Solid parts are inset by half a spacing like every fill, so the parts
tile without gaps.

## Tests
`tests/fff_print/test_bridges.cpp`:
- "Solid infill above a bridge over infill crosses the bridge": a 40 x 40 mm box with 15 % infill
  and 5 top solid layers. The first solid layer above the bridge must be at least 80 degrees from
  the bridge. Sections:
  - gyroid infill;
  - rectilinear infill (guards: they pass on master, where the bridge already crosses the layer);
  - grid infill;
  - monotonic solid infill.
- "Solid infill above bridges of different directions crosses each of them": two cavities with
  bridges at 90 and 0 degrees under one roof. Each part of the solid layer above must cross its own
  bridge.
- "Solid infill above a bridge keeps crossing a neighbouring bridge" (round 1): two cavities whose
  bridges, at 0 and 90 degrees, meet over a 3 mm wall, with fill angles 0 and 90. In each run, the
  layer crosses one bridge and is split over the other. It checks the middle of each cavity and the
  edge of each bridge along the wall. It is a guard: the solid layer of this model has a separate
  surface over each cavity, so the margin of one part cannot reach the other bridge, and the test
  passes on `b0a87ae1e8` too (`bridging-tests-on-previous-head.txt`). Two cavities closer together
  are bridged as one area at a single angle. The case shows on the corpus, see below.
- "Solid infill split over bridges leaves no strip too narrow to fill" (round 2, extended in
  round 3): a unit test of `split_solid_over_bridges` (declared in `Fill/SolidOverBridges.hpp`).
  A 20 x 20 mm surface, filled along X on this layer, over a bridge along X and, from `x = edge`
  on, a bridge along Y, which the layer already crosses. For the edge at 19.6, 19.2 and 14 mm, it
  runs the internal solid filler (`ipEnsuring`) on the parts and checks (the edge at 15.8 mm added
  in round 4):
  - every part survives a shrink by 2 spacings on each side, so it is wider than 4 spacings;
  - over the Y bridge (from the edge to 20 mm), the lines cross it: more than 80 % of the
    `18 mm / spacing` rows between y = 1 and 19 mm have a line at least 4 mm long reaching into it
    (round 4; before, any short segment counted), and under 2 mm of line along Y in segments over
    1 mm long (round 4; the window was empty before, and the links between line ends along the
    edge are left out);
  - over the middle of the X bridge, the lines run along Y, across it, with under 2 mm along X.

  Round 5 adds an L-shaped case: the X bridge starts at y = 8 mm and the Y bridge at x = 15.8 mm,
  so the rest of the surface has a base below y = 8 mm and a 4.2 mm leg over the Y bridge. Over the
  leg (x 15.8 to 20 mm, y 9 to 19 mm) more than 80 % of the `10 mm / spacing` rows must have a line
  at least 4 mm long reaching into it, with under 2 mm of line along Y.
  `bridging-tests-on-a20ea155f8-with-unit-test.txt` (round 2 version of the test): on `a20ea155f8`
  a 16 mm2 part of the X bridge is too narrow to fill. `bridging-tests-on-235b71f353-with-round3-test.txt`:
  on the round-2 head, 3 assertions fail: with the edge at 19.6 mm a part of 30.5 mm2 is too narrow
  to fill, and the 0.4 mm and 0.8 mm strips over the Y bridge get 2 and 4 lines across them
  instead of over 35 (gap fill along them).

`bridging-tests-on-master.txt`: the new tests on master. 7 of 126 assertions fail: the gyroid
cases, grid at 45 degrees, the two monotonic cases, and both cavities (solid at 45 degrees over
bridges at 90 and 0). `bridging-tests-on-b3bf5a91e8-with-round4-test.txt`: on the round-3 head, with the Y bridge 4.2 mm
from the edge, no row of lines crosses the strip and 157 mm of line runs along it.
`bridging-tests-on-d3270b7608-with-round5-test.txt`: on the round-4 head, in the L-shaped case no
row crosses the leg and 87.5 mm of line runs along it.
`bridging-tests-on-head.txt`: all 180 assertions pass on the head `66988cd2f9`. ctest on the head:
22 of 22 suites pass.

## G-code corpus
The corpus and the general tools are in `../e15-corpus/` and are described in `../132/README.md`.
Base is master `d77966b7fb` with the new tests (no code change); head is `66988cd2f9`.
`changed-layers.txt` is from the corpus sliced at the head. The sections "Round 2" to "Round 5"
below compare it with the earlier runs; the rest of this section describes the run at `a20ea155f8`. The corpus at `b0a87ae1e8` gives the
same counts below; the reservation of the bridge parts changes the solid infill of 5 layers by
under 12 mm each: `i131-BridgeTestQuad` z 2.8, `i132-2.5.2_main` and `i132-2.6.0_main` z 20.4,
`i133-Saxhllare-Saxhllare` z 4.128, `i142-Overhang_Flower` z 7.4 and `i156-Issue_9047` z 4.4. On
`i156`, the end of each arm of the E is a short bridge of its own: at `b0a87ae1e8` the part laid
across the long arm bridge took it over (lines at 90 degrees), now it is crossed by its own part
(about 86 degrees, across its 176-degree bridge). Both cross it (`sheets/4-neighbouring-bridges-i156.png`,
left `b0a87ae1e8`, right the head). The other differences between the two corpus runs (bridge
infill of `i134`, support of `i160-usbadustcoverextended-grip`, perimeters of `i151`) are in
steps the change does not touch and vary from run to run.

`../e15-corpus/tools/solidcross.py` (`changed-layers.txt`) looks at every layer whose solid infill
changes. It takes the solid infill within 1 mm of a bridge line of the layer below and reports the
share of it that crosses that line at 60 degrees or more. `../e15-corpus/tools/solidsheet.py`
draws the sheets (base left, head right; blue: bridge of the layer below, red: solid infill).

Out of the 105 reported layers:
- **90 improve** by 5 points or more. Most solid layers over bridges went from 0–15 % crossing to
  85–99 %. Some examples:
  - `i133-Saxhllare-Saxhllare` z 4.128: 2 -> 88 %. Its bridges run in several directions and each
    is crossed by its own part (sheet 2).
  - `i134-box-5x4-15-magnets-6x2` z 5.45: 0 -> 96 % (sheet 1).
  - `i137-brueckengraddurcheinander` z 5.0: 1 -> 98 % (sheet 1).
  - `i143-perimetersAndBridges` z 21.4: 48 -> 96 %. The square crossed its bridge before, the
    round one did not (sheet 2).
  - `i132-calicat`, `i132-Subframe`, `i138`, `i149`, `i152`, `i156`, `i159`, `i160` and others go
    the same way.
- **12 stay within 5 points.**
  - Ten are layers of `i142-Overhang_Flower`. They have only 20–40 mm of bridge in short
    petal-edge strips, too narrow to split. Their solid infill is the contour-following ensuring
    fill, which changes by a few millimetres.
  - `i132-2.6.0_main` z 20.0 has no bridge below.
  - `i136-Variera_Lid_bigger_2` z 1.622 and 1.913 show 0 % on both sides because the tool cannot
    pair this layer: the 3MF has objects with different layer heights, so the layer below is
    another object's. Checked by hand on the G-code, on the model of #136: the bridge at z 1.622
    runs at 38 degrees. The solid layer above it at z 1.913 went from 45 degrees (7 degrees from
    the bridge) to 128 degrees (90 from it). Sheet 1, first row.
- **3 get worse by 5–7 points**, all in `i142-Overhang_Flower`: z 1.0 (48 -> 41 %), z 6.6
  (48 -> 43 %) and z 7.8 (54 -> 47 %). They measure only 20–60 mm of solid near the short strips.
  - At z 1.0 and 6.6 the solid infill has the same direction histogram within a few millimetres
    per 15-degree bin. The changes are small reshapes of the contour fill next to a split elsewhere
    on the layer.
  - At z 7.8, 75 mm of solid over the 30-degree bridge is now laid at 120 degrees, across it. The
    rest of the layer stays at 30–45 degrees. The 1 mm window of the tool catches mostly the edge
    pieces around the strip, not that part.

  None of them puts solid infill along a bridge that was crossed before. These three layers were
  accepted as measurement noise by the owner (epic #15).

Unchanged by design (sheet 3):
- `i150-PolyPearl_Tower` z 2.2: the bridge strips at z 2.0 are about 2 mm wide. The solid over them
  would be shorter than 4 mm across the bridge, so it keeps the layer direction; the layer is not
  in `changed-layers.txt`. Other layers of the model, over wider bridges, do change (z 1.4–4.2).
- `i142-bridge-test-4-6-8-10` z 7.8: the bridges are 4 to 10 mm long and 3 mm wide. Solid lines
  across them would be shorter than 4 mm, and the ensuring fill would replace them with lines
  along the contour. So the layer keeps its direction, which already crosses the bridge at 45 degrees.

Other changes besides solid infill: perimeters of `i138-part` z 60.05, internal infill of `i142`,
`i150`, `i152` and the overhang of `i151-pi3b-hextop-stl`. These are the same lengths per
direction in a different order, because the split adds fill groups and changes the order of the
fills on the layer.

## Round 2 (`235b71f353`)
`changed-layers.txt` now lists 96 layers: 86 improve by 5 points or more, 7 stay within 5 points
and 3 get worse by 5 points or more. Compared with the run at `a20ea155f8`:
- 9 layers of `i142-Overhang_Flower` (z 1.8 to 5.0) are no longer changed: their solid infill is
  the same as on master. Their narrow pieces over the petal-edge strips are no longer split off.
- Some layers improve a little less than before, all still far above master: `i131-BridgeTestQuad`
  z 2.8 (14 -> 77 %, was 86 %), `i160-ClamptopRamped` z 8.52 (now 89 %, was 97 %),
  `i133-Saxhllare-onshape_tesselated_fine` z 22.0 (now 86 %, was 89 %; `i133-SaxhllareMeshed`
  z 22.0 goes from 92 % to 91 %). The parts there are trimmed back around
  narrow strips of the rest of the surface; those strips are now filled with the rest of the
  layer instead of by gap fill.
- `i147-TPUDuckNoInfillBugSample` z 21.0: 69 -> 67 % (was 79 %), 2 points and about 3 mm of line.
- The same 3 layers of `i142-Overhang_Flower` get worse: z 1.0 48 -> 35 % (was 41 %), z 6.6
  48 -> 43 %, z 7.8 54 -> 47 %. At z 1.0 the tool measures 19 to 24 mm of solid near a bridge
  strip less than 1 mm wide (`sheets/5-overhang-flower-z1.png`, master left, head right). On both
  sides the solid there is the contour-following ensuring fill along the strip; the split does
  not touch it. The direction histogram of the whole layer is the same within 4 mm per 15-degree
  bin. These are the layers the owner accepted as measurement noise.

No layer that crossed its bridge on master runs along it at the head.

## Round 3 (`b3bf5a91e8`)
Review round 3, on the round-2 head, found that a remainder of the surface on a bridge could still go to gap fill along
the bridge: with the Y bridge 0.4 mm from the edge of the surface, the remainder after the trim was
1.5 mm wide, and the filler erodes 0.9 mm on each side. With the Y bridge 0.8 mm from the edge, the
1.9 mm remainder survived the erosion, but its lines across it were all shorter than 4 mm, and the
filler drops those. The extended unit test fails both on the round-2 head (above).

`split_solid_over_bridges` now checks every part and every remainder on a bridge the way the
filler fills it: it must survive a shrink by 2 spacings, and its lines in its direction must be
4 mm long on average.
- A part after the trim that fails it is left to the rest of the surface.
- A remainder on a bridge that fails it is grown into the parts by 4 mm plus 3 spacings.
- Where a remainder on a bridge still fails it, the parts touching it are given up, again until
  no such remainder is left. Only those parts go back to the layer's direction; other parts of the
  surface stay split. If all parts are given up, the surface is filled as without the split.

`changed-layers.txt` now lists 93 layers: 82 improve by 5 points or more, 8 stay within 5 points,
and the same 3 layers of `i142-Overhang_Flower` get worse (the layers accepted as measurement
noise). No layer that crossed its bridge on master runs along it at the head.

Compared with round 2, the improvement is smaller where parts were given up. These parts sit next
to narrow strips of the surface on a bridge, which the filler cannot fill with lines across the
bridge. The layers are still at least as good as on master:
- `i134-box-5x4-15-magnets-6x2` z 5.45: as on master (was 96 %). Each compartment's part touches a strip of
  the surface on the bridge that stays too narrow for lines, so all parts are given up.
- `i133-Saxhllare-Saxhllare` z 4.128: 35 % (was 88 %); z 22.163: 26 % (was 92 %);
  `i133-Saxhllare-onshape_tesselated_fine` z 22.0: 18 % (was 86 %); `i133-SaxhllareMeshed` z 22.0:
  24 % (was 91 %); both at z 17.0: 65 and 70 % (was 88 %).
- `i152-SBVbasePRINT` z 7.8: 43 % (was 95 %); `i156-Issue_9047` z 4.4: 44 % (was 90 %);
  `i149` z 28.6: 76 % (was 95 %); `i132-2.5.2_main` and `i132-2.6.0_main` z 20.4: 80 % (was 91 %).
- `i147-TPUDuckNoInfillBugSample` z 19.6 and 21.0 and `i150-PolyPearl_Tower` z 2.4: as on master.

`sheets/6-round3-given-up.png`: round 2 on the left, round 3 on the right, for `i134` z 5.45,
`i152-SBVbasePRINT` z 7.8 and `i156` z 4.4. On `i156`, the parts of the arms of the E still cross
their bridges, while the spine and the ends of the arms, next to narrow strips, are back at
the layer's 45 degrees.

## Round 4 (`d3270b7608`)
Review round 4, on the round-3 head, found that a remainder 4.2 mm wide passed the check: its mean
line was 4.2 mm long, but the filler insets the area by half a spacing first, so all its lines came
out 3.75 mm long, were dropped, and the strip went to gap fill along the bridge. The check now
opens the area by two spacings and insets it by half a spacing, as the ensuring fill does, cuts it
with lines a spacing apart, and requires most of the length of the lines to be in lines at least
4 mm long. (In this round the rows started half a spacing inside the inset area, not at the edge of
the area as in the filler; round 5 aligns them.) The unit test covers the 4.2 mm case and counts rows of long lines (see
Tests).

`changed-layers.txt` now lists 82 layers: 78 improve by 5 points or more, 3 stay within 5 points,
and 1 gets worse: `i142-Overhang_Flower` z 7.8 (54 -> 47 %), one of the three layers accepted as
measurement noise. The other two, z 1.0 and 6.6, and six more layers of the model are no longer
changed. No layer is worse than master except that one.

Compared with round 3, the stricter check splits some layers more and some less, all still at least
as good as master:
- more: `i133-SaxhllareMeshed` z 22.0 80 % (was 24 %), `i133-Saxhllare-Saxhllare` z 22.163 64 % (was
  26 %), `i138-part3.0.0-alpha11` z 9.95 81 % (was 56 %), `i131-BridgeTestQuad` z 2.8 80 % (was 76 %),
  `i150-PolyPearl_Tower` z 2.4 24 % (was as on master);
- less: `i145-cubocalibrao` z 1.0 49 % (was 80 %), `i132-2.5.2_main` and `i132-2.6.0_main` z 20.4 70 %
  (was 80 %); `i155-toe1` z 5.4, `i160-ClamptopRamped` z 89.16 and `i160-magnet_bar` z 3.72 are as
  on master again (were 66, 31 and 48 %).

## Round 5 (`66988cd2f9`)
Review round 5, on the round-4 head, found two gaps in the check:
- It measured the whole remainder. An L-shaped remainder, with a 6.65 mm base off the bridges and
  a 4.2 mm leg over the Y bridge, passed on the long lines of its base (mostly off the bridges; only
  its rightmost 4.2 mm is over the Y bridge), while the lines of the leg
  were dropped and the leg went to gap fill along the bridge. The check now measures only the lines
  over the part of the remainder resting on a bridge: at least half of their length (in the area
  inset by half a spacing) has to be in lines at least 4 mm long. The unit test covers this case.
- Its rows started half a spacing inside the inset area; the filler starts them at the edge of the
  area's bounding box and steps across. The rows now start there too. Lines of a spacing or less,
  which the filler drops, are below the 4 mm limit anyway.

`changed-layers.txt` now lists 79 layers: 74 improve by 5 points or more, 4 stay within 5 points,
and 1 gets worse: `i142-Overhang_Flower` z 7.8 (54 -> 47 %), the accepted layer. No layer is worse
than master except that one.

The stricter check gives up the split in more places. Compared with round 4 (all still at least as
good as master):
- `i131-BridgeTestQuad` z 2.8: 36 % (was 80 %). The ring is bridged in straight segments of
  different directions, with small wedges of the rest of the surface between them. In the upper
  half of the ring the parts are given up and the layer runs at its own direction, as on master
  (`sheets/7-round5-given-up.png`, round 4 left, round 5 right; the same sheet shows
  `i133-SaxhllareMeshed`, where the whole split is given up). I did not trace which remainder fails
  the check there.
- `i133-SaxhllareMeshed` z 22.0 (was 80 %), `i133-Saxhllare-Saxhllare` z 22.163 (was 64 %),
  `i149-hot-wheels-launcher-snug-bridges` z 28.6 (was 76 %), `i147-TPUDuckNoInfillBugSample` z 21.0
  (was 71 %) and `i150-PolyPearl_Tower` z 2.4 (was 24 %) are as on master again.
- `i133-Saxhllare-onshape_tesselated_fine` z 22.0: 26 % (was 27 %).
- `i132-2.5.2_main` and `i132-2.6.0_main` z 20.0 are listed again with 0 % on both sides (no bridge
  below, see above).

## Merge with master (`6477c3caef`)
After round 6 (approved at `66988cd2f9`), master gained #714 (a bridge over a void widened over the
layers above it) and #715 (bridge directions at both ends of their range). Both add a test
scenario at the same place in `tests/fff_print/test_bridges.cpp`, the only conflict; the merge
keeps both. No other file conflicts.

- `bridging-tests-on-merge-with-master.txt`: all 184 `[Bridging]` assertions pass (13 test cases,
  with the one from #715).
- `ctest-on-merge-with-master.txt`: 22 of 22 suites pass.
- `changed-layers-merge-vs-master.txt`: the corpus sliced at the merge, judged against master
  `01f85b6718` sliced in the same tree. 82 layers: 74 improve by 5 points or more, 7 stay within 5
  points, and 1 gets worse, the accepted `i142-Overhang_Flower` z 7.8 (54 -> 47 %). No other layer
  is worse than master.

Against round 5 (judged against the older master), the differences come from the bridges that #714
widens, which changes the base too: e.g. `i138-part` z 9.6 is now 58 -> 62 % (was 84 -> 89 %),
`i133-Saxhllare-Saxhllare` z 17.165 43 -> 62 % (was 44 -> 90 %), while
`i133-Saxhllare-onshape_tesselated_fine` z 22.0 is now 15 -> 91 % (was 12 -> 26 %) and
`i149-hot-wheels-launcher-snug-bridges` z 28.6 3 -> 90 % (was as on master).

**Arc moves (2026-12-10):** the tools read only `G1`; the corpus has `G2`/`G3` arcs. The final sheets were rerun arc-aware (`*-arcs.txt`, `../e15-corpus/ARCS.md`): no verdict changes; the counts and lengths that move are listed there. Results of earlier review rounds are `G1`-only and superseded.
