# #869: HTTP: A request cannot be stopped while it connects

- Base: fork `master` a7338c879c.
- Head: branch `fix/869-http-stop-while-connecting` at 80dd3e37fd, 3 commits on the base:
  - `HTTP: Stop a request in every phase, also while it resolves and connects`
  - `FileDownloader, Marketplace: Pass the job stop token to the request`
  - `Connect: Pass the job stop token to the requests of HttpRequestJobs`
- Linux x86_64, Release build, libcurl 8.21.0 of the deps bundle (threaded resolver).

## Stop latency per phase

`probe/StopLatencyProbe.cpp` is a hidden Catch2 test (`[probe869]`) that is not part of the repository. It runs a real `HttpCurl` request on its own thread, requests a stop in the given phase and measures the time from the stop to the moment the request object is destroyed, which is what a job waits for.

- "The callbacks": the stop reaches the request only through its retry and progress callbacks. That is the only way on the base, and what the jobs did.
- "The stop token": through the new `IHttp::stop_token()`, head only.

The servers are local: a listening socket that never accepts (TLS handshake, waiting for the response), a listening socket with a full accept queue (connecting) and a closed port (retry back-off). The resolver stall comes from the test seam `StalledResolverScope`, which makes `getaddrinfo()` of one host name block, as with an unreachable DNS server.

| Phase | Base, stop via the callbacks | Head, stop via the callbacks | Head, stop via the stop token |
|---|---|---|---|
| Resolving (the resolver stalls for 15 s) | 14.997 s | 9.995 s | **0.095 s** |
| Connecting (full listen queue) | 9.699 s | 9.697 s | **0.000 s** |
| TLS handshake (the server never answers) | 9.700 s | 9.698 s | **0.004 s** |
| Waiting for the response (the server never answers) | 0.697 s | 0.697 s | **0.097 s** |
| Retry back-off (next attempt in 3 s) | 0.996 s | 0.995 s | **0.095 s** |
| Progress callback calls per second while idle | 4.2 | 4.2 | - |

- With the stop token every phase ends within 0.1 s (`IHttp::STOP_CHECK_INTERVAL`).
- A stop through the callbacks behaves as before, with one difference: the stalled resolution. The request ends with the connect timeout (10 s) on both. On the base, the destruction of the request then waits until the system resolver returns (15 s). On the head the abandoned resolver thread is detached (`CURLMOPT_QUICK_EXIT`).
- libcurl calls the progress callback as often as before (4.2 calls per second while the request waits). The multi loop lets libcurl work only when `curl_easy_perform()` would.

Files: `before/probe.txt`, `after/probe.txt`.

## Exit: jobs with a stalled name resolution

Three tests run a real request job through the job manager while its host name resolution stalls for 5 s, then end it as the application does at exit:

1. `A request job is stopped at once by cancel_all_jobs() while its host name resolves` (`HttpRequestJobsTests.cpp`): `cancel_all_jobs()` stops and joins the job. The response is reported as cancelled.
2. `A request job ends at once when its owner is destroyed while the host name resolves` (`HttpRequestJobsTests.cpp`): the `HttpRequestJobs` object is destroyed. The response is not delivered.
3. `A download job is stopped at once while its host name resolves` (`FileDownloaderJobTests.cpp`): `cancel_all_jobs()` with a download job.

| Test | Base (tests and test seam added) | Head |
|---|---|---|
| 1. Request job, `cancel_all_jobs()` | 5.003 s, fails | **0.100 s**, passes |
| 2. Request job, owner destroyed | 5.002 s, fails | **0.101 s**, passes |
| 3. Download job, `cancel_all_jobs()` | 5.014 s, fails | **0.101 s**, passes |

On the base each one waits for the stalled resolver. Files: `before/exit-tests.txt` (filter `[HttpStop]` on the base, where only these three tests exist), `after/stop-tests.txt` (filter `[HttpStop]` on the head).

## Tests on the head

- `after/test-list.txt` lists the tests of `[HttpCurl]`, `[HttpStop]`, `[HttpRequestJobs]` and `[FileDownloader]`.
- `after/stop-tests.txt`: all `[HttpStop]` tests pass. Each measured stop takes 0.1 s at most.
- `after/focused-5-runs.txt`: 5 runs of `[HttpCurl],[HttpStop],[HttpRequestJobs],[FileDownloader]`. All 5 pass.
- `after/ctest.txt`: the full `ctest -j4` with `SLIC3R_TEST_REQUIRE_OFFSCREEN_GL=1`: 22 of 22 suites pass.

The resolver and the connect tests need Linux and are skipped elsewhere: the `getaddrinfo()` seam needs glibc, and only on Linux does a full accept queue leave the connection unanswered.

The `[HttpCurl][HttpStop]` tests use the stop token, which the base does not have. Their base counterpart is the "callbacks" column above: on the base, resolving, connecting and the TLS handshake take 10 s to 15 s instead of under 1 s.

## Reproduce

1. Add `probe/StopLatencyProbe.cpp` to the `slic3r-shared-tests` sources. On the head, compile it with `PROBE_HAS_STOP_TOKEN` defined. On the base, also add `test/Slic3r/Biz/Network/StalledResolver.{hpp,cpp}` from the head and link `${CMAKE_DL_LIBS}`.
2. `slic3r-shared-tests "[probe869]"`
3. `slic3r-shared-tests "[HttpStop]"`
