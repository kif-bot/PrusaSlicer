# #472 - review round 4 of epic #2 (E02): the move before the priming, the startup height in the checker

Review round 3 of the epic #2 PR found:
- blocking: the move added in round 3 before the priming of the wipe tower forced the unshifted first layer height
  before the first XY move. With a positive `z_offset` the print head dropped below the first layer plane (Z0.2 with
  the calibrated first layer at Z0.5) and travelled to the priming lines at that height. Master did not emit that Z,
  its first priming XY move ran at the Z left by the start G-code. The priming lines were printed at the unshifted
  height on master too.
- should fix: the checker accepted a known but unsafe Z before the first extrusion (the first generated Z lowered to
  `G1 Z0` and restored only after the first XY move), and did not check the travels from the priming lines, nor the
  lift and the feed rate after the tool changes of the priming.

Commits: "GCode: Prime from the travel height above the first layer shifted by z_offset", "Tests: Check the height of
the XY moves before and during the priming".

## Environment
- before: branch `epic/2-toolchange-motion-safety` at 27229c0535 (the reviewed PR head), Linux x86_64, Release build
- after: the same branch at the new PR head, same build configuration
- The before run uses the test file of the new PR head with the sources of 27229c0535. The G-code excerpts come from
  the G-code the targeted matrix checks, written when the environment variable `MOTION_DUMP_DIR` is set. Absolute
  paths of the build machine are removed from the transcripts.

## How to reproduce
```sh
fff_print_tests "[ToolChangeMotion]"     # from the build directory of the commit under test
```

## Result
Transcripts: `before/tool-change-motion-tests.txt`: `test cases: 14 | 7 passed | 7 failed`, `assertions: 1691 | 1677
passed | 14 failed`. The new test "Priming starts at the travel height above the priming lines shifted by z_offset"
fails in all three sections, the matrix reports "180 of 480 configurations violate a motion invariant" (the first
priming XY move below the travel height), the targeted configurations "27 of 42" (12 of them with priming lines
below the calibrated first layer). `after/tool-change-motion-tests.txt`: `All tests passed (1691 assertions in 14 test
cases)`.

The checker self-tests (both heads pass them): the reviewer's mutation, the first generated Z of a single tool print
replaced by `G1 Z0` and Z restored after the first XY move, fails the check with "XY move height"; lowering the lift
after the second priming tool change of a tool changer to the priming lines fails it with "lift after a tool change".

G-code excerpts (`before/` and `after/`), the start G-code ends at `G1 Z5`, the calibrated first layer is at Z0.5:
- `priming-single-extruder-mm.gcode.txt` (no lift): before, `G1 Z.2` and the first XY move `G1 X4.000 Y0.260` to the
  priming lines at Z0.2, the priming lines at Z0.2. After, `G1 Z.5`, the first XY move and the priming lines at Z0.5.
- `priming-tool-changer-lift.gcode.txt` (`retract_lift` 0.6 mm): before, `G1 Z.2` before the first XY move, the lift
  after the priming tool change to Z0.8 and the priming lines at Z0.2. After, `G1 Z1.1` before the first XY move, the
  lift to Z1.1 and the priming lines at Z0.5 after `G1 Z.5` at the priming position.

The full test suite (15 suites) passes on the new head.
