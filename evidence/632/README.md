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
- `after/launcher.txt`: the launcher executable, run on a new data directory, writes `PrusaSlicer.json` before it exits. This holds both after a successful command (`--info cube.stl`, exit code 0) and after a failing one (`--info missing.stl`, non-zero exit code). These cases pass on the base too, where the file is written during static destruction; they guard that these two command line returns still save.

## Full test suite
`after/ctest-summary.txt`: 20/20 test suites pass on the PR head `a014428b22`, built after the rebase on `eecc40906c`.

# Review round 1

**Before:** the previous PR head `a014428b22`, with the new tests. The service test uses that head's name for the call, `shutdown()`.
**After:** the new PR head `7f67aed3c6`, rebased on master `033a2c37e3`. Linux, Release. `scripts/run-round1-tests.sh` runs the tests.

## The settings stay after the save before the exit
"Saving the settings before the exit saves what changed and keeps the settings" checks that:
- the call saves a changed setting;
- the settings are still usable afterwards;
- a further call writes nothing when nothing changed;
- a later change is saved by the next call.

| | before | after |
|---|---|---|
| settings after the call | **released**: the test aborts at their use (`round1/before/appservices.txt`, `ASSERT(m_app_config != nullptr)`, exit code 134) | still usable (`round1/after/appservices.txt`) |

## Launcher
"Launcher saves the settings before it exits" now also checks the failing command's exit code (`EXIT_FAILURE`) and its "No such file: …" message, so a crash after the save does not pass.
- It passes on both heads (`round1/before/launcher.txt`, `round1/after/launcher.txt`). It guards these two command line returns. It is not a reproducer.
- The launcher integration tests are built on Linux only.

## Not run
The saves in `DesktopApp::OnExit()` (normal end of the main loop, confirmed Windows session end) and `DesktopApp::OSXOnWillTerminate()` (macOS) were checked by reading the pinned wxWidgets sources. They were not run.

## Full test suite
`round1/after/ctest-summary.txt`: 20/20 test suites pass on `7f67aed3c6`. `round1/after/destructor.txt`: the destructor test still passes.

# Round 2: rebase onto #646 and removal of the CLI test workaround

**Head:** `98bd05dbc8`, rebased on master `07be293fd8` (with E72's #645 and #646). Linux, Release.
- The two earlier commits are unchanged by the rebase (range-diff `=`).
- The new commit `Tests: Give the CLI tests their settings as the launcher does` removes the #632 workaround from `src/slic3r-app-cli/test/main.cpp`. The settings are no longer created before the services. Nothing is saved, since the test data folder is removed at the end.

## Full test suite, twice
`scripts/run-round2-tests.sh` builds the head and runs `ctest` twice:
- `round2/after/ctest-gl-summary.txt`: with the offscreen OpenGL context required (`SLIC3R_TEST_REQUIRE_OFFSCREEN_GL=1`, EGL surfaceless). 22/22 pass, including `slic3r-app-cli-tests` with its thumbnail tests.
- `round2/after/ctest-noegl-summary.txt`: with no EGL driver (glvnd pointed at an empty vendor directory). No failures out of 22: 21 pass and `slic3r-platform-tests-no-shaders` is skipped, as in E72's runs.

## The workaround on master
`round2/before/cli-tests-on-master.txt` comes from master `07be293fd8` with only the new test `main()` (`round2/before/test-main-change-on-master.diff`), run by `scripts/run-round2-master-cli-tests.sh`. There the services are created first and the old destructor still saves.
- The CLI tests pass there too, and the process exits normally.
- So the removal has no failing reproducer on Linux. The read of destroyed definitions during that save is undefined behavior that is usually harmless.
- On the head, no destructor saves, so the order does not matter.
