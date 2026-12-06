# #77 - review round 2 of epic #2 (E02): the wipe tower travel compensating the tool offsets

Review round 1 of the epic #2 PR (finding 3): with tools of different XY offsets, the wipe tower integration inserts an
XY move compensating the offset right after the tool change G-code, as a bare `G1 X.. Y..`. It inherited the feed rate
of the Z lift before it (F600 with `travel_speed_z` 10 mm/s) or the one left by the custom tool change G-code.

Fixed by commit "GCode: Give the wipe tower travel compensating the tool offsets a feed rate": the move gets the travel
feed rate explicitly.

## Environment
- before: branch `epic/2-toolchange-motion-safety` at 0e4eab25df (the reviewed PR head), Linux x86_64, Release build
- after: the same branch at 0fff59212a (the PR head after round 2), same build configuration
- The transcripts of both runs, the configuration matrix included, are `../../472/r2/before/tool-change-motion-tests.txt`
  and `../../472/r2/after/tool-change-motion-tests.txt`; see `../../472/r2/README.md` for how they were produced.

## Result
- `offsets-lift.gcode.txt` (tool offsets 0x0 and 3x-2, `travel_speed_z` 10 mm/s, `retract_lift` 0.6): before,
  `G1 Z3.4 F600` and then `G1 X180.250 Y140.250` at F600. After, `G1 X180.250 Y140.250 F15000`.
- `offsets-tool-change-gcode.gcode.txt` (the same without the lift, tool change G-code `G1 F600` / `T[next_extruder]`):
  before, `G1 X180.250 Y140.250` at the feed rate of the custom G-code. After, with F15000.
  (The cooling buffer then removes the following duplicate move to the same point.)

In the configuration matrix, all 32 configurations with an XY move at an inherited feed rate on 0e4eab25df are the
ones with tool offsets, and none is left on 0fff59212a.
