# #661: Jobs ran on after the services and objects they use were destroyed

PR head `742f22cfa6`, based on master `2bfd71ff30`. Linux, Release.

## Root cause in short
The job manager is a member of the static `PlatformServices`, declared before the app config provider and the app instance message handler. `~PlatformServices()` therefore destroyed both of them before it joined the jobs. A Printables download batch reads the download folder through the app config provider on its thread before each file.

The desktop and CLI teardowns only closed the main thread dispatcher. The jobs kept running while the project interactor and the workbench were destroyed, and then during static destruction.

## Reproducers
All are deterministic: each job waits for its stop request, so the order does not depend on timing.

| Test | before | after |
|---|---|---|
| "Destroying the platform services joins the jobs before the services they use" (`slic3r-platform-tests`): a job checks, once it is stopped, whether the app config provider and the message handler still exist | **fails 5 of 5 runs**: both were destroyed first (`before/platform-services.txt`, exit code 42) | passes 5 of 5 (`after/platform-tests.txt`) |
| "The CLI runtime stops and joins its jobs when it is destroyed" (`slic3r-app-cli-tests`): a job must have ended when the runtime is gone | **fails 5 of 5 runs**: the job still runs (`before/cli-runtime.txt`) | passes 5 of 5 (`after/cli-runtime.txt`) |
| "JobManager cancels all jobs and waits for them" (new function) | does not exist | passes 5 of 5 (in `after/platform-tests.txt`) |

**Before** for each reproducer:
- **Platform services test:** master `c0e6e2a9d4` with only the new test file added. That is the base before the rebase; the files of the fix did not change in the rebase.
- **CLI runtime test:** the PR head with the change of `CLIRuntime.cpp` reversed (`scripts/cli-fix.patch`). That file is then as on master.

## Desktop exit
`after/desktop-exit.txt` shows one run of the desktop app on the PR head:
- headless (Xvfb and openbox), with the in-app test server and a new profile;
- the main window is closed with Alt+F4 once the app is ready;
- the app ends by itself with exit code 0.

`after/desktop-exit-app-warnings.txt` holds the warnings and errors of that run, none of them from the teardown. The X server messages in `desktop-exit.txt` come from the headless setup and its end.

## Full test suite
`after/ctest-summary.txt`: on the PR head, 22 of 22 test suites pass with `SLIC3R_TEST_REQUIRE_OFFSCREEN_GL=1` and `ctest -j4`.

## Scripts
- `scripts/job.sh` ran the "before" platform services test, then built the head. Its "after" part was rerun by `scripts/job2.sh` after the CLI change was added and the branch rebased.
- `scripts/job2.sh` ran the CLI before/after, the tests on the head, the desktop exit and ctest.
- `scripts/gui-exit.sh` runs the desktop exit check.
- `DEPS_PREFIX` is the install prefix of the dependency bundle.

## Review round 1
See [`round-1`](round-1/README.md): `cancel_all_jobs()` destroys the jobs outside the map, a stopped download does not start its transfer, the final save comes before the join, and the CLI test pins the order.
