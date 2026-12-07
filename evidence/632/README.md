# #632: The settings are saved during static destruction

Before: fork master `3d56913680` plus the new test case of `AppConfigPersistenceTests.cpp` (it uses only API of the base). After: PR head `a014428b22`, which is the tested commit rebased on master `eecc40906c`. Linux, Release.

`scripts/run-new-tests.sh` runs the new tests.

## Root cause in short
`AppServices` is a function-local static that owns the `AppConfig`. On base, `~AppConfig()` saved the settings, so the save at exit ran from `~AppServices()` during static destruction. It serialized enum settings through definition tables that may already be destroyed by then.

## Destructor
`Destroying the settings does not save them, their owner saves them before`:

| | before | after |
|---|---|---|
| a changed `AppConfig` is destroyed without a save | **the destructor writes the file** (`before/destructor.txt`, exit code 42) | the file is unchanged (`after/destructor.txt`) |

## Save before exit
- `after/appservices.txt`: `AppServices::shutdown()` saves a changed setting and releases the settings. A second call does nothing.
- `after/launcher.txt`: the launcher executable, run on a new data directory, writes `PrusaSlicer.json` before it exits. This holds both after a successful command (`--info cube.stl`, exit code 0) and after a failing one (`--info missing.stl`, non-zero exit code). These cases pass on the base too, where the file is written during static destruction; they guard that every exit path still saves.

## Full test suite
`after/ctest-summary.txt`: 20/20 test suites pass on the PR head `a014428b22`, built after the rebase on `eecc40906c`.
