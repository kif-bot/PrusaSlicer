# #134 and #137: Bridge over gyroid infill runs along its waves

## Result
Reproduced on master `9aad4e85e6` and fixed. 2.9.7 behaves like master: on the model of #137,
2.9.7 bridges the four identical squares at 177 and 29 degrees.

The first solid layer above sparse infill is printed as a bridge (`bridge_over_infill` in
`PrintObject.cpp`, lambda `determine_bridging_angle`). Samples along the contour of the bridged
area each vote for the direction perpendicular to the nearest infill line of the layer below, and
the densest ±0.1 PI window of votes wins. Over gyroid this fails twice:
- next to the perimeters, the nearest infill lines are the anchors running along the perimeters,
  which say nothing about the waves, and most contour samples are next to the perimeters;
- the gyroid lines zigzag around the direction of the waves, so the votes spread wide and the
  narrow window picks one flank of the zigzag.

With the fix, over gyroid only, the samples are taken inside the bridged area on a 2 mm grid
(along the contour only if the area is too narrow for them), and the bridge takes the mean of the
votes, averaged with doubled angles because the directions are periodic with PI. The other
patterns are unchanged.

## Reproducer
`tests/fff_print/test_bridges.cpp`, "Bridge over gyroid infill crosses its waves": a 40 x 40 x 8 mm
box over 5 % gyroid with 2/12 mm infill anchors (the infill settings of #134), at fill angles 0 and
45 degrees. It checks that the first bridge layer is at least 75 degrees from the mean direction
of the infill below it. On master: 60 and 48 degrees (gyroid at 136 degrees bridged at 76; gyroid
at 0 degrees bridged at 48). With the fix both pass, and so do the other `[Bridging]` tests.

## G-code corpus
The corpus and the tools are in `../e15-corpus/` and are described in `../132/README.md`. This
commit is stacked on the one of #132, so base is the #132 head (`changed-layers.txt` compares the
two) and every change comes from this commit. Only models whose infill is gyroid change (some
gyroid 3MFs carry the pattern in their object settings, so the G-code footer shows the default).

Every changed layer, explained (`sheets/`, base left, head right, infill of the layer below in red):
- `i134-box-5x4-15-magnets-6x2` z 5.2 (the model of #134): the 20 compartments were bridged at
  0 degrees, along the gyroid waves; now at 90, across them. Sheet 1.
- `i137-brueckengraddurcheinander` z 4.6 (the model of #137): four identical squares were bridged
  at 179, 79, 82 and 177 degrees, two of them along the vertical waves; now all four at 10–17,
  across them. Sheet 1.
- `i138-part3.0.0-alpha11` z 9.8: the bridge ran 50 mm long strands down the narrow channels,
  along the waves; now short lines across them. z 59.75 and 59.9: diagonal -> across the
  vertical waves. Sheet 1.
- `i151-PVCOctagonLock-FloatingBridge` z 1.2: diagonal -> across the horizontal waves. The
  longer `span` (12.2 -> 18.3) is the length of the lines, which rest on a wave every few mm.
  Sheet 2.
- `i156-BridgingInThinAir` z 3.5 and 4.85: across the waves of the layer below. z 0.8 and 2.15:
  another direction across the same lattice-like gyroid phase, neutral. Sheet 3.
- `i160-SWSpacerRevB` and `i160-03chamferaddedSWSpacerRevB` z 2.4: the left patch ran along the
  horizontal waves; now across them. Sheet 3.
- `i136-Variera_Lid_bigger_2` z 1.29 and 1.62: the gyroid below is at a lattice-like phase with no
  single wave direction; neutral. z 1.91: the narrow oval ring is now bridged along the ring
  (span 9 -> 36 mm). The gyroid under the ring runs across it (`sheets/136-anchors.png`: the bridged
  area in blue, the infill anchors in red), so the new lines cross a wave every few mm, as an
  internal bridge should; they are supported by the infill, not by the walls of the ring. Sheet 2.
- `i132-Issue` z 2.4: a 2 mm disc over gyroid, 133 -> 123 degrees, neutral. Sheet 2.

## Not changed here
The window over the votes of the other patterns does not wrap correctly at the ends of its
[0.5 PI, 1.5 PI] range. Fixing that changes the bridge over the 0 % infill void of the
`Perimeters3` test, so it is left for a separate issue, #683.
