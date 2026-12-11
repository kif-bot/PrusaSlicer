# #642, review round 1

PR head `cc56e35fdd` (the previous head `df0032c0fa` plus `scripts/r1.patch`), based on master `2bfd71ff30`. Linux, Release, one job with 8 CPUs.

## What changed in round 1
- **A cancelled request is silent again (B1).** `HttpRequestJobs::Response` has a new `cancelled` flag. It is set when the request ended with neither `on_complete` nor `on_error`, which is how the HTTP layer ends a request that a progress or retry callback cancelled. `ConnectPrinterService` ignores such a response: it calls neither `success_fn` nor `fail_fn` and does not touch `m_list_refused`. The favourites service only skips its error log. The previous head reported a cancelled request as the failure "The request was cancelled.", so the welcome dialog, which cancels its request when the user moves on, got a failure. The same code also labelled a failure with an HTTP error status and no error message (a 401 from libcurl) as cancelled. That is fixed too.
- **The stop bound is stated correctly (S1).** libcurl calls neither the progress nor the retry callback while it resolves the host and connects. A request stopped in that phase ends with the connect timeout of 10 s, and the job manager joins it at exit. Documented in `HttpRequestJobs.hpp`.
- **Deterministic tests (S2 and the nits).** The destroyed-service test uses a request that returns only when the test releases it. The fixed 200 ms waits are replaced by waiting until the job manager reports the job finished (`Tests::FinishedJobsCounter`).

## Tests that fail before the fix
"Before" is the previous head plus the new tests (`scripts/tests.patch`). The `Response::cancelled` checks, which do not compile there, are removed.

| Test | before | after |
|---|---|---|
| "A printer list request which the caller cancels does not call back" (B1) | **fails** 5 of 5: `fail_fn` is called (`before/connect-printer-service.txt`, line 158) | passes |
| "A request job reports a failure without an error message as a failure" | **fails** 5 of 5: the error is "The request was cancelled." | passes |
| "A request job reports a request which its progress callback cancels as cancelled" | **fails** 5 of 5: the error is "The request was cancelled." | passes |

The B1 test passes on master too, which was silent on a cancelled request. It guards against this regression.

## Repeated runs after the fix
Each run is a separate process of `slic3r-shared-tests`. "Loaded" means two runs at a time, with eight busy loops on the 8 CPUs of the job.

| Tests | alone | loaded |
|---|---|---|
| `[ConnectPrinterService]` (4 test cases) | 200 of 200 pass | 2 × 200 of 200 pass |
| `[HttpRequestJobs]` (6 test cases) | 200 of 200 pass | 2 × 200 of 200 pass |
| "A printer list request does not call back after the service is destroyed" | (in the tag run) | 2 × 200 of 200 pass |

**S2 under load on the previous head:** its old version of the destroyed-service test passed 2 × 200 of 200 here (`before/old-destroyed-service-loaded-*`). The flaky failure that the review saw did not reproduce on this machine. The new version does not depend on timing: the request cannot return before the test releases it.

## Printer list parse time
`scripts/bench-printer-list.cpp` times what `parse_connect_printer_list()` does: it parses the body and dumps each printer again, using nlohmann::json and `-O2`. Each value is the fastest of 20 runs (`after/printer-list-parse-time.txt`).

| Printers | Body | Time |
|---|---|---|
| 10 | 10 kB | 0.15 ms |
| 100 | 104 kB | 1.3 ms |
| 500 | 525 kB | 7.4 ms |
| 2000 | 2.1 MB | 18.7 ms |

Each printer object is about 1 kB, with 5 slots and 20 extra fields.

## Desktop exit and full test suite
- **Desktop exit** (`after/desktop-exit.txt`): the app ran headless with a new profile and was closed with Alt+F4 once it was ready. It ends by itself with exit code 0. `after/desktop-exit-app-warnings.txt` holds its warnings and errors, none of them from the teardown.
- **Full test suite** (`after/ctest-summary.txt`): 22 of 22 suites pass with `SLIC3R_TEST_REQUIRE_OFFSCREEN_GL=1` and `ctest -j4`.

## Scripts
- **`scripts/job3.sh`** ran everything above, in this order:
  1. configure and build;
  2. the "after" runs;
  3. reverse `r1.patch` and run the old test under load;
  4. apply `tests.patch` and run the "before" tests.
- **`scripts/gui-exit.sh`** does the desktop exit check.
- **`DEPS_PREFIX`** is the install prefix of the dependency bundle.
