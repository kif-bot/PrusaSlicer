# #661, review round 1

PR head `9960678fcf` (round 0 `742f22cfa6` plus `scripts/r1.patch`, one new commit), based on master `2bfd71ff30`. Linux, Release, one job with 8 CPUs.

## What changed in round 1
- **`cancel_all_jobs()` destroys the jobs outside the map (should-fix 1).** It moves the jobs out of `m_jobs` first, asks every job to stop, then destroys them. What a job owns may call back into the manager when it is destroyed (`cancel_job()`, `create_job()`); the call now finds a consistent, empty map. The manager runs on the main thread only and has no lock, so the move needs none.
- **A stopped download does not start its transfer (should-fix 2).** The retry callback of the download job now cancels on a stop. The review expected a retry back-off of up to 256 s, but the download calls `perform_sync()` with its default `HttpRetryOpt::no_retry()` (`initial_delay` 0), so `HttpCurl` never retries it. It asks the retry callback once, before it starts the transfer. A stop from then on was only seen by the progress callback, which libcurl does not call while it connects (up to the connect timeout, 10 s). With the change, a job stopped before its transfer starts does not start one.
- **`~DesktopApp()` saves before the join (nit 3).** The final `save_before_exit()` and `flush_logs()` run after `Biz::Platform::close()`, as before, but before `cancel_all_jobs()`. The logs are flushed again after the join. The save does not depend on the jobs, and their results are rejected after the close, so the jobs change no settings on the main thread.
- **The manager stays open (nit 4).** Its comment says so: jobs created after the call are not covered.
- **The CLI order is pinned (nit 5).** In the CLI runtime test, a job records whether the project interactor still exists when it is stopped. It sees that through an undo provider that the interactor owns. The workbench outlives the interactor.

## Tests that fail before their fix
Each "before" tree is the round 1 head with that one change undone, so the other new tests stay.

| Test | before | after |
|---|---|---|
| "JobManager cancels all jobs whose destruction calls back into it" (`scripts/job-manager-fix.patch` reversed) | **aborts** 5 of 5: `free(): double free detected` (`before/reentrant.txt`) | passes |
| "A stopped download does not start its transfer" (`scripts/downloader-fix.patch` reversed) | **fails** 5 of 5: no exception, the transfer ran, the file is in the folder (`before/download.txt`) | passes |
| "The CLI runtime stops and joins its jobs when it is destroyed", with the runtime cancelling the jobs after it destroys the project interactor (`scripts/cli-order-mutation.patch`) | **fails** 5 of 5: `CHECK(interactor_alive_at_stop)` (`before/cli-runtime-order-mutation.txt`) | passes |

The first version of the download test aborted on the unfixed code after its three checks had failed: when the test closed the dispatcher, a queued progress update hit the `Started` assertion of its progress tracker (`before/download-first-version.txt`). The test now marks the tracker as started, as the job manager does, and `scripts/job2.sh` ran it again both ways.

## Repeated runs after the fix
Each run is a separate process. "Loaded" means two runs at a time, with eight busy loops on the 8 CPUs of the job.

| Tests | alone | loaded |
|---|---|---|
| `[JobManager],[PlatformServices]` (14 test cases) | 100 of 100 pass | 2 × 100 of 100 pass |
| "A stopped download does not start its transfer" | 100 of 100 pass | 2 × 100 of 100 pass |
| "The CLI runtime stops and joins its jobs when it is destroyed" | 100 of 100 pass | 2 × 100 of 100 pass |

## Desktop exit and full test suite
- **Desktop exit** (`after/desktop-exit.txt`): the app ran headless with a new profile and was closed with Alt+F4 once it was ready. It ends by itself with exit code 0. `after/desktop-exit-app-warnings.txt` holds its warnings and errors, none of them from the teardown.
- **Full test suite** (`after/ctest-summary.txt`): 22 of 22 suites pass with `SLIC3R_TEST_REQUIRE_OFFSCREEN_GL=1` and `ctest -j4`.
- **After the download test was changed:** `slic3r-shared-tests`, the suite that holds it, was rebuilt and ran again. It passed (`after/ctest-shared-tests-2.txt`). A first rerun without the rebuild used the binary of the "before" step of `scripts/job2.sh` and failed only the download test, as expected without its fix. It is not counted.

## Scripts
- **`scripts/job.sh`:** the build, the "after" runs, the desktop exit, ctest, and the three "before" runs.
- **`scripts/job2.sh`:** the download test again, both ways. The suite rerun after it was `cmake --build build -j8 --target slic3r-shared-tests` and then `ctest --test-dir build -j4 -R "^slic3r-shared-tests$"`.
- **`scripts/gui-exit.sh`:** the desktop exit check.
- **`DEPS_PREFIX`:** the install prefix of the dependency bundle.
