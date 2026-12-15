# #926: a timeout for every ctest suite

## Branch and merge

- Branch: epic/24-926-ctest-timeouts.
- Fix commit: d5dd0c9894.
- Master merged: 40fb171eca.
- Merge commit (new head): 796c820910, with parents d5dd0c9894 and 40fb171eca.
- The merge was clean.
- After the merge the tree still has 22 `add_test()` and 22 `slic3r_set_test_timeout()` calls. Master added no new test registration.

## Files

- `run.sh`: the job script. It runs an incremental build (`cmake --build build -j8`) and the TIMEOUT listing, then `ctest -j4`.
- `show-only.json`: output of `ctest --show-only=json-v1` on the merged tree.
- `timeouts.txt`: the TIMEOUT property of each test, read from that JSON.
  - Result: 22 of 22 tests have a TIMEOUT, at the default scale (`SLIC3R_TEST_TIMEOUT_SCALE=1`).
- `ctest.txt`: full `ctest -j4` on the merged tree. 22/22 passed. Total time 1567 s, slowest suite slic3r-app-cli-tests at 1567 s, which is under its 10800 s limit.
- `demo-timeout.log`: proof that a hang is reported. It comes from the earlier run on the fix commit d5dd0c9894, before the merge.
  - In the generated build/src/slic3r-shared/CTestTestfile.cmake, the TIMEOUT of slic3r-shared-tests was set to 5 s.
  - `ctest -R slic3r-shared-tests` then reported "***Timeout 5.01 sec" and failed the test, instead of waiting.
  - The original file was then restored.
