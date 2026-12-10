# #675: Signed overflow in the distance from a box of scaled coordinates

Commit `671a4c0300` on `epic/15-aabb-distance-overflow`, based on master `93a26be07b`.

The squared distance of a point from a box, `Eigen::AlignedBox::squaredExteriorDistance`, is computed
in the scalar type of the box. Boxes of scaled 32-bit coordinates overflow it for any distance over
46340 units (0.05 mm). The fix computes the distance in double in `AABBTreeIndirect.hpp`
(the nearest-primitive and within-distance searches) and in `BoundingBox.cpp` (`distance_squared` and
`distance` of a box from a point, and `distance` between two boxes).

## Reproducers

Two new tests, built with `-fsanitize=signed-integer-overflow -fno-sanitize-recover=signed-integer-overflow`
(RelWithDebInfo, the script runs each binary with the tag filter shown):
- `Bounding box distance of scaled coordinates far apart` in `slic3r-biz-algorithms-tests`
  (`[algorithms-bounding-box]`): the distance of a point 3 mm away from a box.
- `Lines of scaled coordinates, distance from a point far away` in `libslic3r_tests` (`[AABBIndirect]`):
  the nearest line of an AABB tree to a point 3 mm away.

## Files

- `sanitizer-on-master-with-tests.txt`: master with the two tests added. Both binaries abort at the first
  overflow, `3000000 * 3000000 cannot be represented in type 'int'` in `AlignedBox.h`.
- `sanitizer-on-fix.txt`: the fix under the same sanitizer. 28 assertions in 16 test cases and
  32 assertions in 4 test cases pass.
- `sanitizer-sequential-print-on-fix.txt`: `[SequentialPrint]` of `fff_print_tests` under the sanitizer,
  as a user of the AABB tree distance: 3221 assertions in 16 test cases pass. The error lines are the
  messages that the tests expect.
- `ctest.txt`: all 22 suites of the normal Release build pass on the fix.
