# Evidence for #463 (E06.3: G-code post-processing hook in the slicing pipeline)

No GUI is involved. The evidence is test output and a comparison of the G-code corpus.

The head is `93656ac1c4`, on base `645ff12fe1`. Its commits:

- `06221196e1` Domain: Add the G-code post-processor entries and plans
- `7d6b8962d8` libpgcode: Attach line contexts to a re-analysed G-code
- `93656ac1c4` Slicing: Run the G-code post-processing hook in the G-code export

## Before (base `645ff12fe1`)

`before/compile-errors.txt`: the test files of this PR copied onto the base, with each test target
built on its own. All four targets fail to compile because the API under test does not exist on the
base. The missing pieces are `PostProcessPlan.hpp`, `attach_contexts`, `PostProcessHook.hpp` and
`IPostProcessPlanResolver.hpp`.

## After (head `93656ac1c4`)

- `after/fff-post-process-hook.txt`: `fff_print_tests "[PostProcessHook]"`, 14 test cases and 282
  assertions, with per-section durations. The cases are:
  - an export without post-processors runs no hook;
  - an identity hook leaves the G-code byte-identical;
  - the hook gets only the body, and the prologue, epilogue and header lines are placed around it;
  - the result is analysed again (moves, statistics, M73 lines);
  - the plan order is kept;
  - a plan that cannot run fails the export: a plan error, no hook, or plan warnings;
  - a failing post-processor fails the export: a slicing exception, any other exception, an empty G-code, or a G-code without extrusions;
  - a cancel while the hook runs, or one thrown by the hook, stops the post-processing;
  - a changed layer count is reported;
  - a plan change invalidates only `psGCodeExport`, and other bundle files alone change nothing;
  - thumbnails are rendered once for the configured sizes plus the post-processor sizes;
  - only the configured thumbnails go into the G-code;
  - the identity hook keeps the line contexts on the whole corpus.
- `after/domain.txt`: `slic3r-domain-tests "[PostProcessorEntry],[PostProcessPlan]"`, 7 test cases and
  125 assertions. They cover entry parsing, JSON round trips, rejecting invalid entries, the order of
  the print list and then the printer list, the option lists, plan comparison, and thumbnail sizes.
- `after/libpgcode.txt`: `attach_contexts` on a re-assembled G-code, a source without contexts, and
  mismatched line or kind counts.
- `after/shared.txt`: the slicing interactor and the legacy config tests:
  - the config entries are resolved into a plan and run;
  - a changed entry slices the G-code again;
  - removing all entries removes the "before" result;
  - without a resolver nothing runs;
  - the new keys survive the legacy INI and 3MF round trips.
- `after/ctest-summary.txt`: the full ctest run at the head. All 18 suites pass.
- `after/ctest-summary-7d6b8962d8.txt`: the intermediate commit, with the first two commits only,
  builds and passes all 18 suites.
- `after/ctest-summary-merge-023fabe59f.txt`: the merge of the head into master `023fabe59f`. Master
  changed `src/slic3r-shared/CMakeLists.txt`, which this PR also changes. The merge builds and
  passes all 18 suites.

### G-code corpus: unchanged output

`after/corpus-base-vs-head.txt` comes from `after/compare-corpus.sh`. Both builds export the 12
corpus jobs of `fff_print_tests "Line context markers do not change the exported G-code"`. The head
also exports each job through the post-processing chain, with a hook that returns the body unchanged
(`An identity post-processor keeps the G-code and its line contexts`).

After masking the random `config_id` and the 4 config-block lines of the two new keys:

- every job is byte-identical between the base and the head, without a plan;
- every job is byte-identical between the base and the head, through the identity hook.

Each head file has exactly those 4 new key lines (2 in the JSON config block, 2 in the INI block).

## Review round 1

See [`review-r1/README.md`](review-r1/README.md) for the fixes of round 1 and the head `31f1500e24`.

Round 2: see [`review-r2/README.md`](review-r2/README.md), head `9ea6259a16`.
