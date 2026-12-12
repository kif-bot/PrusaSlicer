# #221 review round 1: inherit only a keyless variant through its parent

Fix: commit 5d89b39183 on branch `epic/24-221-variant-without-id`, on top of round 0 (bd348e880a,
evidence in `evidence/221/`).

Round 0 inherited the first result of evaluating the referenced node with its variants. That could
be a sibling variant with an id of its own. Round 1 keeps only the results that keep the node's
id (its keyless variants) and inherits the node alone when none matches.

## Reproducer

The test case "unconditional_inherits of a preset whose variants have no id" in
`src/slic3r-shared/test/Slic3r/Biz/Preset/PresetCollectionEvaluatorTests.cpp` gets three new
sections (the round 0 sections are unchanged; the test now indexes the nodes with
`preset_node_key()`):

1. no variant matches (nozzle 0.8): the root node alone is inherited;
2. a keyed variant (nozzle 0.6) and a keyless unconditional variant: the keyless one under 0.4,
   the root node alone under 0.6;
3. two matching keyless variants: the first one is inherited.

## Runs

The same test file was built against the round 0 sources of `PresetEvaluator.hpp/.cpp` and
`PresetCollectionEvaluator.cpp` and against round 1, in one Release build.

- `before/test.log`: round 0. Section 2 fails under nozzle 0.6: `temperature` is inherited from
  the keyed sibling (270). 1 of 52 assertions fails.
- `after/test.log`: round 1. All 52 assertions pass.
- `after/test-preset-tag.log`: all `[preset]` tests pass (48 test cases).
- `after/test-preset-collection-evaluator.log`: the existing "Preset Collection Evaluator" test
  case passes.
- `after/ctest-summary.log`: full ctest, 22/22 suites passed.

Logs: absolute paths made repo-relative, the build directory named `build`.
