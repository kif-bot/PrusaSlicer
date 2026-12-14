# #192: Grid and snug support avoid other objects nearby

Branch `epic/20-support-grid-avoid-objects` (PR for #192), on master `0f0072fd7f`, master `0f82746e90` merged in later. Part (a) of #191 (#803) did this for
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
- `test-prefix.txt` (r1 review): the r1 library (55b8281c46, without the safety offset and the opening of the tops of
  the neighbours) with the tests of the fix commit, in an earlier version:
  - the leaning wall fails with 938 mm of interface lines along the wall;
  - the control block was 5 mm from the plate in that run, within the reach of the support, so it failed for that
    reason; the final test puts it at 9 mm and was not run on the r1 library;
  - the "other slicing setups" test did not run there (its name then contained commas, which the test filter splits).
- `test-fix.txt`, second part: with the fix (660f56f0e5), the 7 new tests, `[SupportMaterial]` 25/25,
  `[PrintApply]` 11/11, full build and ctest 22/22.

## Merge of master, slicing time and corpus

- `test-merge.txt`: master `0f82746e90` merged into the PR (head `5948272dac`; only the test file conflicted, both
  sides had appended tests): `[SupportMaterial]` 26/26, `[PrintApply]` 12/12, ctest 22/22.
- `perf.txt` (`perf.sh`, `tm2.py`, models from `mkgrid.py` with the arguments in the header of `perf.txt`): base = the
  same build with the master versions of the 8 changed library files, 8 reserved logical CPUs, 5 runs per variant
  alternating. g5c: every table has a block under its plate, so its support rests on another object. g5o and g10o:
  tables 3 mm apart, so every object has neighbours within the 10 mm margin (the obstacles are computed), but none
  under its support. Peak RSS is the maximum over the 5 runs.

| model | style | median wall s | fastest wall s | median CPU s | peak RSS MB |
|---|---|---|---|---|---|
| g5c | grid | 6.08 → 6.19 (+1.8%) | 5.69 → 5.87 (+3.2%) | 31.7 → 33.4 (+5.2%) | 1132 → 1170 (+3.3%) |
| g5c | snug | 6.01 → 6.11 (+1.7%) | 5.72 → 5.92 (+3.5%) | 33.5 → 33.5 (+0.1%) | 1107 → 1136 (+2.5%) |
| g5o | grid | 4.67 → 4.55 (-2.6%) | 4.56 → 4.46 (-2.2%) | 26.8 → 25.6 (-4.7%) | 1043 → 1036 (-0.7%) |
| g5o | snug | 4.50 → 4.43 (-1.6%) | 4.39 → 4.41 (+0.5%) | 25.1 → 24.4 (-3.1%) | 1041 → 1048 (+0.6%) |
| g10o | grid | 11.31 → 11.67 (+3.2%) | 11.18 → 11.18 (+0.0%) | 66.2 → 65.7 (-0.8%) | 1250 → 1266 (+1.2%) |
| g10o | snug | 12.56 → 13.51 (+7.6%) | 11.94 → 12.67 (+6.1%) | 69.2 → 77.0 (+11.3%) | 1256 → 1258 (+0.1%) |

  All within the 20% gate. With support resting on other objects (g5c) the cost is consistent across both styles and
  statistics: +2% to +4% slicing time and +2.5% to +3.3% peak memory. The other differences are within the spread of
  the runs (on g10o snug the base runs alone spread by 32% in wall time and the means differ by -0.3%), so the
  +7.6% median there is not a measured regression. The cores were reserved but not fully quiet. The models are 14 mm
  tall; the obstacle outlines are computed per object layer, so their cost grows with the height, as does the rest of
  the slicing.
- `corpus-hashes.txt`: the single-object corpus (standard models with snug, grid and organic support, build plate only
  variants, the issue projects), two runs of base and two of the PR, all four lists: all G-code identical. Not
  covered by it: `i231` and `i231nm` give no G-code on master either, and `i185` and `i186` do not load in 3.0
  (their printer has no 3.0 profile).
- `spread-hashes.txt`: g4s (4x4 tables 15 mm apart, no neighbour within the margin) and g5o (3 mm apart, neighbours
  within the margin but none under any support), grid and snug, two runs of base and of the PR: all G-code identical.

## Limits

The same as for organic support (#803): obstacles within a 10 mm bounding-box margin; for objects with several
instances only obstacles next to all instances at the same offset (#811); not with a raft (#804); none in sequential
printing. The raft of a neighbour and the thick bridges of a neighbour are not taken into account.
