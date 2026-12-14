# E17 S1: Arachne perimeter order (#161, #159, #158; part of #160, #157)

Reproducer: slice the same inputs with the base commit (`before/`, fork master `edacd1929c`) and with the fix (`after/`),
built in one build tree by swapping `src/libslic3r/src/libslic3r/Arachne/PerimeterOrder.cpp`. Same tests on both.

## Unit tests (`tests/libslic3r/test_arachne.cpp`)
- `[ArachneOrderE17]` (new): before 6 of 7 test cases fail (14 assertions); after, the only failure was the
  precondition of the 1.0 mm ring, which is two beads wide and has no inner loop. That case was removed from the test
  after this run; the 1.2 to 1.6 mm rings pass.
- `[ArachneStubs177]` and `[ArachneInnerCorner176]`: pass before and after.
- `[Perimeters]` (612 assertions) and `[Seams]` (509 assertions) in `fff_print_tests`: pass after.
- ctest after: 21 of 22 suites pass; `libslic3r_tests` failed only on the 1.0 mm precondition above.
- Head `b9bb2cbad0` on master `3eb457e631` (`after/*-head-b9bb2cbad0.txt`): `[ArachneOrderE17]` 7 of 7, ctest 22 of 22.
- Benchmark, 1600 holes with an inner loop and a stub each (4802 extrusions): 0.046 s before, 0.041 s after.

## G-code (MK4 0.4 mm, 0.20 mm SPEED unless the project sets its own; `master-vs-fix.txt`)
Columns: layers that differ in their moves; EbI = mm of external perimeter printed before the inner perimeter beside
it; perimeter runs starting in air and `pRev` (runs starting unanchored whose other end is held), each as
"all / gap of at least 0.3 mm past the layer below"; travel.

| case | EbI before | EbI after |
|---|---|---|
| generated rings, 3 perimeters (#161) | 3386.5 mm (39 of 40 layers) | 0.0 |
| #161 funnel | 1416.6 mm | 0.0 |
| #159 holes, z 0.5 / 0.7 | 70.2 / 71.6 mm | 0.0 / 1.2 mm |

- #158 at 0.6 mm, z 5.2 (`*/i158-n6-z5.2.*`): before, the 10 mm line between the posts is the first extrusion of the
  layer, both ends in the air; after, it comes after the loops of both posts and starts at the end beside the post
  printed last.
- The 1.2 mm left on #159 at z 0.7, and 106.1 mm on the #161 wera project (unchanged), are inner stubs shorter than
  1 mm printed after the external perimeter they touch: the rule of #177, kept on purpose.
- #160 spacer z 5.2: the 0.1 mm stub is already printed after the perimeter it touches on the base (since #177); it lies
  over air, which is not an ordering question. Unchanged.
- #157 honeycomb: EbI 4183.9 to 3286.6 mm; the overhang loops in air at z 7.8 are unchanged (77 to 78 starts at a gap
  of 1.2 mm, the same loops starting at other points).
- Unchanged by construction and confirmed: every Classic case (identical G-code) and the order of the closed loops
  with external perimeters first (EbI identical in every `-epf` case).
- Travel changes by -2.1 % to +1.3 % per case. Perimeter starts in air with a gap of at least 0.3 mm: one more on
  #157 honeycomb z 7.8 (77 to 78, all of them the overhang loops over air of that layer), none more elsewhere;
  `pRev` with such a gap: 2 to 1 on `extruder_idler_quads`, unchanged elsewhere.

## Layer plots
`*/g-rings-z1.0.png`, `*/i158-n6-z5.2.png`: the layer below in grey, the layer coloured by print order (dark first),
a red ring where a run starts off the layer below. `*.txt`: the runs of the layer in print order.
