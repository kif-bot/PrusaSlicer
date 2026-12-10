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
