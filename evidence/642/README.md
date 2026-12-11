# #642: Detached Connect request threads could use the services after they were destroyed

PR head `df0032c0fa`, based on master `2bfd71ff30`. Linux, Release.

## Root cause in short
`ConnectPrinterService::fetch_printer_list()` and `ConnectFavoriteMaterialService::fetch()` ran their HTTP request on a detached `std::thread` that captured the service. After the synchronous request, the thread did two things:
- it read `m_dispatcher` through the service;
- it called the callbacks of the caller.

A request that outlived its service therefore used the destroyed service. The requests now run as jobs of the job manager through `Network::HttpRequestJobs`:
- The response reaches the owner on the main thread, and only while the owner lives.
- Destroying the owner stops the requests without waiting for them.

## Reproducers
`ConnectPrinterServiceTests.cpp` uses only API that master has. The mocked request blocks until the test releases it, or until it is cancelled through its progress callback.

| Test | before (master plus the new test file) | after (PR head) |
|---|---|---|
| "A printer list request does not call back after the service is destroyed" | **fails**: the request thread calls the caller's callback after the service is gone | passes |
| "Destroying the service stops its printer list request" | **fails**: nothing cancels the request; it runs until the mock gives up after 5 s | passes |
| "A printer list response reaches the caller on the main thread" | **fails**: the callback runs on the request thread | passes |

Runs:
- **Before:** the three tests fail in 5 of 5 runs (`before/connect-printer-service.txt`, `before/connect-printer-service-5-runs.txt`).
- **After:** they pass in 20 of 20 runs (`after/connect-printer-service*.txt`).
- **New `HttpRequestJobs` tests:** they pass in 20 of 20 runs (`after/http-request-jobs*.txt`). They check that a request job delivers a response, reports a failure, reports an exception, and is stopped and dropped when destroyed.

## Desktop exit
`after/desktop-exit.txt` shows one run of the desktop app on the PR head:
- headless, with a new profile;
- the main window is closed with Alt+F4 once the app is ready;
- the app ends by itself with exit code 0.

`after/desktop-exit-app-warnings.txt` holds the warnings and errors of that run, none of them from the teardown.

## Full test suite
`after/ctest-summary.txt`: on the PR head, 22 of 22 test suites pass with `SLIC3R_TEST_REQUIRE_OFFSCREEN_GL=1` and `ctest -j4`.

## Scripts
- `scripts/job.sh` ran the before and after tests, the desktop exit and ctest. Its summaries of the repeated runs were lost to a glob in the script.
- `scripts/job2.sh` repeated the test runs and rebuilt the "before" tree to do so.
- `scripts/fix.patch` turns the "before" tree into the PR head.
- `DEPS_PREFIX` is the install prefix of the dependency bundle.

## Review round 1
See [`round-1`](round-1/README.md): a cancelled request is silent again, the stop bound is stated correctly, the tests are deterministic, and there are new runs, also under load.

## Review round 2
See [`round-2`](round-2/README.md): the stop bound while the host name is resolved is corrected, and a new test runs the cancel through the real `HttpCurl`.
