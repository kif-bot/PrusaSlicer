# #219 (PR #912) and #224 part 4 (PR #901): combined merge-result build

One Release build of a local, unpublished merge of both PRs onto master `53f5702a5a`:

- `cb70a9bb7c`: master `53f5702a5a` merged into the #912 head `ff122f0d80` (clean, no conflicts).
- `86ebbdec05` (tree `10f78e445f`): `cb70a9bb7c` with the #901 head `10f4035ea3` merged in (`--no-ff`, clean;
  #901 changes only `Print.cpp` and `test_print.cpp`).

| Test group | Result |
|---|---|
| #219 `Preset Evaluator keeps a fractional layer time of a filament` | passed, 66 assertions (`219-preset-evaluator.txt`) |
| #219 `Legacy layer times keep integral and fractional values` | passed, 18 assertions (`219-legacy.txt`) |
| #219 `Fdm config pack keeps the layer times of an older and of this version` | passed, 20 assertions (`219-config-json.txt`) |
| #219 `Cooling buffer honors a fractional layer time` | passed, 7 assertions (`219-cooling.txt`) |
| `[Cooling]` | passed, 34 assertions in 4 test cases (`219-cooling-all.txt`) |
| `[preset]` (slic3r-shared-tests) | passed, 5463 assertions in 55 test cases (`preset.txt`) |
| #901 `Validation skips the widths of features not printed` | passed, 17 assertions in 1 test case (`901-validation.txt`) |
| sequential print groups (`test_sequential_arrange`, `_clearance`, `_collision`, `_gantry_zones`, `_print`) | passed, 8614 assertions in 46 test cases (`sequential.txt`) |
| full ctest | **22/22 passed** (`ctest.log`) |
