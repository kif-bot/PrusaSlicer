# #563 Sequential print order: evidence

Reproducer: the new test `Sequential print follows the model object order` in
`tests/fff_print/test_sequential_print.cpp` slices three objects with two
instances each (added as C, A, B) with `complete_objects` and OctoPrint labels,
and reads the order of the label blocks that extrude from the G-code.

- `before/test.txt`: the test on master 81b7d05616 (the new test, the old
  `GCode.cpp`). It fails: the first instances of all objects are printed
  first (C0, A0, B0, C1, A1, B1).
- `after/test.txt`: the same test on the PR head. It passes: C0, C1, A0, A1,
  B0, B1.
- `after/ctest.txt`: the full ctest of the PR head, 18 of 18 passed.
