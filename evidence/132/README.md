# #132: Bridge over a cavity runs along its long side

## Result
Reproduced on master `9aad4e85e6` and fixed by #684 (head `5ac826c66f`, commits `449435f419`,
`69a2270bc2`, `47ef20e3af`, `017a0af75a` and `5ac826c66f`) for cavities whose walls are thinner than the perimeters. 2.9.7 behaves like master (`prusa3d/PrusaSlicer#10533` was reported against 2.6).

The direction of an external bridge is chosen by `detect_bridging_direction` across the floating
edges of the bridge (`merge_bridges` in `LayerRegion.cpp`). An edge counted as anchored only where
the bridge expands into the shells. Where the walls of a cavity are thinner than the perimeters,
the perimeters of the ceiling reach over the cavity and its bridge borders them directly, with
nothing to expand into. All of its edges were floating and the direction came out of the edge
lengths alone: over an elongated cavity, along it.

With the fix, an edge within one bridge extrusion spacing (of the solid infill bridge flow the
bridge is printed with) of the supported part of the layer below (`lower_layer_covered`, or the
lower slices) is anchored too. The support under the layer is grown towards the bridge edges
through the material of the layer only, in steps of at most 0.05 mm (at least four), each clipped
to the slices of the layer: a support beside the bridge, across a gap, does not carry it, even when
it continues up through the layer or joins the bridge's island elsewhere. Gaps narrower than 0.05 mm
do not survive slicing with the default `slice_closing_radius` (0.049 mm). A bridge with all edges anchored gets the minor
principal axis of its area, which is the short side.

## Tests
`tests/fff_print/test_bridges.cpp`, "Bridge over a cavity enclosed by the perimeters spans the
short side", the reproducer: a closed box with a 40 x 10 mm cavity whose 0.6 mm walls are thinner than the two
perimeters. On master the first layer of the ceiling is bridged at 0 degrees, along the cavity,
and the check fails (`master-bridging-tests.txt`, which also has the two failures of the test of
#134 and #137); with the fix it passes, as do the other `[Bridging]` tests (`bridging-tests-on-head.txt`).

"Bridge between posts is not anchored by supports beside it", the negative control: a 28 x 8 mm
roof on two posts at its ends, with rails along both long sides, 0.25 mm away from the roof, either
as high as the posts, continuing up along the roof, or continuing up and joined to the roof and a
post at one end; with 0, 1 or 2 perimeters and 0.45 or 0.8 mm solid infill. And 0.20 mm away, with
a 0.8 mm nozzle and 0.9 mm solid infill, separate or joined, with 0 or 1 perimeter. The bridge must run
from post to post. The rails ending below the roof failed on the
first revision of this PR (`449435f419`, `rails-test-on-previous-head.txt`), the rails continuing
up along the roof failed on the second (`69a2270bc2`, `rails-through-test-on-round2-head.txt`),
the joined rails on the third (`47ef20e3af`, `rails-joined-test-on-round3-head.txt`), the 0.20 mm
slots without perimeters on the fourth (`017a0af75a`, `rails-slot-test-on-round4-head.txt`: its
four growth steps of 0.21 mm crossed the slot); all pass on the head. A sweep of the rails continuing up
along the roof over slot widths 0.1, 0.15, 0.2, 0.3 and 0.5 mm, separate or joined, 0–2 perimeters
and nozzle / solid infill widths 0.4 / 0.45, 0.6 / 0.7 and 0.8 / 0.9 mm (90 cases) gives the same bridge direction on the head as on master, 0 degrees in
every case.

A scan over wall widths 0.4, 0.5, 0.6, 0.7, 0.8, 0.9 and 1.2 mm and cavity widths 5, 10 and 20 mm
(40 mm long, two perimeters): master bridges the ceiling at 0 degrees, along the cavity, for every
wall below 0.9 mm, and at 90 degrees from 0.9 mm up, where a strip of shell over the wall is left
for the bridge to expand into. With the fix it is 90 degrees for all of them.

## G-code corpus
`../e15-corpus/` lists the models (`models.md`, attachments of the upstream reports of the E15,
E16 and E17 issues) and the tools. `tools/corpus.sh` slices each model with its own 3MF
configuration, or with the XL set it names when that fails. `tools/judge.py base.gcode head.gcode`
prints each layer where the bridge infill changes: the dominant direction, `span` (the
length-weighted mean length of the bridge segments, a measure of how far the bridge lines reach)
and, for orientation, the dominant direction of the sparse infill below. `tools/sheet.py` renders
the changed layers, base left and head right, with the bridge infill in blue.

Base: master `9aad4e85e6`. Head: `449435f419`; the corpus sliced again with `69a2270bc2`, `47ef20e3af` and
`017a0af75a` and `5ac826c66f` gives the same bridge changes (only `i151-pi3b-hextop`, left out below, differs). `changed-layers.txt` is the
full list of what the judge reports. The judge compares, per layer, the dominant direction of the
bridge infill and the distribution of its directions; it does not report a layer whose bridges
keep those within its thresholds (10 degrees, total variation 0.25) even if a small island among
them changes, and it reads any positive `E` as extrusion. The statements below are about the
reported layers. One model
(`i151-pi3b-hextop`) is left out: its 3MF and STL had the same output name, so the recorded runs
hold whichever finished last.

Every reported layer, explained:
- `i132-2.5.2_main` and `i132-2.6.0_main`, z 20.2 (projects attached to a comment on the upstream report): the stadium shaped
  ceiling is bridged across its 35 mm side instead of diagonally; span 35.7 -> 25.1. Sheet 1.
- `i142-Overhang_Flower`, z 0.4–8.0 (38 layers): the thin arcs along the petals were bridged along
  the arc (span about 4 mm); they are now bridged across it (span 1 mm). At z 1.2 the pads between
  the petals turn too, at similar spans. Sheet 1.
- `i145-cubocalibrao` z 0.8: span 7.5 -> 5.7, across the region. Sheet 2.
- `i146-bugreport-stand-*` z 83.8–85.0: small ceilings of about 2 x 2 mm, span 1.9 -> 1.4.
- `i152-SBVbasePRINT` z 7.5: the lens shaped pads around the ring are bridged across; span
  36.1 -> 10.8. Sheet 2.
- `i156-BridgingInThinAir` z 4.1: small region, span 3.0 -> 1.1. Sheet 2.
- `i160-ClamptopRamped` z 49.16: small region, span 2.2 -> 1.9. Sheet 3.
- Neutral, the same span either way: `i139-threadedcap60-1.5` z 2.4 (a disc), `i150-PolyPearl_Tower`
  z 4.0, 15.2, 41.0, 47.8 (mirror images of the same span). Sheets 1 and 3.

Of the reported layers, none gets a longer bridge span except `i150` z 15.2 (4.7 -> 4.9, a
different diagonal of the same region).

## The model of the original report
`i132-Subframe` (attached to the original post upstream) does not change: on master already, its
first ceiling layer (z 3.6) is bridged across the 10 mm channels, at 90 degrees. The behaviour
reported upstream on 2.6 does not show on 3.0 with it.

## Not fixed here
`i132-calicat` z 25 (`sheets/calicat-unchanged.png`): the cross shaped ceiling of two crossing
channels is one bridge region and gets one direction, so one channel is bridged along its 130 mm.
A single direction cannot span both arms; it needs the region split per arm. This is a different
root cause and stays open in #132.

**Arc moves (2026-12-10):** the tools read only `G1`; the corpus has `G2`/`G3` arcs. The final sheets were rerun arc-aware (`*-arcs.txt`, `../e15-corpus/ARCS.md`): no verdict changes; the counts and lengths that move are listed there. Results of earlier review rounds are `G1`-only and superseded.
