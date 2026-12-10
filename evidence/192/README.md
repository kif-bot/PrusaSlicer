# #192: Grid and snug support avoid other objects nearby

Branch `epic/20-support-grid-avoid-objects` (PR for #192), on master `0f0072fd7f`. Part (a) of #191 (#803) did this for
organic support. This applies the same obstacles to the grid and snug support generator (`SupportMaterial.cpp`).

## Tests

- `test-master.txt`: the new tests built with the master library files (the obstacle functions mapped to their names in
  master). Failing on master:
  - grid and snug: support inside the block on every support layer up to 7.9 mm, and no bottom interface layer on the
    block (the support passes through it);
  - support on the build plate only: support inside the block footprint up to the plate (it passes through the block);
  - moving the block next to the table: the support of the table stays valid.
  The test with the block 20 mm away passes on master, as it should.
- `test-fix.txt`: with this change, the 4 new tests, `[SupportMaterial]` and `[PrintApply]` pass; full build and ctest.
- `test-prefix.txt` (r1 review): the library before the fix of the top surfaces of the neighbours, with the later tests.
  The leaning wall gives 938 mm of interface lines along the wall. (The block "not under the overhang" was 5 mm from
  the plate in that run, within the reach of the support; the test now uses 9 mm.)
- `test-fix.txt`, second part: with the fix (660f56f0e5), the 7 new tests, `[SupportMaterial]` 25/25,
  `[PrintApply]` 11/11, full build and ctest 22/22.

## Pending

The slicing time gate (5x5 grids with grid and snug support against master) and the corpus run (single objects with
grid and snug support must be unchanged) wait for build capacity.

## Limits

The same as for organic support (#803): obstacles within a 10 mm bounding-box margin; for objects with several
instances only obstacles next to all instances at the same offset (#811); not with a raft (#804); none in sequential
printing. The raft of a neighbour and the thick bridges of a neighbour are not taken into account.
