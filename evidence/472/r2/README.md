# #472 - review round 2 of epic #2 (E02): travels from a known position and firmware retraction

Review round 1 of the epic #2 PR found two more ways to the unlifted travel of #472:
- finding 1: a travel to the first layer point from a known position (after a wipe tower block or the priming) with
  the ramping lift went straight to the object at the height of the layer, without retraction and lift;
- finding 4: with firmware retraction the lift was decided by the software retraction length, so with
  `retract_length` 0 the travel after a tool change was retracted (G10) but not lifted.

Fixed by commits "GCode: Plan the travel to the first layer point from a known position" and "GCode: Lift the travels
retracted by the firmware".

## Environment
- before: branch `epic/2-toolchange-motion-safety` at 0e4eab25df (the reviewed PR head), Linux x86_64, Release build
- after: the same branch at 0fff59212a (the PR head after round 2), same build configuration
- The before run uses the test file of the new PR head with the sources of 0e4eab25df. For these runs only, the test
  file dumps the G-code it checks (five lines added, not committed), so the test line numbers in the transcripts are
  shifted by a few lines against the committed file. Absolute paths of the build machine are removed.

## How to reproduce
```sh
fff_print_tests "[ToolChangeMotion]"     # from the build directory of the commit under test
```
`before/tool-change-motion-tests.txt` and `after/tool-change-motion-tests.txt` are the transcripts of both runs, the
matrix test included (the transcripts of #76 and #77 for round 2 are these). The G-code excerpts are copied from the
G-code the tests check.

## Result
- `tower-exit.gcode.txt` (the reviewed configuration of finding 1): before, the travel from the priming wipe tower to
  the object, 106 mm, runs at Z 0.2. After, it lifts to Z 1.7 (`travel_max_lift` 1.5) and lowers at the object.
  The test measures the travel from the actual last wipe tower extrusion of every wipe tower block, the finishing of
  the wipe tower layer included.
- `firmware-retraction.gcode.txt` (the reviewed configuration of finding 4): before, `G10` and the travel to the first
  extrusion of the new tool at Z 0.2. After, `G10`, the lift to Z 0.8, the travel and the lowering.
- Transcripts: before, `test cases: 7 | 1 passed | 6 failed`, `assertions: 315 | 301 passed | 14 failed`, matrix "166 of 264 configurations violate a motion invariant". After, `All tests passed (315 assertions in 7 test cases)`.

## The configuration matrix
The test "Motion invariants hold over the tool change configuration matrix" checks the invariants of the design note
(an extrusion at a known XY position and at a known Z of its layer, an explicit feed rate on every XY move, the lift
after a tool change of a tool changer, a retracted and lifted travel between extrusions) in 264 configurations: tool
changer, tool changer with tool offsets and a slow Z axis, single extruder MM; optimized and cyclic tool ordering; no
wipe tower, a wipe tower, a wipe tower with multi-tool ramming; no lift, lift, ramping lift; slicer and firmware
retraction; relative and absolute E; with and without custom start, end, tool change and filament G-code with
relative moves.

On 0e4eab25df, 166 of 264 configurations violate an invariant (configurations per invariant: extrusion position 60,
feed rate 32, lift after a tool change 64, travel from the wipe tower 60, travel to the wipe tower 42, travel across a
tool change 36, travel 110). Every violation traces back to one of the four review findings:
- the ramping lift from a known position (finding 1): the tower exits, the travels to the wipe tower at the start of a
  layer, the first layer after the priming, and every layer change with the ramping lift and the default
  `travel_slope` 0;
- firmware retraction (finding 4): unlifted travels and travels across a tool change;
- custom G-code with relative moves (finding 2, #76): extrusions at an unknown Z;
- the tool offset compensation at the wipe tower (finding 3, #77): XY moves at the Z or custom feed rate.

On 0fff59212a, 0 of 264 configurations violate an invariant, and each invariant is checked in some configuration.
