# #640 Sequential arrange CLI: exit code 4 only for the gate, a single solve

Branch `epic/7-640-cli-exit4`, on master 69061cd24c:

- d96ad35262 `CLI: Count the sequential arrange solves in a test`: test hooks for the
  sequential arrange of the CLI (`SequentialArrangeTestHooks`, set like the offscreen context
  provider), plus the CLI test that exactly one solve runs.
- 86fcff185c `CLI: Reserve exit code 4 for the sequential arrange before the writers`:
  `perform_slicing_exports()` reports a failed arrange after the writers as an internal error
  with `EXIT_FAILURE`, plus the CLI test that forces this path.

All runs: Release build, the CLI tests in `src/slic3r-app-cli`, filter `[sequential]`.
Only the 5 changed files differ between the variants below. Every other file is the same.

The runs below were made on b1ebe1a60a. 86fcff185c has the same tree, and only its commit
message changed (it adds the exit code table).

## Exit codes of the CLI after this change

| Code | Meaning |
|---|---|
| 0 | Success, also `--help`. |
| 1 | `EXIT_FAILURE`: any other error (loading, writing, slicing, options that cannot be combined), and now also the internal error of a sequential arrange that fails after the writers. |
| 3 | `exit_code_sequential_collision`: `--fail-on-sequential-collision` found a collision; nothing was exported. |
| 4 | `exit_code_sequential_arrange_failed`: only the arrange for sequential printing that failed before any writer; nothing was written. |
| 100-127 | A command line that cannot be read, from CLI11 2.5.0 (e.g. 104 `ConversionError`, 105 `ValidationError` for a refused option value, 109 `ExtrasError`). |

## The new tests

1. "CLI slices with the sequential arrange checked before the model exports, without solving
   again": one 20 mm cube, complete_objects, `--center 50,50`, `--export-3mf`,
   `--export-gcode`. It counts the solver starts with the `on_solve` hook and expects exactly 1.
2. "CLI reports a failed sequential arrange after the model exports as an internal error": the
   same run. The `on_checked` hook drops the checked result, so the slicing has nothing to apply
   after the 3MF is written. It expects `EXIT_FAILURE` (not 4), an "Internal error" message, and
   the 3MF written.

## Before

- `before/base-build-errors.txt`: on master 69061cd24c, the tests do not compile, because the
  hooks do not exist.
- `before/cli-sequential-seam-only.txt`: the hooks from the first commit without the fix (the
  sources of d96ad35262, with the tests of the head). Test 2 fails: the run returns 4 after the 3MF
  was written (`4 != 4`, `4 == 1`, no "Internal error"). Test 1 passes, because master does not
  solve twice.

## Mutation: a second solve is caught

- `mutation/double-solve.patch`: the head, with `perform_slicing_exports()` also calling
  `arrange_and_wait()` after it applies the checked result.
- `mutation/cli-sequential.txt`: test 1 fails with `solves == 1` → `2 == 1`. The 3MF and the
  G-code are the same as without the mutation, so only the counter shows the second solve.

## After (head 86fcff185c)

- `after/cli-sequential.txt`: `[sequential]`, 13 test cases, 200 assertions passed.
- `after/commit1-cli-sequential.txt`: the first commit alone (with its own tests) builds and
  passes `[sequential]`, 12 test cases.
- `after/SequentialArrange.txt`: every test executable run with `[SequentialArrange]`:
  `slic3r-shared-tests` (16 test cases) and `fff_print_tests` (12 test cases) passed, and the
  other executables have no such tests (exit 2). `slic3r-shared-wx-tests` exits 4 there only
  because it skips itself without a display. ctest runs it with a virtual display, and it passes.
- `after/ctest.txt`: the full ctest, 22 of 22 passed.

## Review round 1 (head aad4489ec9)

Two commits on top of 86fcff185c:

- d0093bcb7a `CLI: Fail the slicing when a checked sequential arrange is not applied`. The
  CLI no longer ignores the return of `apply_checked_sequential_arrange()`. A false return is a
  refusal unless the checked result has nothing to place, which the interactor reports as false
  too but which changes nothing. The diagnostic now reads "Internal error: Slicing could not
  obtain or apply the checked arrange for sequential printing. Nothing was sliced." The comment
  of `SequentialArrangeFailure` was fixed. New test hook: `on_gate_passed`.
- aad4489ec9 `CLI: Fail the sequential arrange gate on a check without a result`. A check that
  ends with no result and no reported failure (canceled, or its project no longer selected) now
  fails the gate before the writers with "Error: The arrange for sequential printing was not
  checked." and exit 4. New test hook: `on_check_result`.

The `src/slic3r-shared` interactor is unchanged.

### New tests (all: one cube, complete_objects, `--center`, `--export-3mf`, `--export-gcode`)

"CLI reports a failed sequential arrange after the model exports as an internal error" now has
four sections. Each section expects exit 1, never 4; one solve; the "Internal error"; and only the
3MF written.

| Section | What is broken | Master behaviour (`before-master-block`) | Fixed by |
|---|---|---|---|
| The checked results of the project lack its printer | `on_checked` empties the project's record | exit 4 after the 3MF, 1 solve | 86fcff185c |
| The checked results lack the project | `on_gate_passed` drops the project's entry | fallback `arrange_and_wait()`: a 2nd solve after the 3MF, then the G-code, exit 0 | 86fcff185c |
| The checked result of the printer has no solver result | `on_checked` keeps the record, resets `result` | refusal ignored: G-code of the unarranged model, exit 0 | d0093bcb7a |
| The checked result places an instance that does not exist | `on_checked` keeps the record, a placement names no instance | refusal ignored: G-code, exit 0 | d0093bcb7a |

The two lacking cases differ like this. When the printer's result is missing, the project still
has a record, so the slicing takes the checked-apply path and finds nothing to apply for the
printer. When the project's entry is missing, the slicing has no record at all and used to fall
back to solving again.

- "CLI applies a checked sequential arrange with nothing to place as no change": the result has
  no placements. Exit 0, 3MF and G-code. It passes on every variant and guards that the new
  refusal check does not turn this no-op into an error.
- "CLI fails before the model exports when a sequential check gives no result": `on_check_result`
  drops the result of the check, as a canceled check does. Expected: exit 4, nothing written, the
  new error. Before aad4489ec9, the gate passed, and the run wrote the 3MF and then failed with
  exit 1 (or with 4 using master's slicing block).

### Variants

The new tests use the new hooks, so they do not compile on master; see `before/base-build-errors.txt`.
To show the old behaviour, the "before" variants keep the hooks and revert the fixes:

- `before-hooks-only/`: the head with `hooks-only.patch`, which ignores the apply return value
  again and lets a check without a result pass. The two "lack" sections pass already (fixed by
  86fcff185c). The no-result and dangling-instance sections fail with exit 0 and the G-code
  written, and the gate test fails with exit 1 and the 3MF written.
- `before-master-block/`: `before-hooks-only` plus `master-slicing-block.patch`, which restores
  master's code in `perform_slicing_exports()`. All four sections fail: lacking the printer gives
  `4 != 4`, lacking the project gives `solves == 1` → `2 == 1` and exit 0, and the payload cases
  give exit 0. The gate test fails because the 3MF was written.
- `*/new-tests-by-section.txt` runs every section and new test alone (`-c`), so each result is
  labelled. `*/cli-sequential.txt` is the whole `[sequential]` run of the variant.

### After (head aad4489ec9)

- `r1/after/cli-sequential.txt`: `[sequential]`, 15 test cases, 232 assertions passed.
- `r1/after/new-tests-by-section.txt`: every section and new test passes.
- `r1/after/commit-d0093bcb7a-cli-sequential.txt`: the first fix commit alone, with its own tests,
  builds and passes `[sequential]` (14 test cases).
- `r1/after/SequentialArrange.txt`: `slic3r-shared-tests` (16 test cases) and `fff_print_tests`
  (12 test cases) pass. `slic3r-shared-wx-tests` skips itself without a display (exit 4) here,
  and passes under ctest.
- `r1/after/ctest.txt`: the full ctest, 22 of 22 passed.
