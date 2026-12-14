# #243: STEP object name cut at the first '.', and an abort on a name starting with '.'

- **Base:** master `edacd1929c`. To get the base results, `STEP.cpp` was put back to the master version and
  the new test was kept.
- **Head:** branch `e27/243-step-name`, commit `b35fe6e3ec`, on the same master.
- Release build, one build tree `build/`, updated incrementally from base to head. `run243.sh <base|head>` builds
  the tests and the launcher, runs the tests and does the CLI check. ANSI colours, local paths and the DBus
  warnings of the headless run are stripped from the logs.
- No reporter file is used. The test copies the repository's `test/data/test_step/test.step` under new names.

## Unit test (`STEPTests.cpp`, "A STEP object is named after the file name without its suffix")

| File name | Base | Head |
|---|---|---|
| `box 10.0 mm.step` | `box 10` (FAILED) | `box 10.0 mm` |
| `part.v2.stp` | `part` (FAILED) | `part.v2` |
| `.hidden.step` | **SIGABRT**, test binary aborted | `.hidden` |
| `.step` | not reached | not empty (`.step`) |

The abort on base, as it happens (`base/test_new.log`, exit 134 = signal 6, SIGABRT):

```
Assertion failed at STEP.cpp:108: tl::expected<Slic3r::Domain::Model, std::string> Slic3r::Biz::load_step(const std::string&, std::optional<std::pair<double, double>>):
    ASSERT(! occt_object.object_name.empty());
...
STEPTests.cpp:107: FAILED:
due to a fatal error condition:
  SIGABRT - Abort (abnormal termination) signal

test cases: 1 | 1 failed
assertions: 7 | 4 passed | 3 failed
```

- Base: `base/test_new.log`, `base/test_step_tag.log` (all `[step]` tests: the run aborts too).
- Head: `head/test_new.log` (12 assertions passed), `head/test_step_tag.log` (2 test cases, 21 assertions passed).

## CLI load check (`base/cli_info.log`, `head/cli_info.log`)

`slic3r-app-launcher --info <file>` on copies of `test.step`. `--info` prints the input file name as its header,
not the object name, so this check shows the crash path, not the name.

| File name | Base | Head |
|---|---|---|
| `box 10.0 mm.step` | exit 0 | exit 0 |
| `part.v2.stp` | exit 0 | exit 0 |
| `.hidden.step` | **exit 134**, `ASSERT(! occt_object.object_name.empty())` in `load_step`, called by `FileLoadingLogic::read_data_from_file` ← `read_model_from_file` ← `CLI::load_geometry_project` | exit 0, info printed |

The same `load_step` call is used for STEP files opened or imported in the application, so on base a release
build aborts as soon as such a file is loaded.

## Full test run on head

`head/ctest.log`: `ctest -j4` over the whole build, 22/22 passed.
