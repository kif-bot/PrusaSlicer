# #855: scarf seam with a negative seam gap

Branch `epic/855-scarf-negative-gap`, head 99935e0b1c, on fork master 3b0d9f2c41:
- 9f4a2e469b `GCode: Continue a scarf loop where it ends with a negative seam gap` (the fix and the test);
- 99935e0b1c `GCode: Test the negative seam gap with an entire loop scarf and arcs` (review round 1:
  more test variants, no change of the fix).

## Runs and the code they used

| run | slicer code | test code | files |
|---|---|---|---|
| round 1 test, base | fork master a7338c879c | test of 9f4a2e469b | `tests/e2e-master.txt` |
| round 1 test and ctest, head | the fix of 9f4a2e469b on a7338c879c | test of 9f4a2e469b | `tests/e2e-head.txt`, `tests/ctest-head.txt` |
| round 1 corpus | a7338c879c against the fix on a7338c879c | | `analysis/compare.txt`, `sneg-stubs.txt`, `order.txt`, `loop-ends.txt`, `retracts.txt` |
| round 2 test, base | fork master 3b0d9f2c41 | test of 99935e0b1c | `tests/e2e-r2-master.txt` |
| round 2 test and ctest, head | 99935e0b1c (all files identical to the commit) | test of 99935e0b1c | `tests/e2e-r2-head.txt`, `tests/ctest-r2-head.txt` |
| round 2 corpus | 3b0d9f2c41 against 9f4a2e469b (the same slicer code as 99935e0b1c) | | `analysis/round2-*.txt` |

9f4a2e469b was first tested on a7338c879c and then rebased onto 3b0d9f2c41. The only merge in between
(#882) changes the vendor preset loading and its tests, none of the files touched here; the round 2
runs are on 3b0d9f2c41 itself.

## Root cause

With a negative seam gap, `SmoothPathGenerator::operator()` (`GCode.cpp`) extends every loop by a copy
of its first |gap| millimetres. For an ordinary seam the loop ends where it starts, so the copy
continues the loop. A scarf loop (`SeamScarf.cpp`, `add_scarf_seam`) is built as:

1. the ramp up from the scarf start S (below the layer height, zero flow) to the scarf end E
   (layer height, full flow);
2. the rest of the loop, from E around to S;
3. the ramp down along the scarf again, from S to E, at the layer height, with the flow falling to zero.

The loop ends at E, but the copy of its start begins at S, one scarf length (20 mm) away. `_extrude()`
therefore saw a new first point and travelled there: retract, travel back about 18 mm, drop to the
bottom of the ramp, unretract, and print a 0.2 mm stub on the ramp. Since #864 the last point of the
stub was forced to full height and flow, so the stub ended with a jump to the layer height.

## Fix

The extension now repeats the loop from the point where it ends: the elements after the ramp up
(`wipe_offset`, the offset the wipe path already starts from). It follows the loop from E without a
retract or a travel, at the height and flow the loop printed there the first time (the layer height
and the nominal flow), and overlaps the loop by |gap|, exactly as an ordinary loop with a negative gap
does. Every point after the ramp up is at the layer height, so the moves after the loop stay at the
layer height and the override from #864 is no longer needed. Without the scarf seam `wipe_offset` is
0 and the extension is unchanged.

Master, scarf_cyl, seam gap -0.2 mm, wipe off, z 5 (`analysis/loop-ends.txt`):

```
G1 X132.902 Y122.479 E.0009
G1 X132.28 Y122.852 E.00001             end of the ramp down at E
G1 E-.7 F2700                           retract
G1 X139.2 Y105.944 Z5.319 F21000        travel back to S
G1 Z4.8 F720                            drop to the bottom of the ramp
G1 E.7 F1500
G1 F11999.966
G1 X139.235 Y106.061 Z4.801 E.00003     stub on the ramp
G1 X139.254 Y106.137 Z5 E.00265         ... jumping to the layer height and full flow
G1 E-.7 F2700
G1 X132.098 Y97.903 Z5.19 F21000
```

Head:

```
G1 X132.902 Y122.479 E.0009
G1 X132.28 Y122.852 E.00001             end of the ramp down at E
G1 X132.104 Y122.946 E.00675            extension: 0.2 mm along the loop, Z5, 0.0338 E/mm (nominal 0.0339)
G1 E-.7 F2700
G1 X137.097 Y117.098 Z5.134 F21000
```

On master the loop printed `G1 X131.641 Y123.193 E.02452` (0.0339 E/mm, Z5) right after E on its
first pass; the extension lies on that move. With wipe on, the wipe first goes back 0.2 mm to E and then
follows the loop, exactly as master does for a loop without the scarf seam and a negative gap
(`scarf_cyl__nneg_w1_p2` in `analysis/loop-ends.txt`).

## Tests

`fff_print_tests` "A negative seam gap continues the scarf loop where it ends"
(`tests/fff_print/test_gcode.cpp`): an r15 cylinder with the scarf seam everywhere, seam gap -0.2 mm,
arc fitting off, wipe off and on. For each scarf loop, the moves after the end of the ramp down must
follow it without a retract or a travel, have the Z and the E per mm that the loop printed at the same
position, add up to 0.2 mm, and no travel or wipe move after the loop may start below the layer height.

| | result |
|---|---|
| base (`tests/e2e-master.txt`) | fails: 54 of 729 assertions, in all 18 scarf loops (9 layers, wipe off and on): a retract or travel before the extension, Z 0.3 mm off, E per mm off |
| head (`tests/e2e-head.txt`) | all 15 `[Scarf]` test cases pass (765 assertions), including both #864 tests: "No move leaves a scarf loop below the layer height" and "The scarf seam ramps the flow down to the end of the clipped loop" |
| ctest, head (`tests/ctest-head.txt`) | 22/22 suites pass |

Example of a failure on the base:

```
CHECK_FALSE( move.interrupted )
  wipe 0, layer at z 0.5, extension move G1 X85.668 Y96.41 Z.201 E2.00002
CHECK( move.to_z == Approx(loop_start->to_z).margin(0.01) )
  0.5 == Approx( 0.20265243368013569 )
  extension move G1 X85.697 Y96.305 Z.5 E2.00526
  the loop start printed G1 X85.861 Y95.711 Z.212 E6.35782
```

## Corpus: master against the head

The 34 generated E39 models (`evidence/39/scripts/gen_models.py`, `gen_models317.py`, `gen_lidbox.py`,
run with `python3 -B`), each as it is, and each with 16 variants: the scarf seam everywhere with a seam
gap of -0.2 mm, 0 or 15 %, no scarf seam with -0.2 mm; wipe off or on; 2 or 3 perimeters. 578 slices
on each side, all succeeded (`scripts/mklist.sh`, `scripts/slice.sh`, Prusa CORE One 0.4 HF profiles
as in `evidence/318`). `scripts/compare.sh` counts the changed G-code lines, ignoring the export time
stamp and the random ids (`analysis/compare.txt`). The E18 projects of the #318 list are not part of
it: they are upstream attachments, not generated models.

| variant | slices | byte-identical |
|---|---|---|
| profile defaults (no scarf seam, seam gap 15 %) | 34 | 34 |
| scarf seam, seam gap 0 | 136 | 136 |
| scarf seam, seam gap 15 % | 136 | 136 |
| no scarf seam, seam gap -0.2 mm | 136 | 136 |
| scarf seam, seam gap -0.2 mm | 136 | 84 |

In the scarf seam -0.2 mm variant, the 84 unchanged slices are the polygonal models, where the scarf
seam does not apply (`scarf_seam_only_on_smooth`). The 52 changed slices are the 13 smooth models
(`scarf_cyl`, `cup_h20/30/40`, `rbox_r6_h20` to `h50`, `bridge_cyl`, `painted_cyl`, `unpainted_cyl`)
in all 4 wipe and perimeter combinations. `scripts/stubs.py` counts, per file, the perimeter extrusion
runs shorter than 0.5 mm that stand alone between travels or retracts (the stub), the retracts, the
travel lines, and the travel or wipe moves that start below the layer Z (`analysis/sneg-stubs.txt`):

| 52 changed slices | master | head |
|---|---|---|
| short stand-alone perimeter runs | 11872 | 4 |
| retracts | 27094 | 16452 |
| travel lines | 92232 | 81587 |
| travel or wipe moves starting below the layer Z | 0 | 0 |

- The 4 runs left on the head are one run per `bridge_cyl` variant that master has too: a 0.46 mm
  external perimeter piece ended by the change to the overhang perimeter role, not a seam
  (`scripts/findstub.py`).
- Every other diff follows from where the loop now ends (`analysis/retracts.txt`):
  - no retract, travel back, drop and unretract before the extension (one of each per scarf loop);
  - the extension itself, at the layer height and the nominal flow from E, instead of the stub at S;
  - the next travel starts 0.2 mm after E instead of 0.2 mm after S, so its path and its Z lift
    change, and it may or may not need a retract (`retract_before_travel` 1.5 mm). On `scarf_cyl`
    the infill starts 0.85 mm from E, so a further retract is saved on 15 of 49 layers. On the cups,
    the next perimeter starts near S, so master went there without a retract and the head needs one:
    one retract per layer is saved instead of two;
  - the infill of the layer is chained from the real nozzle position, now 0.2 mm after E, so on some
    layers it starts with another infill path, and the infill order changes (see "Seams and print
    order" below). The next layer starts at the same point; only its first travel starts elsewhere;
  - the filament totals change by at most 0.65 mm per print (`cup_h40`), and the M73 progress and
    time estimate lines.

### Seams and print order

`scripts/order.py` splits each layer into runs (extrusions without a travel or a retract in between,
leaving out the master stubs) and compares, master against the head, per layer: the sequence of the
roles of the runs, the start points of the perimeter runs in print order (the seams, or the scarf
starts), and the start points of the other runs (`analysis/order.txt`, the 52 changed slices):

| per layer, 6900 layers | layers that differ |
|---|---|
| perimeter start points, in print order (seams and perimeter order) | 0 |
| start points of the other runs (infill) | 838 |
| sequence of roles | 20 |

The seams and the order of the perimeters are unchanged in every layer. The infill is chained from
the point where the nozzle is after the last loop (`ExtrusionOrder.cpp`, the `previous_position` of
`SmoothPathGenerator::operator()`), which is now 0.2 mm after E instead of 0.2 mm after S on master.
The chain then starts with a path near E, so the same infill paths are printed in another order, and
on 20 layers that also swaps the order of a solid and an internal infill block, for example on
`bridge_cyl` at z 24: Solid infill, Internal infill on master, Internal infill, Solid infill on the
head. The new start is the nozzle's real position, so the travel to the infill is shorter
(`analysis/retracts.txt`, `scarf_cyl` at z 0.8: 0.85 mm, no retract).

## Round 2 (review round 1)

### Test

The test now runs 4 scarf variants, each with arc fitting off and on, and wipe off and on: the
default 20 mm scarf, a scarf along the entire loop (`scarf_seam_entire_loop`) with a seam gap of
-0.2 mm, the same with -1 mm (longer than the first step of the ramp), and a 5 mm scarf starting at
50 % of the layer height. The extension is compared with what the loop printed at the same position
after its ramp up (the rest of the loop and the ramp down); arc moves are measured along the arc.

| | result |
|---|---|
| base 3b0d9f2c41 (`tests/e2e-r2-master.txt`) | fails: 240 of 33144 assertions. Default scarf and 5 mm scarf: 21 in each of the 8 runs (retract or travel before the extension, Z, E per mm). Entire loop with -1 mm: 18 in each of the 4 runs (9 on Z and 9 on E per mm, one pair per layer: an extension move below the layer height with almost no flow). Entire loop with -0.2 mm: passes, see below |
| head 99935e0b1c (`tests/e2e-r2-head.txt`) | all 15 `[Scarf]` test cases pass (33108 assertions) |
| ctest, head 99935e0b1c (`tests/ctest-r2-head.txt`) | 22/22 suites pass |

### Scarf along the entire loop

With `scarf_seam_entire_loop` the scarf starts and ends at the same point, but the loop still has a
ramp up of the whole loop and a ramp down of the whole loop, and `wipe_offset` is the number of the
ramp up elements. The extension now starts after the ramp up, on the ramp down, at the layer height
and with the flow of the ramp down there (about 0.998 of the nominal flow 0.2 mm after its start on
the r15 cylinder). Master copied the start of the ramp up: from the start point, so without a
travel, but below the layer height and with almost no flow up to the first vertex of the ramp, and
then the end point that #864 forces to full height and flow.

- `scarf_cyl` (`analysis/round2-loop-ends.txt`): the first step of the ramp is 0.73 mm, so the
  0.2 mm extension is a single clipped segment that master already ends at full height and flow.
  The only difference is a redundant Z word and the last digit of E, on 49 lines:
  `G1 X132.104 Y122.946 Z5 E.00675` on master, `G1 X132.104 Y122.946 E.00674` on the head.
- `rbox_r6_h20`: the first step of the ramp is 0.14 mm. Master prints those 0.14 mm 0.2 mm below the
  layer with almost no flow, then jumps to the layer height:

  ```
  master                                         head
  G1 X171.441 Y72.561 E.00001   (end of loop)    G1 X171.441 Y72.561 E.00001   (end of loop)
  G1 X171.561 Y72.64 Z19.8 E.00001               G1 X171.561 Y72.64 E.00486
  G1 X171.604 Y72.677 Z20 E.00192                G1 X171.604 Y72.677 E.00192
  ```

  The filament total grows by 0.69 mm per print. Some `cup_h20` and `bridge_cyl` loops behave the same
  (their line counts change by about 360, so `classify_eneg.py` does not pair their lines).

### Round 2 corpus

`scripts/mklist2.sh`: `scarf_cyl`, `cup_h20`, `rbox_r6_h20` and `bridge_cyl`, 2 perimeters, wipe off
and on, with a scarf along the entire loop and a seam gap of -0.2 mm or 15 %, and with a 5 mm scarf
starting at 50 % with -0.2 mm. 24 slices on each side, all succeeded (`analysis/round2-compare.txt`,
`round2-stubs.txt`, `round2-order.txt`).

| variant | byte-identical | stubs master → head | retracts master → head | seams, perimeter order, roles |
|---|---|---|---|---|
| entire loop, gap 15 % | 8 / 8 | | | |
| entire loop, gap -0.2 mm | 0 / 8 | 2 → 2 (the `bridge_cyl` overhang split) | 2038 → 2038 | unchanged; infill starts unchanged |
| 5 mm scarf at 50 %, gap -0.2 mm | 0 / 8 | 1240 → 2 | 3273 → 2047 | unchanged; infill starts differ on 192 layers |

No travel or wipe move starts below the layer Z in any of these slices, on either side.

Not verified by a print on real hardware.

## Scripts

- `scripts/mklist.sh`, `scripts/slice.sh`: the slice list and the slicing (4 in parallel, from the
  root of a build tree, models in `ev855/models`).
- `scripts/compare.sh`: changed lines per slice.
- `scripts/stubs.py`, `scripts/findstub.py`, `scripts/perlayer.py`: the counts above.
- `scripts/order.py`: the seams and the print order per layer.
- `scripts/mklist2.sh`: the round 2 slice list (run with `scripts/slice.sh`).
- `scripts/classify_eneg.py`: the changed lines of the entire loop slices.
- `evidence/318/scripts/loopend.py`: the loop end excerpts (`analysis/loop-ends.txt`,
  `analysis/round2-loop-ends.txt`).
