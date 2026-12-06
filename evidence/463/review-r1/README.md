# Evidence for #463, review round 1

Round 1 of PR #543 is addressed in 7 commits on top of `93656ac1c4`. The head is `31f1500e24`.

1. `23863e473d` Domain: Validate the version of a post-processor entry strictly
2. `7bf053a180` libpgcode: Fix the replacement of the last line of a LineView
3. `7a9d11294e` libpgcode: Count the layer changes of an analysed G-code
4. `871b94b111` libpgcode: Assign the ids of processor results atomically
5. `bdad372876` Slicing: Check the post-processed G-code and take its results from it
6. `0ffc5bb181` UI: Show the post-processor entry and the running post-processor
7. `31f1500e24` Slicing: Pass the hardware config to the post-processing plan resolver

No GUI is involved. The evidence is test output and a comparison of the G-code corpus. For the first round, see [`../README.md`](../README.md).

## Focused tests (head `31f1500e24`)

- `fff-hook.txt`: `fff_print_tests "[PostProcessHook]"`. 23 test cases and 478 assertions, up from 14 cases and 282 assertions. The new cases:
  - the progress commands of the Sailfish and MakerWare flavors follow the post-processed layers;
  - the statistics of the generator follow the post-processed G-code (wipe tower, tool changes, extruders);
  - metadata lines of the post-processors do not replace the slicer's, checked with a binary encode and decode;
  - a post-processed G-code that is not text fails the export;
  - conflicts are checked on the post-processed paths;
  - each thumbnail size is rendered once and written in its formats;
  - a plan change replaces the post-processed preview;
  - a post-processor adding a layer change is reported, attributed to its entry;
  - the progress of the post-processing, including a cancel during the analysis.
- `shared-hook.txt`: `slic3r-shared-tests "[PostProcessHook]"`, 4 test cases and 59 assertions. New:
  - the resolver gets the hardware configuration of the plate;
  - an invalid entry inherited from a parent preset fails a plate at the entry, clears its previous result and names the entry in the display strings.
- `domain-entry.txt`: `slic3r-domain-tests "[PostProcessorEntry],[PostProcessPlan]"`, 7 test cases and 168 assertions, including the strict version check.
- `libpgcode-linecontext.txt`: `libpgcode-tests "[LineContext]"`, 40 test cases and 311 assertions. New:
  - the replacement of the last line of a `LineView`;
  - the layer-change count of the processor and of `count_layer_changes()`.

## Full ctest

- `ctest-summary.txt`: the full ctest run at the head. Release build, all 18 suites pass.
- `ctest-summary-bdad372876.txt`: the intermediate commit `bdad372876`, with the first 5 commits only. It builds on its own, and all 18 suites pass.

## Test callback race (test-only fix)

The warning and progress callbacks of the fff hook tests are called from the parallel processing of the objects. Before the fix they were not synchronised, and the "Conflicts" sections crashed in about 1 of 12 runs. With a mutex there were no failures in 30 runs of that test and 6 runs of the whole `[PostProcessHook]` suite.

A ctest of commit 5 from before the mutex was added hung inside `fff_print_tests` with no CPU use, and was stopped. Commit 5 as it now stands (`bdad372876`) differs from it only in the test callbacks, and it passes.

`stress.txt` has these runs:
- 10 runs of the `[PostProcessHook]` suite at the head;
- 8 runs of the whole `fff_print_tests` (189 cases) at the head on one machine;
- 8 runs of the whole `fff_print_tests` at `bdad372876` on another machine.

All 26 runs passed.

## G-code corpus: unchanged output

`corpus-base-vs-head.txt` comes from `compare-corpus.sh`, the same method as in round 1, with the dumps written by the build of the head `31f1500e24`. `corpus-head-tests.txt` is the output of the two head tests that wrote them.

The base and head builds both export the 12 corpus jobs. The head also exports each job through the post-processing chain with an identity hook.

The comparison masks the random `config_id` and the 4 config-block lines of the two new keys. By the lead's ruling on blocker 1, byte-identity covers everything except the embedded config blocks. With those masked, all 12 jobs are byte-identical to the base (same sha256), both without a plan and through the identity hook. Every head file has exactly 4 masked lines; the base files have none.
