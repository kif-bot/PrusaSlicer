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

Merged as #597 (head e456993180, on master cf68f5fb14). Review round 6 changed
only how the CLI applies the arrange it has checked (slicing now applies the
checked result instead of solving again); the CLI transcripts below were made
on round 5 and their output is the same on the merged head, where the full
ctest passes 20 of 20 and the new test "Applying a checked sequential arrange
does not solve again" passes. `cli-before-after.png` shows `before/s4-cli.txt`
and `after/s4-cli.txt` side by side.

Branch `epic/7-s4-seq-arrange` head a2a2c132af (review round 5), on master
f4235160ee (S1, S2 and S3 merged). Release builds with tests. Master changed
build files since round 4, so the head was built in a fresh build directory on
0e9514e731 and incrementally after the last rebases (#621, SLA output; #599,
favourite printers; no build file). The master runs are on 0e9514e731.

The CLI transcript is `s4-transcript.sh`, run with the launcher binary of the
build. It uses the CORE One profiles, `--complete-objects` and the default arrange
of the CLI. The inputs are:

- a 180 mm tall box, given first, and a 5 mm low box. On the CORE One the gantry
  reaches the whole bed above 170 mm, so the tall box can only be printed last;
- a 290 x 5 x 2 mm bar, longer than both sides of the 250 x 220 mm bed. It fits
  only turned diagonally.

- Before (master 0e9514e731): `before/s4-cli.txt`.
  - The arrange packs the boxes and keeps the order, so the tall box is printed
    first. The collision check warns "Extruder will crash into tall.stl while
    printing low.stl". With `--fail-on-sequential-collision` nothing is exported
    (exit code 3).
  - The bar is left partially outside the bed (exit code 1), also with
    `--arrange-rotations`. With `--save`, the configuration is still written
    (to the `-o` path, `print.gcode`).
  - The bar and the low box scaled to half are exported.
  - Without slicing, the bar merged with the low box is exported as a 3MF
    (exit code 0), without any message about the bar.
  - With `--duplicate-grid 2,1 --align-xy 20,20`, the tall box and the bar are
    both exported as a 3MF (exit code 0).
- After (head a2a2c132af): `after/s4-cli.txt`.
  - Neither box run warns, the G-code is exported (exit code 0), and the low box
    is printed first.
  - Without `--arrange-rotations`, the sequential arrange fails with
    "Error: One of the objects is too large to fit the bed.", exit code 4
    (`exit_code_sequential_arrange_failed`) and no output files, also with
    `--save`. With `--arrange-rotations` and `--fail-on-sequential-collision`,
    the bar is turned and the G-code is exported (exit code 0).
  - The bar and the low box merged and scaled to half are exported: the arrange
    of `--merge` sees the bar too large, but only the arrange before slicing,
    after `--scale`, decides.
  - Without slicing, the same holds: the bar merged with the low box and
    exported as a 3MF fails with exit code 4 and writes nothing; scaled to half
    it is exported. The final sequential arrange runs after all transformations
    and before any writer, also without slicing.
  - With an explicit placement (`--duplicate-grid 2,1 --align-xy 20,20`), the
    tall box is exported as on master: the arrange only checks. The bar fails
    the check with exit code 4 and writes nothing.

Explicit placement (`s4-center.sh`, `before/s4-center.txt`,
`after/s4-center.txt`): the tall and the low box merged, with `--center 50,50
--export-3mf --export-gcode`. The script prints the build items of the 3MF and
the object order of the G-code.

- On master and on the head, the 3MF build items are the same (translations
  (87.5, 40) and (-7.5, 40), centred on (50, 50)): an explicit placement keeps
  the layout of the transforms for the model exports.
- The head slices the arranged layout, low box first and tall box last (exit
  code 0). Master centres its ordinary arrange on (50, 50) for slicing, which
  pushes the low box partly off the bed: "Some objects are partially outside of
  the bed", exit code 1, no G-code.

Tests:

- The CLI `[sequential]` tests on master, built with the new test file only
  (`exit_code_sequential_arrange_failed` written as the literal 4, since master
  does not have it): `before/s4-cli-test.txt`, with the temporary paths
  shortened. Four of the new test cases fail:
  - "CLI --arrange with complete_objects arranges for sequential printing": exit
    code 3 for the collision;
  - "CLI fails when the arrange for sequential printing fails, and rotates on
    request": without rotations the run exits with 1, not 4, without the error,
    with and without `--fail-on-sequential-collision`; with `--save` and
    `--export-3mf` files are written; without slicing, a failed arrange of
    `--merge` (`--export-3mf`) or `--duplicate` (`--export-stl`, `--save`)
    exits with 0 and writes its files. The sections with rotations and with `--scale`
    after `--merge` or `--duplicate` pass on master as well;
  - "CLI arranges transformed copies of several objects on several beds for
    sequential printing": exit code 3 for a collision;
  - "CLI keeps an explicit placement in the model exports with
    complete_objects": the grid section passes; the bar with the grid exits
    with 0 and writes the 3MF; the `--center` section exits with 1 (see
    above), although its 3MF is centred as on the head.

  The new "CLI keeps the ordinary arrange of --duplicate with --dont-arrange and
  complete_objects" passes on master: it checks that the base behaviour is kept.
- The new "CLI --duplicate of a loaded project arranges only the selected
  printer" (`CLIMultiBedTests`) passes on master too, built with the master
  test file plus this test case: it checks that `--duplicate` of a loaded
  two-printer 3MF moves nothing and adds no bed on the unselected printer, as
  on base.
- The new `[SequentialArrange]` tests in `fff_print_tests` and
  `slic3r-shared-tests`, and "CLI arranges an object on no bed for the selected printer only" in `CLIMultiBedTests`,
  use the new API, so they do not compile on master.
- On the head:
  - `[SequentialArrange]` in fff_print_tests (with `[SequentialPrint]`): 19 test
    cases passed (410 assertions);
  - `[SequentialArrange]` in slic3r-shared-tests: 15 test cases passed (422
    assertions);
  - `[sequential]` in slic3r-app-cli-tests: 11 test cases passed (190 assertions).
    This includes the S3 two-bed project test, whose project is now made by the
    sequential arrange;
  - "CLI arranges an object on no bed for the selected printer only" in
    slic3r-app-cli-tests: passed (13 assertions);
  - "CLI --duplicate of a loaded project arranges only the selected printer" in
    slic3r-app-cli-tests: passed (14 assertions).
- `after/s4-ctest.txt`: the full ctest of the head (`ctest -j8`), 20 of 20 passed.

## S5: the arrange dialog in sequential mode

Branch `epic/7-s5-gui-parity` head 271559ef43 (with #98). The arrange dialog
says that sequential printing is active, as in 2.9.7: see
`evidence/98/compare-5-arrange-dialog.png` and `evidence/98/README.md`.
