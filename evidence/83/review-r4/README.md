# #83 review round 4: SLA archive close, temporary file cleanup, plugin exit code

Base of this round: `58101a5cec` (PR head after round 3). Fix: `aef18ab4eb`..`6a44c64bb1`.

New tests, run on the previous head ("before", tests only applied) and on the fix ("after"):

| Test | Before | After |
|---|---|---|
| `close_zip_writer reports a failure to close the written file` (glibc stream failing on close) | FAILED: `m_last_error` is 0 (no error) instead of `MZ_ZIP_FILE_CLOSE_FAILED` (21) | passed |
| `Zipper::finalize closes the archive file` (Linux, `/proc/self/fd`) | FAILED: the archive is still open after `finalize()`, so a close error could only be logged by the destructor | passed |
| `Result export finalizer reports a failure to flush the G-code` (extended) | FAILED: the partially written temporary file stays in the temporary folder | passed |

Full ctest on the fix: 15/15 suites passed (Linux, Release). Files: `before-*.txt`, `after-tests.txt`, `after-ctest.txt`.

A deferred I/O error on `fclose()` after a successful flush cannot be produced on a local file system; it is
simulated with a stream that fails on close. The plugin exit code change (127 -> `EXIT_FAILURE`) is covered by
the existing CLI transcript of round 3 (any non-zero exit) and by code review.
