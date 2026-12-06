# #472 - review round 3 of epic #2 (E02): the first move from an unknown position, the spiral vase, the checker

Review round 2 of the epic #2 PR found:
- blocking 1: the first XY move from an unknown position (after `G28`) ran at the homed Z when the lift was disabled
  or limited, the layer Z came after it;
- blocking 3: a ramping travel to the first point of a spiral vase layer interrupted the spiral at the seam;
- should fix: without sparse wipe tower layers, the lift after a tool change cleared only the lower wipe tower;
- should fix: the checker of the motion tests missed a layer too low, arcs, G92 on all axes, the firmware hop, the
  clearance during the XY part of a travel and the exact feed rate of the offset compensation, and the matrix needed
  more configurations.

The stronger checker and the broader matrix then found three more defects of the same class (a travel at an unsafe
height), fixed here too:
- the ramping layer change ignored the offset of the current extruder, the ramp ended next to the first point, the
  nozzle lowered to the layer Z there and travelled again;
- the first layer change after priming the tools ramped from Z0 (the previous layer Z before the first layer);
- the tool change priming the tools was not lifted, a single extruder MM printer below the top of the print (no sparse
  layers) returned from custom G-code at the wipe tower height.

Commits: "GCode: Move to the travel height before the first move from an unknown position", "GCode: Keep the start of a
spiral vase layer a plain XY move with the ramping lift", "WipeTowerIntegration: Lift after each tool change above the
top of the print", "GCode: Ramp the layer change to the first point of the nozzle of the current tool", "GCode: Do not
ramp the change to the first layer from the bed", "Tests: Check the tool change motion over a broader configuration
matrix". The cooling buffer finding (blocking 2) is in `../../76/r3/`.

## Environment
- before: branch `epic/2-toolchange-motion-safety` at 0fff59212a (the reviewed PR head), Linux x86_64, Release build
- after: the same branch at 27229c0535 (the PR head after round 3), same build configuration
- single tool comparison: base is master at 415eddc52e, the same build configuration
- The before run uses the test files of the new PR head with the sources of 0fff59212a. The tests write the G-code
  they check when the environment variable `MOTION_DUMP_DIR` is set, the G-code excerpts are copied from it. Absolute
  paths of the build machine are removed from the transcripts.

## How to reproduce
```sh
fff_print_tests "[ToolChangeMotion]"     # from the build directory of the commit under test
fff_print_tests "[Shells]"
```

## Result
Transcripts: `before/tool-change-motion-tests.txt`: `test cases: 12 | 3 passed | 9 failed`, `assertions: 1633 | 1609
passed | 24 failed`; the matrix reports "310 of 480 configurations violate a motion invariant", the targeted
configurations "25 of 30", the single tool configurations "26 of 53". `after/tool-change-motion-tests.txt`: `All tests
passed (1633 assertions in 12 test cases)`. `before/shells-tests.txt`: the new spiral vase test fails,
`after/shells-tests.txt`: all pass.

G-code excerpts (`before/` and `after/`):
- `first-move-after-homing.gcode.txt` (single tool, start G-code `G28`, no lift): before, `G1 X18.586 Y18.586` right
  after the homing and `G1 Z.2` only after it. After, `G1 Z.2` first.
- `spiral-vase-seam.gcode.txt` (a sloped pyramid in the spiral vase mode, sloped ramping lift,
  `retract_before_travel` below the seam shift): before, the travel `G1 X1.325 Y18.323 Z1.000` interrupts the spiral at
  the seam, 43 such moves above Z1. After, none, the spiral continues. The retraction and de-retraction in place
  at the layer change are the same on master (`retract_layer_change`).
- `offset-ramp.gcode.txt` (a tool changer, the second tool with the offset 3 x -2 mm, sloped ramping lift): before, the
  ramp of the layer change ends at X58.961 Y1.039, the nozzle lowers to Z0.4 there and travels on to X55.961 Y3.039
  with a new ramp from the layer Z. After, the ramp ends at X55.961 Y3.039.
- `first-layer-after-priming.gcode.txt` (the bundled XL profile, a wipe tower): before, after the priming and `M1` the
  nozzle lowers to `Z0` and ramps from the bed to the first point. After, it lifts to the travel height first.
- `no-sparse-layers-single-extruder-mm.gcode.txt` (single extruder MM, no sparse layers, the print at Z4.2 and the wipe
  tower at Z0.4, custom filament G-code moving the print head): before, the return to the wipe tower runs at Z0.4.
  After, it lifts to Z4.8 first.

## The configuration matrix
The checker (see the comment of `MotionChecker` in `tests/fff_print/test_tool_change_motion.cpp`) models G90 / G91,
G92 on all axes, M82 / M83, the arcs G2 / G3 with their length, the firmware retraction with its Z hop, and makes the
position unknown after homing, other G commands, the M commands moving the print head and a tool change of a tool
changer. It requires:
- an object extrusion of a planar print exactly at the Z of its layer, a wipe tower extrusion within its layer, a
  spiral vase extrusion within the layer height below its layer;
- a known Z at both ends of every XY move;
- an explicit or generated feed rate on every XY move, exactly the travel feed rate for the first XY move after a tool
  change of a tool changer (the offset compensation included);
- after a tool change of a tool changer, the first travel at least the lift of the new tool above the print;
- a travel longer than `retract_before_travel` or across a tool change retracted and at the travel height during each
  of its XY moves, with the ramp of a sloped ramping lift and the lift limits of each tool. The moves between two
  points over the wipe tower clear no print.
Its own tests (test case "Motion checker") cover the hand made cases of the review: a layer too low, arcs, G92 of Z,
homing, a travel hopping only at its end, a travel after a tool change at F600.

The main matrix (480 configurations): tool changer, tool changer with offsets and a slow Z axis, single extruder MM;
two cubes, unequal cubes, an intermittent tool; optimized and cyclic tool ordering; no wipe tower, a wipe tower, a wipe
tower with multi-tool ramming; no lift, lift, vertical ramping lift, sloped ramping lift; slicer and firmware
retraction; relative and absolute E; with and without custom G-code with relative moves. Targeted configurations (30):
lift above / below 1 mm with the plain and the sloped lift, per tool lift settings, arc fitting, a wipe tower without
sparse layers below a late band of the second tool, and the bundled XL, CORE One INDX (with its tool change G-code)
and MK4S MMU3 profiles. Single tool configurations (53): one cube, sequential cubes, a pyramid and a spiral vase
pyramid, each with no lift, lift, vertical and sloped ramping lift, slicer, firmware and no retraction, a homing start
G-code, and the lift limits.

On 0fff59212a, by invariant (main / targeted / single tool configurations): XY move at an unknown Z 300 / 25 / 26
(blocking 1, all configurations start with `G28`), lift after a tool change 88 / 15, travel from the wipe tower 24 / 3,
travel to the wipe tower 24 / 9, travel across a tool change 40 / 6, travel 22 / 0. The XY moves at an unknown Z hide
most of the other defects on 0fff59212a. After the fixes of the three review findings, the remaining violations were
the offset ramp, the first layer ramp from Z0, the tool change lifts above, and checker false positives (moves inside
the wipe tower, an extrusion inheriting the feed rate of the de-retraction before it). The bundled INDX tool change
G-code primes the new tool itself, the travel to the wipe tower after it is not retracted. That is not a defect of the
travel and is filed as #485, the checker accepts it for the INDX only.

## Single tool G-code compared with master
`single-tool/run.sh` slices 13 single tool configurations (the Prusa MK4 0.4 printer, 0.20mm SPEED, Prusament PLA:
default, no lift, lift above / below, vertical and sloped ramping lift, firmware retraction, no retraction, arc
fitting, two objects, sequential printing, a pyramid with `retract_before_travel` 0.1 with and without the sloped
ramping lift) with the command line of master (415eddc52e) and of the PR head. `single-tool/diff-summary.txt` lists
the differences apart from the header, the configuration comments and `M73`:
- every configuration: zero length moves are removed, i.e. a `G1 X.. Y..` to the current position after a layer
  change (2 to 17 per file) and a repeated `G1 Z..` to the current Z after the first move (`lift-above`,
  `no-retraction`). No motion changes.
- `no-retraction` (`single-tool/no-retraction.diff.txt`): `G1 Z.2` moves before the first XY move from the unknown
  position after the start G-code (blocking 1). Master moved XY at the Z the start G-code left.
- `ramping-vertical` (`single-tool/ramping-vertical.diff.txt`, `travel_slope` 0): the travel to the first point of a
  layer longer than `retract_before_travel` is lifted (47 `G1 Z..` lifts, finding 1 of review round 1); master
  travelled unlifted. The longer layer time changes the feed rates the cooling slowdown sets (88 `G1 F..` lines).
