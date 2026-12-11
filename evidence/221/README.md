# #221: a user preset loses inherited values when the variants of its base have no id

Upstream `prusa3d/PrusaSlicer#15881`. Fix: commit bd348e880a on branch
`epic/24-221-variant-without-id` (base: master 204ad33829).

## Reproducer

Catch2 test case "unconditional_inherits of a preset whose variants have no id" in
`src/slic3r-shared/test/Slic3r/Biz/Preset/PresetCollectionEvaluatorTests.cpp`. A system filament
`Generic ABS` keeps its values in conditional variants, and a user filament `My ABS` saved from
it changes only `bed_temperature` and inherits the rest through `unconditional_inherits`.
The test indexes the preset nodes as `PresetEvaluator` does (id, or name when a node has no id;
the first node wins). Sections:

1. a variant named like its parent (the upstream report's example);
2. two such variants, selected by nozzle diameter 0.4 and 0.6;
3. a variant with neither an id nor a name;
4. control: a variant with an id of its own.

Each expects `My ABS` to have `filament_type: ABS`, the matching `temperature` and its own
`bed_temperature: 120`.

## Runs

The same test file was built against the base sources of `PresetEvaluator.hpp/.cpp` and
`PresetCollectionEvaluator.cpp` (master 204ad33829) and against the fix, in one Release build.

- `before/test.log`: base. Sections 1-3 fail (`filament_type` missing: the parent node was
  inherited without its variants); the control (4) passes. 3 of 12 assertions fail, exit 42.
- `after/test.log`: fix. All 30 assertions pass.
- `after/test-preset-tag.log`: all `[preset]` tests pass (48 test cases).
- `after/test-preset-collection-evaluator.log`: the existing "Preset Collection Evaluator" test
  case passes, including "simple unconditional inherits" and "mixing unconditional inherits with
  inherits" (a node whose variants have ids of their own is still inherited alone).
- `after/ctest-summary.log`: full ctest, 22/22 suites passed.

Logs: absolute paths made repo-relative, the build directory named `build`.
