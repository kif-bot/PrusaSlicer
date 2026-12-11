# #824, review round 1

Base: `d7ba7a356f` (master) with the tests of this round added.
Head: `faccc7ffc5` (branch `epic/7-824-degenerate-outline`; round 0 was `b30b83b345`).
Build: Release, build directory `build`. Catch2 splits a test filter at commas, so the comma in the S1 test name is escaped (`\,`).

## Tests of this round

| Item | Test | Before (base) | After (head) |
|---|---|---|---|
| S1 | `libseqarrange_tests` "The solver polygons of a tip or an edge contain those of the check, which contain the old ones" | passes, 440 assertions (a guard: libseqarrange is not changed) | passes, 440 assertions |
| S2 | `fff_print_tests` "Sequential arrange keeps the clearance of a tip exactly at a slice height" | **fails**: with spacing 0, Pyramid B is placed in the zone of the apex of Pyramid A, printed before it (1 of 15 assertions) | passes, 15 assertions |
| S3 | `fff_print_tests` "Sequential check keeps a clearance for a tip or an edge exactly at a slice height" | **fails** in all 6 cases (18 of 49 assertions): no conflict, an empty outline, no plater zone | passes, 52 assertions |

- **S1:** a point, a segment along X, a diagonal segment, a segment of 3 units and 40 random points and segments, at the convex slice of 23 mm and the box slice of 33 mm of the CORE One.
  - The outline adds a zone.
  - The arrangement ⊇ the check ⊇ the check before the envelope (as of 2.9.7), for the zones and the footprint.
  - Compared by the area left uncovered.
- **S2:** two pyramids of a 10 x 10 mm base whose apex lies exactly at 23 mm, and a box of 20 x 20 x 5 mm, arranged on a CORE One with spacing 0 and 6 mm.
  - The bed passes the collision check.
  - No object printed after a pyramid overlaps the zone of its apex (the 23 mm slice moved to the apex).
  - With a spacing, the zone is grown by the spacing less 0.1 mm.
- **S3:** a probe of 5 x 5 mm is printed after the object. Each case places it where only the zone of the slice at the height of the tip or edge reaches it:

  | Object | Probe offset (X, Y) |
  |---|---|
  | pyramid of 2 mm | (0, -55) |
  | pyramid of 23 mm | (0, -85) |
  | pyramid of 33 mm (box slice) | (100, -34) |
  | wedge of 2 mm | (0, -74) |
  | wedge of 23 mm | (0, -103) |
  | wedge of 23 mm, turned by 90 degrees | (31, -85) |

  The wedge has a 20 x 10 mm base, and its edge is 10 mm long.

## Why the wedge probes need the whole edge

Each probe sits in the band that only the zone of the whole edge reaches:
- **23 mm slice:** the polygon at Y -98 to -47 mm, moved along the edge (Y -5 to 5 mm), reaches Y -103 mm. Its midpoint reaches -98 mm.
- **2 mm slice:** the polygon reaches -69 mm. Moved along the edge, it reaches -74 mm.

The probe is 5 mm wide, so its near side lies in that band for an offset between 100.5 and 105.5 mm (71.5 and 76.5 mm). The probes at 103 mm and 74 mm keep 2.5 mm from both sides of the band, more than the margins of the check.

For the turned wedge, the edge lies along X (-5 to 5 mm). The X range of that polygon is -37 to 26 mm, so the zone of the edge reaches 31 mm. The probe sits at X 31 mm, covering X 28.5 to 33.5 mm.

The test proves the band directly. For each wedge it builds the plater zone of the midpoint of the edge alone, with the same preprocessing as the check, and requires that this zone does not reach the probe. A build that kept only the midpoint would therefore miss these conflicts.

## Other logs of the head

- `after/helpers.log`: the unit tests of the helpers, 21 assertions.
- `after/sequential-print.log`: all `[SequentialPrint]` tests, 7850 assertions in 30 test cases.
- `after/sequential-arrange.log`: all `[SequentialArrange]` tests, 186 assertions in 15 test cases.
- `after/ctest-summary.log`: full ctest (-j4), 22 of 22 suites passed.
