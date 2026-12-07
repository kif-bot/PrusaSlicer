# #532: Printer files saved atomically (PR #637)

Before: fork master `f4235160ee` plus the new `PhysicalPrinterStorageTests.cpp` (it does not change the application). After: PR head `9f257ed58e` (tested on the same commits before a rebase onto `cf68f5fb14`, which only adds an unrelated test file). Linux, Release.

The storage has no user interface of its own, so the reproducers are unit tests. A save which fails part way is produced with a file size limit (`RLIMIT_FSIZE`, the write fails with `EFBIG` after the bytes up to the limit, as on a full disk or an interrupted write).

Command (both builds): `slic3r-shared-tests "[PhysicalPrinterStorage]" --reporter compact`

| test | before | after |
|---|---|---|
| A printer whose save fails keeps its previous file | fails: the file holds the cut new content, and a reload **no longer has the printer** | passes: previous file kept, no temporary file left, reload has the previous host |
| A temporary file left by an interrupted save is not loaded | fails: it is reported as a printer file which could not be loaded | passes |
| A saved printer file keeps its permissions (`0600`) | passes (in place) | passes |
| A saved printer file keeps its access control list: the file's ACL stays; a file without ACL in a folder with a default ACL (user `nobody` may read new files) gets none and stays `0600` | passes (in place) | passes, both sections ran (`after/acl-checks.txt`) |
| two existing consolidation tests | pass | pass |

Outputs: `before/tests.txt` (2 of 6 test cases fail), `after/tests.txt` (all pass), `after/acl-checks.txt` (the ACL and mode assertions of the head run, with successful assertions shown; binary ACL values shown with `.` for NUL and `?` for other bytes).

Full `ctest` on the PR head: 20/20 suites pass. Windows behaviour is verified by reading only (see the PR).
