# #676 review round 1 of PR #709: shift only objects out of the range, grown by one step

Lead of the review: "a boundary case where the rounded shift can shrink the collision zone for a
layout that master already checks". Confirmed on `b585347872`, fixed in `4f9abdef3c`.

## `probe/`: the lead on `b585347872`

- `probe-b585347872.txt`: a 10 mm square centred at (1040.03, -0.03) mm from its origin, with a
  20 mm extruder slice. The range check of the base accepts it, but `calc_ObjectRangeShift()`
  moved it by 1040 mm, and its solver polygon and zone lost one solver step (0.1 mm) on the -X
  side (x 10350 -> 10351, zone 10150 -> 10151, in solver steps).
- `boundary-sweep-b585347872.txt`: the sweep test below on `b585347872`: the left side is free of
  conflict at step 649 instead of 651 on the base, so a layout that the base reports as a conflict
  was accepted.

## The sweep test

`before/boundary-sweep-test.cpp` (in the head as "Sequential check of an object close to the range
keeps its verdicts", `tests/fff_print/test_sequential_clearance.cpp`): a CORE One 10 mm square
whose mesh lies 1021.03 to 1031.03 mm from its origin, within the range; a small square printed
after it is moved away from it in steps of 0.05 mm on each side; the first step without a conflict
is recorded.

| | right | left | up | down |
|---|---|---|---|---|
| base `067b8a1363` (`before/boundary-sweep.txt`) | 530 | 651 | 370 | 729 |
| `b585347872` (`probe/boundary-sweep-b585347872.txt`) | 530 | 649 | 370 | 729 |
| head `4f9abdef3c` (`after/boundary-sweep.txt`) | 530 | 651 | 370 | 729 |

## `after/`: head `4f9abdef3c`

- `libseqarrange-range.txt`: the interface test: bit-identical solver input for objects within the
  range (also the boundary object above), zones of a moved object containing those of the centred
  object, a check at least as strict, a conflict-free arrangement, the id of a remaining range
  rejection.
- `far-from-origin.txt`, `sequentialprint.txt`, `sequentialarrange.txt`, `libseqarrange.txt`: pass.
- `ctest.log`: full ctest, 22 of 22 suites passed.
