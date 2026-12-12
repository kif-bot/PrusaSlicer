# #219 review round 1

Head `ff122f0d80` (r0 `1c8e7401bc` plus one test-only commit), base master `bed1d7bd2c`.

The r1 commit adds tests only, so they run against the same production code as r0; they are
coverage tests for the compatibility claims of the review, not reproducers (no red run).

| Test | head |
|---|---|
| `Fdm config pack keeps the layer times of an older and of this version`: a configuration JSON with the integers `5` / `60` (as older 3.0 builds write projects) loads unchanged without an issue; `5.0` and `0.8` are written and read back equal | passed (`config-json.txt`) |
| `Preset Evaluator keeps a fractional layer time of a filament`, now with a quoted `'0.8'` / `'2.5'` row | passed (`preset-evaluator.txt`) |
| full ctest | **22/22 passed** (`ctest.log`) |

PrusaSlicer 2.9.7 (tag `version_2.9.7`, `src/libslic3r/Config.hpp`, `ConfigOptionIntsTempl::deserialize`)
reads each item of an integer list with `std::istringstream >> int`, which stops at the decimal
point without an error: a fractional `slowdown_below_layer_time = 0.8` written by 3.0 in the 2.x
format loads as `0` in 2.9.7 (code reading, not run).
