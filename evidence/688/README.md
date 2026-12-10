# #688: negative extra length on restart

Head cf505d9ed1 (on master afeb085b6f), with two commits:

- 821b434d13 changes `Extruder::set_retracted()`, `Extruder::unretract()`, `GCodeWriter::can_unretract_while_moving()` and `GCodeWriter::unretract()`. It adds two tests in `tests/fff_print/test_retraction.cpp`.
- cf505d9ed1 (review round 1) makes `GCodeWriter::unretract()` reset E after every firmware de-retraction. It adds an absolute-E firmware test in `test_retraction.cpp` and a wipe tower test in `test_tool_change_motion.cpp`.

## Head

- `ctest.txt`: a full build and ctest give 22/22 suites.
- `tests.txt`: `[retraction]` (13 cases), `[Multi]`, `[ToolChangeMotion]`, `[AvoidCrossingPerimeters]` and `[PressureAdvance]` all pass.

## Controls (`tests.txt`)

- **Without the E reset after G11** (the `GCodeWriter.cpp` of 821b434d13): "Firmware de-retraction keeps absolute E in sync with a negative extra length on restart" fails. The filament start G-code primes to E1, and nothing resets E after G11, so the first extrusion goes from E1 back to E0.10336. Master passes this test, because its unclamped de-retraction leaves a non-zero virtual E and the writer resets it.
- **Master sources** (`Extruder.cpp` and `GCodeWriter.cpp` restored, tests kept):
  - "A negative extra length on restart after a tool change keeps the de-retraction in place" fails with -1.5 mm. Master spreads 10 de-retractions that push back -0.5 mm. The control with an extra of 0 spreads on both.
  - "A template may report a negative extra length on restart" fails in both generated cases. The slice throws `Custom G-code reports negative z_restart_extra`.
  - "A negative extra length longer than the retraction de-retracts nothing" fails with normal retraction. Every de-retraction turns into a further retraction of 0.5 mm (`G1 E-.5`).

The last two master results come from the first revision's run. In that run the second test compared G10 and G11 counts for firmware retraction. That comparison could not hold, because the end-of-print G10 has no G11. The test now requires a G11 before every extrusion that follows a G10. The normal-retraction part, which fails on master, is unchanged.
