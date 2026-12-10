# #688: negative extra length on restart

Head 2071e82ff7, rebased on master e6c120dae6, with three commits:

- `GCode: Accept a negative extra length on restart from a template`:
  - It changes `Extruder::set_retracted()`, `Extruder::unretract()`, `GCodeWriter::can_unretract_while_moving()` and `GCodeWriter::unretract()`.
  - It adds two tests in `tests/fff_print/test_retraction.cpp`.
- `GCode: Track no E position change for a firmware retraction` (review rounds 1 and 2):
  - The extruder keeps its E position over a firmware retraction, as the firmware does.
  - A color change marks the extruder de-retracted through `GCodeWriter::unretracted_by_custom_gcode()`, without a dropped E reset.
  - It adds tests in `test_retraction.cpp`, `test_gcodewriter.cpp` and `test_tool_change_motion.cpp`.
- `GCode: Keep the used filament over a firmware retraction` (review rounds 3 and 4):
  - The absolute E counts a firmware retraction and its de-retraction again, so the used filament stays constant over them.
  - It adds a used-filament test in `test_gcodewriter.cpp` and a color change slice in `test_line_context.cpp`.

## Head

- `ctest.txt`: the full build of the rebased head on e6c120dae6 gives 22/22 suites.
- `tests.txt`: `[retraction]` (16 cases), `[GCodeWriter]`, `[Multi]`, `[ToolChangeMotion]`, `[AvoidCrossingPerimeters]` and `[PressureAdvance]` all pass.
- The same suites passed at each review round on afeb085b6f.

## Controls (`tests.txt`)

- **Color change slice with `writer().unretract()` instead of `unretracted_by_custom_gcode()`:** "A color change keeps the E position its G-code leaves after a firmware retraction" fails. The first extrusion after the color change goes from E5 back to E0.60664.
- **Previous `Extruder.cpp`, which kept the absolute E over a firmware retraction:** "A firmware retraction keeps the used filament" fails at 3.0 vs 2.0, so the retraction was counted as used filament.
- **Color change through `unretract()` at writer level:** "A color change keeps the E position after a firmware retraction" fails in all four cases.
- **Master sources:**
  - The wipe tower test fails with -1.5 mm: 10 spreads that push nothing back. That control ran before the travel and purge-start comparison was added, and the spread count catches master on its own.
  - The template test throws `Custom G-code reports negative z_restart_extra`.
  - The clamp test fails: every de-retraction becomes a further retraction of 0.5 mm.

## Corpus (`corpus.sh`, `compare.sh`, `corpus-summary.txt`, `corpus.diff`, `corpus-excerpt.txt`, `eabs.py`, `eabs.txt`)

A 20 mm cube was sliced on master afeb085b6f and on head e7c28a6d23, with the XL 2T and MK4 rows plus three MK4 rows with firmware retraction:

- `mk4-fw`: relative E.
- `mk4-fw-abs`: absolute E, with the profile's `G92 E0` before-layer G-code cleared, because absolute E rejects it.
- `mk4-fw-abs-extra`: the same with `retract_restart_extra = -1`.

The run at the round 3 commit, before the rebase, gave the same `corpus-summary.txt`. Its output files were lost to a remote cleanup, so the files here are from e7c28a6d23.

What the comparison shows:

- The XL 2T, MK4 and `mk4-fw` outputs are identical.
- `mk4-fw-abs` loses 292 `G92 E0` lines:
  - Master resets E after each of the 292 G10 and each of the 291 G11.
  - Head resets E after the G10 only, except the first one, where the firmware is already at E0.
  - So the removed lines are the 291 after G11 plus that first one, all redundant because E was already zero.
- `mk4-fw-abs-extra` on master has 292 G10 and no G11: the extra of -1 cancelled each de-retraction, and the printer stays retracted. Head emits the 291 G11.
- `eabs.py` tracks the firmware's E over G92 with absolute E, for G0, G1, G2 and G3 moves. G10 and G11 keep the position. In all three firmware rows, both versions extrude the same net length (1264.1508 mm) with no backward extruding move.
