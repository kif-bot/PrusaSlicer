# #688: negative extra length on restart

Head e7c28a6d23 (on master afeb085b6f), with two commits:

- 821b434d13 changes `Extruder::set_retracted()`, `Extruder::unretract()`, `GCodeWriter::can_unretract_while_moving()` and `GCodeWriter::unretract()`. It adds two tests in `tests/fff_print/test_retraction.cpp`.
- e7c28a6d23 (review rounds 1 and 2):
  - The extruder changes no E position for a firmware retraction or de-retraction, so its position stays the firmware's.
  - The color change marks the extruder de-retracted through the new `GCodeWriter::unretracted_by_custom_gcode()`, without the dropped E reset.
  - It adds a firmware absolute-E test in `test_retraction.cpp`, a color change test in `test_gcodewriter.cpp` and a wipe tower test in `test_tool_change_motion.cpp`.

## Head

- `ctest.txt`: a full build and ctest give 22/22 suites.
- `tests.txt`: `[retraction]` (14 cases), `[GCodeWriter]`, `[Multi]`, `[ToolChangeMotion]`, `[AvoidCrossingPerimeters]` and `[PressureAdvance]` all pass.

## Controls (`tests.txt`)

- **Color change through the writer's `unretract()` with its output dropped, as on master:** "A color change keeps the E position after a firmware retraction" fails in all four cases (extra 0 and -1, E position reported or not). The writer reset E to zero, while the firmware stayed at E2 or at the reported E5.
- **Master sources:**
  - The wipe tower test fails with -1.5 mm: master spreads 10 de-retractions that push nothing back.
  - The template test throws `Custom G-code reports negative z_restart_extra`.
  - The clamp test fails with normal retraction: every de-retraction becomes a further retraction of 0.5 mm.

## Corpus (`corpus.sh`, `compare.sh`, `corpus-summary.txt`, `corpus-excerpt.txt`, `eabs.py`, `eabs.txt`)

A 20 mm cube was sliced on master and head with the same profiles, using the XL 2T and MK4 rows from the earlier corpora plus three MK4 rows with firmware retraction:

- `mk4-fw`: relative E.
- `mk4-fw-abs`: absolute E, with the profile's `G92 E0` before-layer G-code cleared, because absolute E rejects it.
- `mk4-fw-abs-extra`: the same with `retract_restart_extra = -1`.

What the comparison shows:

- The XL 2T, MK4 and `mk4-fw` outputs are identical.
- `mk4-fw-abs` loses 292 `G92 E0` lines. They followed a G10 when the firmware was already at E0. Master's extruder had subtracted the virtual retraction and reset E again.
- `mk4-fw-abs-extra` on master has 292 G10 and no G11: the extra of -1 cancelled each de-retraction. Head emits the 291 G11.
- `eabs.py` tracks the firmware's E over G92 with absolute E. G10 and G11 keep the position. In all three firmware rows both versions extrude the same net length (1264.1508 mm) with no backward extruding move.
