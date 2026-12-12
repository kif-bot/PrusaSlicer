# #219: fractional slowdown_below_layer_time and fan_below_layer_time

Fix commit: `1c8e7401bc` (branch `epic/24-219-layer-time-float`, base master `bed1d7bd2c`).

## How the runs were made
One Release build tree, built twice (see `run.sh`):

- **before**: the five fixed source files at master `bed1d7bd2c` (`ConfigDefsFDM.cpp`,
  `CoolingBufferConfig.hpp/.cpp`, the 2.x `Legacy/PrintConfig.hpp/.cpp`). The test sources come
  from the head. The new tests are written so they run against either option type: a value is
  set and read as an integer when the option holds one, which is what master does with a
  profile value.
- **after**: the head `1c8e7401bc`.

`run.sh` expects `evidence/219/master-src/` and `evidence/219/head-src/` copies of the five files
(`git show <commit>:<path>`); they are not stored here.

## Results

| Test | before (master) | after (head) |
|---|---|---|
| `Preset Evaluator keeps a fractional layer time of a filament` (slic3r-shared-tests) | **failed**: 0.8 read as `0`, 2.5 as `2`; integral values pass | passed (44 assertions) |
| `Cooling buffer honors a fractional layer time` (fff_print_tests) | **failed**: a 0.2 s layer is not slowed down (`0.2 > 0.75` false); no fan below a fan time of 0.5 s | passed: layer stretched to about 0.8 s, fan interpolated to about 68 % |
| `Legacy layer times keep integral and fractional values` (slic3r-shared-tests) | **aborts**: the 2.x option was integer, `0.8` does not load | passed: `5,0.8,12,1.5,60` imports per filament and is written back unchanged |
| `FDM INI roundtrip` (integral 2.x values) | passed | passed |
| full ctest on the head | | **22/22 passed** (`after/ctest.log`) |

Files: `before/*.txt`, `after/*.txt`, `after/ctest.log`.

## Format notes
- 2.x INI format (G-code `; prusaslicer_config` block): integral values are written as before
  (`slowdown_below_layer_time = 12`), fractional values as `0.8`.
- JSON (G-code `; prusaslicer_json_config` block, project JSON): a double is written as `5.0`
  where the integer was `5`. An older 3.0 build expects a JSON integer for these options and keeps
  its default when it reads such a file.
