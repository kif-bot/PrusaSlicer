# #124: automatic support points never finish (`prusa3d/PrusaSlicer#16353`)

Fixed by the commit "Fix #16353: SLA: Automatic support points never finish on thin walls"
(PR: see the issue comment).

Revisions:
- before: PR base `b7a9c25f569d238c44d0737c726dd26ec70a1978`. The unit test run adds only the test of the PR.
- after: PR head `35aa36918c7e334f59e3c16918da72cae6fcc0e3`.

## Reproducer

1. CLI, SL1S SPEED, `0.05 Normal @SL1S`, with the two models attached to the upstream report. The
   files are not stored here because their licence is unknown. The Anycubic printer of the report
   is not bundled, so the mesh of `failing.3mf` was exported to an STL and sliced on SL1S.
   - before: both runs are killed after 300 s (`before/cli-wing.txt`, `before/cli-failing.txt`).
     The busy thread is in `std::sort` inlined from `move_duplicit_positions()`, under
     `align_samples()` and `uniform_support_island()` in the support points step.
   - after: both archives are written, in 5 s and 2 s (`after/cli-*.txt`).
2. Unit test added by the PR, `sla_print_tests "Sample frame with thin walls"`: a synthetic
   rectangular frame with thin walls and thick ends.
   - before: killed after 300 s (`before/unit-tests.txt`).
   - after: passes, no two support points coincide (`after/unit-tests.txt`). The tests of the
     duplicit points added in review pass too.
3. With assertions enabled (`after/assertions.txt`), each test case run alone: the same 9 test
   cases fail on the PR base (40 test cases) and on the PR head `35aa36918c7e334f59e3c16918da72cae6fcc0e3` (44 test cases). None of
   them is added or touched by the PR (filed as #612). The 4 test cases added by the PR pass.

## Root cause

The thin-part sampler places several points at one position. `move_duplicit_positions()` moves
one point of a coincident pair halfway back to its previous position, which is the same position,
so the point never moves and the loop never ends. Only a debug assertion guarded the progress.

![before](before/cli.png)
![after](after/cli.png)
