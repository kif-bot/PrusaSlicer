# #642, review round 2

PR head `899f342b34` (round 1 `cc56e35fdd` plus `scripts/r2.patch`, one new commit), based on master `2bfd71ff30`. Linux, Release, one job with 8 CPUs. Only `slic3r-shared-tests` was built: the round changes a comment and adds a test.

## What changed in round 2
- **The stop bound while the host name is resolved (S1').** The comment of `HttpRequestJobs`, the commit message and the PR body said that the connect timeout of 10 s also bounds the name resolution. It does not. libcurl calls no callback while the system resolves the host name, and the connect timeout does not interrupt the resolver. The review measured a resolver stalled for 15 s: the stopped request ended after 15.0 s. The texts now say that a stop then waits as long as the resolution. A shorter connect timeout, option (b), would not change that; (c), #869, would.
- **A test against the real `HttpCurl`.** "A request job reports a real request which its progress callback cancels as cancelled" runs a request job through libcurl against a local socket that listens and never answers. Its progress callback cancels. The `cancelled` flag relies on `HttpCurl` calling neither `on_complete` nor `on_error` for a cancel, and the mock tests cannot check that.

## The new test fails before its contract is broken
`scripts/curl-cancel-error-mutation.patch` makes `HttpCurl` report a cancel through `on_error` as well. With it, the new test **fails 5 of 5**: `cancelled` is false and the error is set (`before/curl-cancel.txt`). The test passes on the head.

## Repeated runs on the head
`[HttpRequestJobs],[ConnectPrinterService]`, 11 test cases with the new one. Each run is a separate process. "Loaded" means two runs at a time, with eight busy loops on the 8 CPUs of the job.
- **Alone:** 100 of 100 runs pass (`after/focused*.txt`).
- **Loaded:** 2 × 100 of 100 runs pass (`after/focused-loaded-*`).

No full ctest and no desktop exit run in this round: the code change is a comment and a test.

## Scripts
- **`scripts/job.sh`:** the build of the test target, the runs, and the mutation.
- **`DEPS_PREFIX`:** the install prefix of the dependency bundle.
