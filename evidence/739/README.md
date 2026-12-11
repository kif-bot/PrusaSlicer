# Evidence: #739, #835, #785 (coordinate range of the sequential check and arrange)

Branch `epic/7-739-range-hardening`, five commits on master `a7338c879c`:

| Commit | Issues | What |
|---|---|---|
| `dfd9edb716` | #785, #739 (4, 5), #835 (4) | libseqarrange: the Clipper range of every level, including the box levels; header docs; unused overload and no-op `normalize()` removed; comment of `place_ObjectAloneOnPlate()` |
| `3af188649e` | #739 (2) | SequentialPrint: a mesh beyond coord_t relative to its origin is reported by name (check, arrange input, desktop arrange) |
| `f0f860e4d7` | #739 (3) | Print: an unnamed object out of the range gives the generic warning |
| `0c2936d2a2` | #739 (1), #835 (1, 3) | Sequential arrange: rotation and spacing growth checked against coord_t and the Clipper range; a rotation is chosen so that the position fits coord_t |
| `403ad2803c` | #835 (2) | libseqarrange: the check takes the shift decision of the arrange |

## How it was run

- "before" is master `a7338c879c` plus the new test files of the branch, without the fixes.
- "after" is the head of the branch (`403ad2803c`).
- Both are Release builds in `build`.
- Each log is the output of one test binary with a Catch2 filter:
  - `libseqarrange_tests` for the files that start with `785` or `835-2`;
  - `slic3r-shared-tests` for `739-2-interactor`;
  - `fff_print_tests` for all the others.
- `fff-SequentialPrint-all.log` runs the whole `[SequentialPrint]` tag. It covers every section of the new test case, including the two sections that have no single "before" log (see below).

## Results

| Test (log) | Before | After |
|---|---|---|
| `785-box-levels`: 50 mm box at 800 mm, MK3S convex levels pass, box levels must throw | FAILED (no exception) | passed |
| `835-2-shift-decision`: 20 mm square swept 990–1010 mm in 0.1 mm steps, check and arrange take the same shift | FAILED at 1004.5 and 1004.6 mm (check 0, arrange 994.5 / 994.6 mm) | passed (145 in place, 56 moved, 2 in the band) |
| far: a mesh 2195–2205 mm from its origin is reported by name (check and arrange input) | FAILED "The check did not fail" (in `fff-SequentialPrint-all.log`, section then named "...by name, not wrapped") | passed |
| far: a 245 x 10 mm bar 1600 mm from its origin in X and Y, arranged with rotations | passed (the overflow became INT_MIN, an unfitting box: undefined behaviour without a visible effect) | passed |
| far: a 20 mm box 1990–2010 mm left of its origin is rotated so that its position fits | FAILED (rotation 0) | passed (rotated) |
| far: spacing of a box 1890 mm from its origin; a box whose spacing passes coord_t is reported | FAILED (not reported as out of range) | passed |
| far: boxes across the band arranged with a small square, the check accepts the result | passed (in `fff-SequentialPrint-all.log`) | passed |
| `739-3-empty-name`: unnamed object out of the range gives the generic warning | FAILED (payload with an empty name) | passed |
| `739-2-interactor`: the desktop arrange names a mesh 2200 mm from its origin | passed (reported through another path on the base) | passed |
| `fff-SequentialPrint-all` | 2 of 31 test cases failed | all passed (8417 assertions); "close to the range keeps its verdicts" unchanged (530, 651, 370, 729) |

Two sections had commas in their names, which the section filter of the "before" run did not match. They were renamed for the "after" run. Their "before" results are in `before/fff-SequentialPrint-all.log`.

The full ctest of the head is in `after/ctest-summary.log`.

## Round r1 (review r1 of #892)

Tests only: see `r1/README.md`. Round 0 left the instance-height check untested on the ground that it "would need a mesh over 2147 mm tall". That was wrong, since such a prism is cheap. It is now tested by `An instance taller than coord_t is reported by name`, which fails on the base and passes on the head.

## Round r2 (review r2 of #892)

The CLI now names an object out of the range of the sequential arrange. A test slices an STL whose mesh is beyond `coord_t`. See `r2/README.md`. The round-r1 claim that the CLI cannot reach that arrange was wrong; `r1/README.md` is corrected.
