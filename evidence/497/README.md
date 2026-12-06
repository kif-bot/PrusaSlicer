# #497: Print host jobs and `copy_file()`

Reproducers are unit tests in `slic3r-shared-tests`:
- `src/slic3r-shared/test/Slic3r/Biz/PrintHost/PrintHostJobManagerTests.cpp`
- `src/slic3r-shared/test/Slic3r/Biz/Utils/CopyFileTests.cpp`

`run-tests.sh` runs each test case separately, with a 60 s timeout, on a Linux Release build. The tests ran as a normal user, not as the superuser, so the "folder without permissions" variant did run.

- **before**: fork master `b1f5eddd7b` plus `fc1849f7d6` (the test seam: `PrintHostJobManager::emplace_job()` with a given print host, with no change in behaviour) plus the two test files.
- **after**: PR #554 head `4baeddc7b9` (review round 4, rebased on master `618cc406db`).

| # | Test case | before | after |
|---|-----------|--------|-------|
| 1 | A failed print host job reports the failure and releases the next job to the same host | the next job never runs and the error is not reported; the test then hangs when the job manager joins the waiting thread (killed by the 60 s timeout, exit 124) | passes |
| 2 | Cancelling a job that waits for an earlier job to the same host does not wait for it | `cancel_job()` blocks 3.0 s, until the test watchdog releases the earlier job, and the cancelled job uploads anyway | passes; every update has a payload |
| 3 | Closing the jobs at exit does not wait for a job that waits for an earlier job | joining the waiting job blocks 3.0 s, until the watchdog releases the earlier job, and it uploads anyway | passes, also with the main thread queue closed and the `PrintHostJobManager` destroyed before the remaining job is joined |
| 4 | A copied file has the content of the source and no temporary file is left | passes (control) | passes |
| 5 | A copy that cannot be renamed into place reports why and leaves no temporary file | no error message, temporary file left behind | passes |
| 6 | A target folder that refuses the existence check is reported, not thrown | `copy_file()` throws `boost::filesystem` errors (EACCES, ELOOP) | passes |
| 7 | A copy keeps a file that already had the temporary name (the copy succeeds under another temporary name, or fails) | passes (regression guard) | passes |
| 8 | A failed copy keeps a symbolic link that had the temporary name | passes (regression guard) | passes |

After the fix:
- the full `ctest` run passes (18/18 suites);
- `[PrintHost],[CopyFile]` passed 20 runs in a row.

Paths in the logs are repo-relative, and temporary directories are replaced by `<temp dir>`.
