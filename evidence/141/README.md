# #141: Extra perimeters on overhangs replace a bridge with a concentric fill

Triage on master `01f85b6718`. The project (`i141-extra_perimeters_on_overhangs`, an Ender 3 profile) is sliced with the XL profile plus `--perimeter-generator classic --overhangs` and either `--extra-perimeters-on-overhangs` or `--no-extra-perimeters-on-overhangs`.

z 24.0, the ceiling of a closed box, anchored on all four walls:
- off: 4388 mm of `Bridge infill`;
- on: 4416 mm of `Overhang perimeter` in concentric loops, no bridge infill.

`sheets/z24.png`: on (left), off (right).

Lengths count the arc moves (G2/G3) by their arc length (`../e15-corpus/tools/roles_arc.py`). The first version of this note counted only G1 moves and gave slightly lower lengths.

## Fix
Fixed on branch `epic/16-extra-perimeters-anchors`, head `1cf74815d0` (on master `03a39a4f18`):
`f9db9bb5e5` (round 0) and `1cf74815d0` (round 1, review of PR #777).

`generate_extra_perimeters_over_overhangs` (`PerimeterGenerator.cpp`) leaves an overhang to bridge
when it is anchored around itself (the convex hull test) and its edges do not hang in the air (the
floating edge test of `detect_bridging_direction`). Both used only the infill area resting on the
layer below as anchors. The ceiling of a closed box whose walls are no wider than its perimeters
rests on the walls only with its perimeters, so it had no anchors.

With the fix:
- the anchors of the convex hull test are the whole island (the surface, perimeters included)
  resting on the layer below;
- for the floating edge test, those anchors are widened over the width of the perimeters, only along
  the perimeters that rest on the layer below themselves, as on the walls of a box. Perimeters
  hanging over air do not hold an edge.

A first version (not pushed) grew the anchors through the whole island. It turned the one-sided
overhang band of `i155-toe1` (a wall leaning out) into a bridge laid along the band. A second
version (not pushed) widened the anchors over the whole island, perimeters over air included. It
turned the narrowing rim of the lid of `i136-Variera_Lid_bigger_2` (a band held on its outer side
only) into a bridge cantilevered over the hole (`sheets/i136-rim.png`: master, that version,
head). The head leaves both as on master.

Round 1: the review found a lip hanging out beyond a thin wall of a closed box, merged with the
ceiling over the cavity into one overhang. The hull of the walls covered the cavity, the lip stayed
under the 20 % of the area allowed outside it, and the lip was bridged out over air. Each connected
piece of the overhang must now lie in the hull of the anchors around itself (pieces smaller than
one line spacing squared, left over by the offsets, are skipped); otherwise the whole overhang keeps
its overhang perimeters. The ceiling of such a box falls back to master's overhang perimeters too:
the overhang is bridged as one region, so it is bridged entirely or not at all.

## Tests
`tests/fff_print/test_bridges.cpp`, "Extra perimeters on overhangs leave a bridge anchored on the
walls", classic and Arachne:
- a closed box (cavity 20 x 20 mm, ceiling 2 mm) with walls 0.6, 0.9 and 3 mm: the first ceiling
  layer is mostly bridge infill. Fails on master for 0.6 and 0.9 mm (0 mm of bridge infill, 865 and
  899 mm of overhang perimeters);
- guards, which pass on master: a slab sticking out 20 mm from a 10 x 10 mm post, a band 3 mm wide
  held on one side, and a hole through a block narrowing from 20 x 20 to 16 x 16 mm (the rim). They
  stay covered by overhang perimeters. The rim fails on the second version above (375 mm of bridge
  infill). Since round 1 the guards measure only inside the band and the rim;
- a guard for round 1: a closed box with walls 0.6 and 0.9 mm and a ceiling hanging out 3 mm beyond
  one wall (the lip). The lip stays covered by overhang perimeters. It fails on round 0 (59 to 61 mm
  of bridge infill in the lip).

Transcripts of round 1, each built with the test of the head and the `PerimeterGenerator.cpp` of:
master, `test-on-master.txt` (8 of 30 assertions fail: the boxes); round 0, `test-on-round-0.txt`
(4 fail: the lip); the head, `test-on-head.txt` (30 pass). `bridging-tests-on-head.txt`
(`[Bridging]`, 214 pass), `ctest-on-head.txt` (all 22 test suites pass). From round 0:
`test-on-previous-version.txt` (the second version, with the test of round 0: 4 fail, the rim).

## G-code corpus
The corpus of epic #15 (`../e15-corpus/`), 54 models, sliced with the XL profile, `--overhangs
--extra-perimeters-on-overhangs --arc-fitting disabled` (no G2/G3 moves), classic and Arachne,
master against the head. `i135` and `i148` fail to slice with this profile on both. Of 108
G-code files, 90 are unchanged and 18 change (`changed-files.txt`: total length per extrusion
role; `changed-layers.txt`: per layer).

One-sided overhang bands (the class of `i155-toe1`): unchanged. `i155-toe1` and
`i136-Variera_Lid_bigger_2` give the same moves as master (the G-code differs only in comments),
in both generators.

Changed, all ceilings over a cavity or a gap anchored on both sides, now bridged across instead of
covered by overhang perimeters (`sheets/changed-1.png`, `sheets/changed-2.png`: master left, head
right):
- `i141-extra_perimeters_on_overhangs` z 24.0, the model of this issue: 4415 mm of overhang
  perimeters become 4388 mm of bridge infill;
- `i132-2.5.2_main` / `i132-2.6.0_main` z 20.2 and `i132-Subframe` z 3.6: the ceilings of the frame;
- `i142-bridge-test-4-6-8-10` (and its copy) z 7.6: the strips of the bridge test, resting at their
  ends only, are bridged end to end;
- `i150-PolyPearl_Tower` z 4.0, `i156-BridgingInThinAir` z 2.2 (a 2.4 mm slot),
  `i160-ClamptopRamped` z 88.6: small closed ceilings.

The solid layers above those ceilings shift slightly. In round 0, `i134`, `i151-pi3b-hextop-stl`
and `i160-usbadustcoverextended-grip` changed too, by run-to-run noise; on the current base they
are unchanged.

Round 1 against round 0: all 108 G-code files are the same (`corpus-round-0-against-head.txt`). No
model of the corpus has a lip like the one of the review.
