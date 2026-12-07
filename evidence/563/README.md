# #563 Sequential print order: evidence

Reproducer: the new test `Sequential print follows the model object order` in
`tests/fff_print/test_sequential_print.cpp` slices three objects with two
instances each (added as C, A, B, at X positions that do not follow that order,
the first instance behind the second one, the second one rotated, so that it
has a PrintObject of its own, which comes first) with `complete_objects` and OctoPrint labels, and reads
the order of the label blocks that extrude from the G-code.

- `before/test.txt`: the test on master 81b7d05616 (the new test, the old
  `GCode.cpp`). It fails: the first instances of all objects are printed
  first (C0, A0, B0, C1, A1, B1).
- `before/test-plain-traversal.txt`: the test against a sort that is left out
  (instances in the order of the PrintObjects). It fails too (C1 before C0),
  so the test does not pass by the order of the PrintObjects.
- `after/test.txt`: the same test with the fix (commit 101b2f14b9). It passes:
  C0, C1, A0, A1, B0, B1.
- `after/ctest.txt`: the full ctest of the fix on master 81b7d05616, 18 of 18
  passed (before the test was strengthened; the strengthened test and
  `fff_print_tests` pass on the fix too).
