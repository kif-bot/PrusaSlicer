# #688: negative extra length on restart

Head 821b434d13 (on master afeb085b6f). It changes `Extruder::set_retracted()`, `Extruder::unretract()`, `GCodeWriter::can_unretract_while_moving()` and `GCodeWriter::unretract()`, and adds two tests in `tests/fff_print/test_retraction.cpp`.

## Head

- `ctest.txt`: a full build and ctest give 22/22 suites.
- `tests.txt`: `[retraction]` (11 cases), `[Multi]`, `[AvoidCrossingPerimeters]` and `[PressureAdvance]` all pass.

## Master (fix removed: `Extruder.cpp` and `GCodeWriter.cpp` restored, new tests kept)

- "A template may report a negative extra length on restart" fails in both generated cases (extra -0.1 and -5). The slice throws `Custom G-code reports negative z_restart_extra`.
- "A negative extra length longer than the retraction de-retracts nothing" fails with normal retraction. With a retraction of 1 mm and an extra of -1.5 mm, every de-retraction turns into a further retraction of 0.5 mm (`G1 E-.5`).

The master run used an earlier revision of the second test, which compared the G10 and G11 counts for firmware retraction. That comparison could not hold, because the end-of-print G10 has no G11. The test now requires a G11 before every extrusion that follows a G10. The normal-retraction part, which fails on master, is unchanged.
