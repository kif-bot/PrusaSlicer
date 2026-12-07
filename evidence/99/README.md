# #99 Sequential-print arrange: evidence

The sequential arrange is restored in several slices of epic #7. This
directory collects the evidence of each slice.

## S1: libseqarrange builds again

Before (base 81b7d05616, master): `before/s1-cmake.txt`. The sequential solver is
commented out of the build, and it links libslic3r.

After (PR #574 head 5d0e5cebed, rebased on 81b7d05616): a full build and `ctest -j16`.
The review rounds then added `<iostream>` includes for Debug builds and a project
prefixed include guard (e9214b1be6: a Debug build of `libseqarrange`,
`sequential_decimator` and `libseqarrange_tests` and the full Release ctest pass),
and the branch was rebased on master 0c6aaad790 (bc3d40432d). Review round 3
removed a Debug-only print of the solver model after an unsatisfiable result
(82adabda5a: the Debug build and `ctest -R libseqarrange` pass, 25 test cases,
1216 assertions), and the stack was rebased on master b378fa7629 (d7e6b1dbd9).
Review round 4 found that the solver's trace, under the DEBUG of every Debug
build, wrote about 790 MB into the ctest log. It is now under its own SEQ_DEBUG
(f1a6dabf1e): the Debug `ctest -R libseqarrange` passes with a 984 byte log, also
under a 1 GiB address space limit, and the 9 solver sources of the test target
still compile with `-DSEQ_DEBUG`. The full ctest of the stack on top of it
passes 19 of 19, see `evidence/100/after/ctest.txt`.
`after/s1-ctest.txt` lists 19 test executables, all passed, including
`libseqarrange_tests`. `after/s1-libseqarrange-tests.txt` is the direct run
of the suite with the ctest filters (`~[Slow] ~[NotWorking]`): 25 test cases
and 1216 assertions passed.

## S4: arrange for sequential printing

Branch `epic/7-s4-seq-arrange` head f924513441 (review round 1), on master
b7a9c25f56 (S1, S2 and S3 merged). Release builds with tests, each in a fresh build
directory.

The CLI transcript is `s4-transcript.sh`, run with the launcher binary of the
build. It uses the CORE One profiles, `--complete-objects` and the default arrange
of the CLI. The inputs are:

- a 180 mm tall box, given first, and a 5 mm low box. On the CORE One the gantry
  reaches the whole bed above 170 mm, so the tall box can only be printed last;
- a 290 x 5 x 2 mm bar, longer than both sides of the 250 x 220 mm bed. It fits
  only turned diagonally.

- Before (master b7a9c25f56): `before/s4-cli.txt`.
  - The arrange packs the boxes and keeps the order, so the tall box is printed
    first. The collision check warns "Extruder will crash into tall.stl while
    printing low.stl". With `--fail-on-sequential-collision` nothing is exported
    (exit code 3).
  - The bar is left partially outside the bed (exit code 1), also with
    `--arrange-rotations`.
- After (head f924513441): `after/s4-cli.txt`.
  - Neither box run warns, the G-code is exported (exit code 0), and the low box
    is printed first.
  - Without `--arrange-rotations`, the sequential arrange fails with
    "Error: One of the objects is too large to fit the bed.", exit code 4
    (`exit_code_sequential_arrange_failed`) and no output files. With
    `--arrange-rotations` and `--fail-on-sequential-collision`, the bar is turned
    and the G-code is exported (exit code 0).

Tests:

- The CLI `[sequential]` tests on master, built with the new test file only
  (`exit_code_sequential_arrange_failed` written as the literal 4, since master
  does not have it): `before/s4-cli-test.txt`. Three of the new test cases fail:
  - "CLI --arrange with complete_objects arranges for sequential printing": exit
    code 3 for the collision;
  - "CLI fails when the arrange for sequential printing fails, and rotates on
    request": the run without rotations exits with 1, not 4, without the error,
    with and without `--fail-on-sequential-collision`. The section with rotations
    passes on master as well;
  - "CLI arranges transformed copies of several objects on several beds for
    sequential printing": exit code 3 for a collision.
- The new `[SequentialArrange]` tests in `fff_print_tests` and
  `slic3r-shared-tests` use the new API, so they do not compile on master.
- On the head:
  - `[SequentialArrange]` in fff_print_tests (with `[SequentialPrint]`): 18 test
    cases passed (395 assertions);
  - `[SequentialArrange]` in slic3r-shared-tests: 11 test cases passed (216
    assertions);
  - `[sequential]` in slic3r-app-cli-tests: 9 test cases passed (135 assertions).
    This includes the S3 two-bed project test, whose project is now made by the
    sequential arrange.
- `after/s4-ctest.txt`: the full ctest of the head (`ctest -j12`), 19 of 19 passed.
