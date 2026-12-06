# Evidence for #463, review round 2

Round 2 of PR #543 is addressed in 4 commits on top of `31f1500e24`. The head is `9ea6259a16`.

1. `60eb7053f9` Domain: Reject a null character in a post-processor entry (S2)
2. `97c2239632` Slicing: End a hook line at a lone carriage return like the converter (S1)
3. `484ff29299` Slicing: Keep the progress end and the wipe tower totals in range (N1, N5)
4. `9ea6259a16` Slicing: Compare overlapping layers in the post-processed conflict check (S3)

No GUI is involved. The evidence is test output and a comparison of the G-code corpus. For the earlier rounds, see [`../README.md`](../README.md) and [`../review-r1/README.md`](../review-r1/README.md).

## Focused tests (head `9ea6259a16`)

- `fff-hook.txt`: `fff_print_tests "[PostProcessHook]"`, 24 test cases and 567 assertions, up from 23 cases and 478 assertions. New in this round:
  - Metadata lines: a lone carriage return in header lines splits them, checked with a binary encode and decode. The control case with the carriage returns put back decodes to the hook's time, and its thumbnail marker makes the conversion fail. A lone carriage return in the body fails the export. A lone carriage return in the generated body is kept.
  - Flavor progress: a hook that removes the layer placeholders still gets `M73 P100`.
  - Wipe tower: a hook that removes all wipe-tower extrusion gets totals of 0.
  - Conflicts: objects with 0.3 mm and 0.25 mm layers. The identity run reports no conflict. Moving a layer at a print_z the other object lacks onto that object reports a conflict.
- `shared-hook.txt`: `slic3r-shared-tests "[PostProcessHook]"`, 4 test cases and 59 assertions.
- `domain-entry.txt`: `slic3r-domain-tests "[PostProcessorEntry],[PostProcessPlan]"`, 7 test cases and 283 assertions, including the null character rows.
- `libpgcode-linecontext.txt`: `libpgcode-tests "[LineContext]"`, 40 test cases and 311 assertions.

## Full ctest

- `ctest-summary.txt`: the head `9ea6259a16`, Release build. All 18 suites pass.
- `ctest-summary-merge.txt`: the merge of the head into the current master `fbc51e5640`. Master changed `src/slic3r-shared/CMakeLists.txt`, which this PR also changes. The merge builds from scratch, and all 18 suites pass.
- `merge-*.txt`: the same focused tests on the merge, with the same counts.

## G-code corpus: unchanged output

`corpus-base-vs-head.txt` comes from `compare-corpus.sh`, with the dumps written by the build of the head `9ea6259a16`. `corpus-head-tests.txt` is the output of the two head tests that wrote them.

The comparison masks the random `config_id` and the 4 config-block lines of the two new keys, as in round 1. All 12 corpus jobs are byte-identical to the base, both without a plan and through an identity hook. The sha256 values are the same as in round 1. Every head file has exactly 4 masked lines, and the base files have none.
