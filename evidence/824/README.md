# #824: clearance for a tip or an edge exactly at an extruder slice height

Base: `d7ba7a356f` (master). Head: `b30b83b345` (branch `epic/7-824-degenerate-outline`).

## Reproducer

New tests in `tests/fff_print`:

- `Sequential check keeps a clearance for a tip or an edge exactly at a slice height`
  (`test_sequential_gantry_zones.cpp`). The printer is a CORE One (`printer_model` COREONE, 250 x 220 mm bed). The objects:
  - a pyramid of a 10 x 10 mm base whose apex lies exactly at the 2 mm or 23 mm slice;
  - a wedge of a 20 x 10 mm base whose two-vertex edge, 10 mm long, lies exactly at the 2 mm or 23 mm slice.

  A probe of 5 x 5 mm, printed after the object, sits 55 mm (2 mm slice) or 85 mm (23 mm slice) in -Y.
  Only the zone of that slice reaches it. Expected:
  - a conflict (object, probe);
  - no conflict with the object 0.5 mm lower;
  - the plater hulls (`sequential_clearance_hulls()`, `sequential_clearance_hull()`) equal the outline of the check;
  - the plater gantry zone of the slice overlaps the probe.
- `Sequential clearance outline grows a tip or an edge by the clearance radius`
  (`test_sequential_clearance.cpp`): on a printer with only a clearance radius, the plater outline
  of a point is a disk and the outline of a segment is a stadium.

The base runs the same two tests. The unit tests of the new helpers (`sequential_outline()`,
`sequential_outline_above()`, `offset_sequential_outline()`) need the new API, so they run on the head only.

Command, from the build directory `build` (Release):

    tests/fff_print/fff_print_tests "<test name>,<test name>"

## Before (base + the new tests): `before/new-tests.log`

2 of 2 test cases fail, with 19 of 40 assertions failing. In all four cases:
- the outline at the slice is empty (0 points);
- the check reports no conflict;
- the plater zone is empty.

The outline of a point or of a segment is empty. The 0.5 mm lower controls pass.

## After (head)

- `after/new-tests.log`: all tests passed (40 assertions in 2 test cases).
- `after/helper-tests.log`: all tests passed (21 assertions in 3 test cases).
- `after/sequential-print-tests.log`: all `[SequentialPrint]` tests passed (7831 assertions in 30 test cases).
- `after/ctest-summary.log`: full ctest, 22 of 22 suites passed.

## Review round 1

See `r1/README.md`: more probes, the arrange, the libseqarrange invariant, and the cleanup.
