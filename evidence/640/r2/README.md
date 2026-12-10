# #640 review round 2 (head 8a29ba9fec)

Commit 8a29ba9fec `Arrange: Tell a refused checked sequential arrange from nothing to place`.

`ArrangeInteractor::apply_checked_sequential_arrange()` returned false both for a refusal and for
a valid result with nothing to place. At aad4489ec9 the CLI told the two apart from the payload
alone. So a record found under the right project and printer keys, with no placements and another
project id inside, passed as "nothing to place" although the interactor had refused it.

The fix adds `ArrangeInteractor::apply_checked_sequential_arrange_outcome()`, which returns
`Applied`, `NothingToPlace` or `Refused` after the interactor's own checks: the solver result, the
project and its selection, the printer, then the refusals of `arrange_beds()`. The boolean
`apply_checked_sequential_arrange()` returns the same values as before (Applied → true) for
`arrange_beds()` and the other callers. The CLI fails on `Refused` only.

## Tests

- `slic3r-shared`: "Applying a checked sequential arrange tells a refusal from nothing to place".
  An empty result under the keys of a checked one is `NothingToPlace`. With another project id,
  another printer, or no solver result it is `Refused`. A placed result with another project id
  is `Refused`. Nothing changes in these cases. The checked result itself is `Applied`. This test
  uses the new API, so it does not compile before 8a29ba9fec.
- CLI, new section "The checked result has nothing to place but names another project" (one cube,
  complete_objects, `--center`, `--export-3mf`, `--export-gcode`). `on_checked` keeps the record
  under its keys, clears the placements and sets the embedded project id to `INVALID_ID`.
  Expected: exit 1, one solve, the internal error, and only the 3MF.
- CLI, "CLI applies a checked sequential arrange with nothing to place as no change" (from round 1)
  still passes: exit 0, 3MF and G-code.

## Before

`before/new-tests.txt`: the head, with the CLI's `ProcessTransform.cpp` of aad4489ec9
(`before/cli-of-aad4489ec9.patch`, reversed from the head). The new section fails: exit 0, no
internal error, and the G-code written. The valid no-op test passes there as well.

## After (head 8a29ba9fec)

- `after/new-tests.txt`: both CLI tests pass.
- `after/cli-sequential.txt`: `[sequential]`, 15 test cases, 239 assertions passed.
- `after/shared-ArrangeInteractor.txt`: `slic3r-shared-tests [ArrangeInteractor]`, 21 test cases,
  554 assertions passed.
- `after/SequentialArrange.txt`: `slic3r-shared-tests` (17 test cases, including the new one) and
  `fff_print_tests` (12 test cases) pass. `slic3r-shared-wx-tests` skips itself without a display
  here, and passes under ctest.
- `after/ctest.txt`: the full ctest at -j8, 22 of 22 passed.
