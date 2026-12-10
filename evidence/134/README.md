# #134 and #137: Bridge over gyroid infill runs along its waves

## Result
Reproduced on master `9aad4e85e6` and fixed by #685 (head `8cee9bccd8`, commits `d7ee69419a`,
`f043d46f96` and `8cee9bccd8`, stacked on #684 at `69a2270bc2`). Rebased onto #684 `017a0af75a` as `ed602194c3`, `e5b025c7a9` and `c5a6211366`, and onto #684
`5ac826c66f` as `2ce27012ba`, `29657844f6` and `0bff69b1ac` (head), the same changes; the SHAs below
are those before the rebases, except where named. 2.9.7 behaves like master: on the model of #137,
2.9.7 bridges the four identical squares at 177 and 29 degrees.

The first solid layer above sparse infill is printed as a bridge (`bridge_over_infill` in
`PrintObject.cpp`, lambda `determine_bridging_angle`). Samples along the contour of the bridged
area each vote for the direction perpendicular to the nearest infill line of the layer below, and
the densest ±0.1 PI window of votes wins. Over gyroid this fails twice:
- next to the perimeters, the nearest infill lines are the anchors running along the perimeters,
  which say nothing about the waves, and most contour samples are next to the perimeters;
- the gyroid lines zigzag around the direction of the waves, so the votes spread wide and the
  narrow window picks one flank of the zigzag.

With the fix, if every region of the layer below with infill reaching the area the anchors are
taken from is gyroid (so every anchor is a gyroid line; regions with 0 % infill have no lines and
do not count), the samples
are taken inside the bridged area on a 2 mm grid and the bridge takes the mean of their votes,
averaged with doubled angles because the directions are periodic with PI. The contour samples and
the window are used as before when the area is too narrow for the inner samples, when the votes
show no single wave direction (their concentration, the length of the mean vector of the doubled
angles, is below 0.15; on the corpus, layers over a clear wave direction have 0.2–0.6, the
lattice-like phases of `i136` 0.03–0.08), and for all other patterns.

## Tests
`tests/fff_print/test_bridges.cpp`:
- "Bridge over gyroid infill crosses its waves": a 40 x 40 x 8 mm box over 5 % gyroid with 2/12 mm
  infill anchors (the infill settings of #134), at fill angles 0 and 45 degrees. The first bridge
  layer must be at least 75 degrees from the mean direction of the infill below it.
- "Equal bridges over gyroid infill take the same direction" (#137): four equal 20 x 20 mm boxes of
  one object. The bridge of each box must be within 10 degrees of every other and at least 75
  degrees from the waves.
- "Bridge over infill takes the direction from the pattern of the infill below": height ranges with
  grid infill below and gyroid solid layers above (the bridge must take the same direction as over
  grid alone) and the reverse (the bridge must cross the gyroid waves).
- "Bridge over infill ignores the pattern of a region with no infill": grid and rectilinear infill
  with a 0 % modifier in the middle; a gyroid modifier must give the same bridge as one of the
  infill pattern. It passes on the code of round 2 too (`bridging-tests-r3-on-r2.txt`): it guards
  the rule, it did not reproduce a failure.

Red/green: `bridging-tests-on-684.txt` runs these tests on #684: both cases of the first test
fail (60 and 48 degrees from the waves), the reverse height range fails, and the four boxes come out
at 12, 25, 178 and 1 degrees over waves at 98. The grid-below case passes on #684, which has no
gyroid estimate; it guards that the estimate is not used over other patterns.
`bridging-tests-on-head.txt`: all pass on the head `0bff69b1ac`. `master-bridging-tests.txt` is the earlier run
on master. The test of #137 checks one slice; whether the directions vary between repeated slices
of the same model (one of the observations of #137) is not verified by the test. Two
corpus runs of the same code (before and after the rebase) give the four squares of `i137` at 10,
13, 11, 17 and at 13, 10, 10, 18 degrees: within 3 degrees of each other. The corpus sliced at
`0bff69b1ac`, judged against #684 at `5ac826c66f`, reports the same layers with the same head
directions as at `c5a6211366` against `017a0af75a`.

## G-code corpus
The corpus and the tools are in `../e15-corpus/` and are described in `../132/README.md`. Base is
#684 at `69a2270bc2`, head is `f043d46f96`, so every change comes from this PR. The corpus sliced
again at `8cee9bccd8` gives the same bridge changes; the remaining differences of the raw G-code
between the two runs are the order of a few moves, in models without gyroid. `changed-layers.txt`
lists every layer the judge reports (see `../132/README.md` for what it does not report). Only
models whose infill is gyroid change (some gyroid 3MFs carry the pattern in their object settings,
so the G-code footer shows the default).

Every changed layer, explained (`sheets/`, base left, head right, infill of the layer below in red):
- `i134-box-5x4-15-magnets-6x2` z 5.2 (the model of #134): the 20 compartments were bridged at
  0 degrees, along the gyroid waves; now at 90, across them. Sheet 1.
- `i137-brueckengraddurcheinander` z 4.6 (the model of #137): the four identical squares go from
  179, 79, 177 and 90 degrees, two of them along the vertical waves, to 10, 13, 11 and 17 degrees,
  all across them.
  Sheet 1.
- `i138-part3.0.0-alpha11` z 9.8: the bridge at the top of the narrow channels was extended along
  the waves into 50 mm long strands down the channels, over sparse infill; now short lines across
  the waves at the top only, and the channels below stay sparse infill like on the layers around.
  That is why the bridge length falls from 1216 to 382 mm: `sheets/i138-z9.8-all-roles-base.png`
  and `-head.png` show the whole layer with every role. z 59.75 and 59.9: diagonal -> across the
  vertical waves. Sheet 1.
- `i136-Variera_Lid_bigger_2` z 1.29: the same direction within 3 degrees, small changes of the
  bridged area at the rim; neutral. z 1.91: the patches inside the oval ring go from diagonal to
  along the ring, across the gyroid arcs running across it; the same span (9.1 -> 9.2 mm). Sheet 2.
- `i151-PVCOctagonLock-FloatingBridge` z 1.2: diagonal -> across the horizontal waves. The
  longer `span` (12.2 -> 18.3) is the length of the lines, which rest on a wave every few mm.
  Sheet 2.
- `i156-BridgingInThinAir` z 2.15, 3.5 and 4.85: across the waves of the layer below. Sheet 3.
- `i160-SWSpacerRevB` and `i160-03chamferaddedSWSpacerRevB` z 2.4: the left patch ran along the
  horizontal waves; now across them. Sheet 3.

The layers of the previous revision of this PR that changed without a single wave direction below
(`i136` z 1.62, `i156` z 0.8, `i132-Issue` z 2.4) no longer change.

## Not changed here
The window over the votes of the other patterns does not wrap correctly at the ends of its
[0.5 PI, 1.5 PI] range. Fixing that changes the bridge over the 0 % infill void of the
`Perimeters3` test, so it is left for a separate issue, #683.

**Arc moves (2026-12-10):** the tools read only `G1`; the corpus has `G2`/`G3` arcs. The final sheets were rerun arc-aware (`*-arcs.txt`, `../e15-corpus/ARCS.md`): no verdict changes; the counts and lengths that move are listed there. Results of earlier review rounds are `G1`-only and superseded.
