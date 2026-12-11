# #224 part 4, review round 1

Commit 10f4035ea3 ("Print: Keep the flow check of the widths of features not printed") on top of
e8142c30d1. A width of a feature not printed is still rejected when it gives no flow (at or below
about 0.215 x the layer height), with the existing error and setting. Before, such a width passed
validation and slicing ended in the G-code header with an invalid flow error that named no setting.

New cases of "Validation skips the widths of features not printed" (`tests/fff_print/test_print.cpp`):
- a 0.05 mm top infill width without top solid layers, at 0.3 mm layers: rejected;
- a 0.05 mm infill width at 0% density: rejected;
- a modifier covering the cube with 0% density and a 0.3 mm infill width, under an object with 15%
  density: validates; the same modifier at 15% is rejected (the modifier region is checked).

| run | result |
|---|---|
| `red-test.txt`: the r1 test file against the `Print.cpp` of e8142c30d1 | 2 of 17 assertions fail: the two 0.05 mm cases (lines 777, 808) |
| `head-test.txt`: head 10f4035ea3 | 17/17 pass |
| `head-ctest.log`: full `ctest -j4` on the head | 22/22 suites passed |

The modifier cases pass on e8142c30d1 as well: its skip is already per region. They were not run
against master.
