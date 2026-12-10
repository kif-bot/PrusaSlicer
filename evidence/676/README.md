# #676: Sequential check and arrange of an object far from its origin, or out of the coordinate range

Fix: branch `epic/7-676-range-diagnostics`, commits `a635342beb` (normalisation, option a) and
`b585347872` (distinct report, option b), on base `067b8a1363`.

## Reproducers

- `tests/fff_print/test_sequential_clearance.cpp`
  - "Sequential clearance, check and arrange of an object far from its origin": the 10 mm square
    of #651, whose mesh lies 1045 mm from its origin on the CORE One bed, compared with the same
    square centred on its origin (check verdicts for six positions of a second object, arranged
    positions, plater outline).
  - "Sequential check and arrange of an object whose zone leaves the range of Clipper": a 300 mm
    object, 30 mm tall, on a 1000 mm bed without gantry data (generic gantry spanning the bed on
    both sides of the nozzle). It fits the bed but stays out of the range about its own center.
- `tests/fff_print/test_sequential_collision.cpp`, "Print reports a sequential collision as a
  warning": the same case through the slicing, expecting the warning payload naming the object.
- `src/libseqarrange/test/seq_test_interface.cpp`, "An object far from its origin is solved about
  its center": the shift is zero for ordinary objects; far and centred objects give identical
  verdicts and positions; the remaining range rejection carries the id of the object.

## Before (base `067b8a1363`)

The base cannot compile the tests that use the new API, so `before/base-tests.diff` applies the
far-from-origin test case (base API only) and a base-only probe of the out-of-range case.

- `before/far-from-origin.txt`: fails. The check throws `OBJECT TOO LARGE` and the arrange returns
  `ObjectTooLarge` (status 2) for a square that fits the bed.
- `before/out-of-range-probe.txt`: the out-of-range object gets the same exception, message and
  arrange status as an object larger than the bed, so the user is told to check that the objects
  fit the bed.
- `before/sequentialprint.txt`: `[SequentialPrint]` on the base with the applied test, 1 failed
  test case (the one above).

## After (head `b585347872`)

- `after/far-from-origin.txt`: passes. The far square is checked and arranged as the centred one,
  moved by 1045 mm. The plater outline stays empty, as on the base (it is built in the coordinates
  of the instance, out of the range of the 32-bit Clipper).
- `after/out-of-range.txt`: passes. The check throws `ObjectOutOfRangeException` naming the object,
  the arrange returns `ObjectOutOfRange`, and an object larger than the bed is still reported as too
  large.
- `after/print-warning.txt`: passes, including the warning payload naming the object.
- `after/libseqarrange-far.txt`: passes.
- `after/suites.txt`: `[SequentialPrint]`, `[SequentialArrange]` and the whole libseqarrange suite
  pass.
- `after/ctest.log`: full ctest, 22 of 22 suites passed.

User-visible messages (`DisplayStrings.cpp`):

- Check: "Sequential printing could not be checked for collisions: {0} with the extruder and gantry
  exceeds the coordinate range of the check."
- Arrange: "One of the objects with the extruder and gantry exceeds the coordinate range of the
  arrange for sequential print."
