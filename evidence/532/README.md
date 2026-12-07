# #532: Printer files saved atomically (PR #637)

Linux, Release. The storage has no user interface of its own, so the reproducers are unit tests. A save which fails part way is produced with a file size limit (`RLIMIT_FSIZE`, the write fails with `EFBIG` after the bytes up to the limit, as on a full disk or an interrupted write).

## Round 2 (review round 2), tested revisions

- Previous head `d2907f5523` with the round 2 test files; its code unchanged. The `AtomicFileTests` case "A secret file in a folder which allows no new files is written in place" is left out there: it needs the new `ContentSecrecy` argument and does not build.
- Head `e6eb4f122f` on the tested base `cf68f5fb14`, the commit pushed to the PR.

Runner: `round2/newtests532r2.sh` (each test case on its own, `--reporter compact`).

| test | `d2907f5523` | `e6eb4f122f` |
|---|---|---|
| A printer in a folder which allows no new files is saved in place (Linux, folder mode `0500`, a singly linked writable printer file) | fails: the save fails with `EACCES` before anything is written, a reload has the previous host | passes: written in place, one name, a reload has the new host |
| The temporary file of a write is told apart from other files (adds a 41-byte start, a 32-byte start, the temporary file of a 65-byte name) | fails: the 41-byte start is taken for a temporary file | passes |
| A project in a folder which allows no new files is not written in place (`store_3mf()`) | passes | passes: the project save does not use the printer's opt-in |
| A secret file in a folder which allows no new files is written in place (`ContentSecrecy::Secret` against `Ordinary`) | not built | passes |

On `e6eb4f122f`: `slic3r-shared-tests "[PhysicalPrinterStorage],[AtomicFile],[3mf]"` passes (403 assertions in 37 test cases, none skipped), and the full `ctest` passes (20/20 suites).

Outputs: `round2/new-tests-previous-head.txt`, `round2/new-tests-head.txt`, `round2/focused-head.txt`, `round2/ctest-head.txt`.

## Round 1 (review round 1), tested revisions

- Previous head `9f257ed58e` with the round 1 test files (`AtomicFileTests.cpp`, `PhysicalPrinterStorageTests.cpp`); its code unchanged.
- Head `d2907f5523` on the tested base `cf68f5fb14`, the head pushed in round 1.

| test | `9f257ed58e` | `d2907f5523` |
|---|---|---|
| A file with more names is written in place and keeps them, section "in a folder which allows no new files" (a writable hard-linked file in a searchable, non-writable folder) | fails: `EACCES` (13), both names keep the old content | passes: both names have the new content |
| The temporary file of a write is told apart from other files (`office.partial`, `office.1234.partial`, `office.1234-.partial`, `office.-0.partial`, `office1234-0.partial` are not temporary) | fails: all five taken for temporary files | passes |
| A printer file whose name merely ends like a temporary file is loaded (`office.partial`) | fails: the printer is not loaded | passes |

On `d2907f5523`: `slic3r-shared-tests "[PhysicalPrinterStorage],[AtomicFile]"` passes (169 assertions in 19 test cases, none skipped; the ACL sections ran in a temporary data folder), and the full `ctest` passes (20/20 suites).

Outputs: `round1/new-tests-previous-head.txt`, `round1/new-tests-head.txt`, `round1/focused-head.txt`, `round1/ctest-head.txt`.

## Round 0, tested revisions

- Before: fork master `f4235160ee` plus the new `PhysicalPrinterStorageTests.cpp` (it does not change the application).
- After: the pre-rebase patch on `f4235160ee` (the PR's first two commits before they were rebased onto `cf68f5fb14` as `dae8ac24ea` and `9f257ed58e`). That rebase changed only `SLAObjectRequestTests.cpp`. The full-suite run below is of that build, not of a later head; later heads are covered by rounds 1 and 2.

Command (both builds): `slic3r-shared-tests "[PhysicalPrinterStorage]" --reporter compact`

| test | before | after |
|---|---|---|
| A printer whose save fails keeps its previous file | fails: the file holds the cut new content, and a reload **no longer has the printer** (the file cannot be loaded; with no other copy of its uuid it stays on disk and disappears from the list, it is not moved to `rejected/`) | passes: previous file kept, no temporary file left, reload has the previous host |
| A temporary file left by an interrupted save is not loaded | fails: it is reported as a printer file which could not be loaded | passes |
| A saved printer file keeps its permissions (`0600`) | passes (in place) | passes |
| A saved printer file keeps its access control list: the file's ACL stays; a file without ACL in a folder with a default ACL (user `nobody` may read new files) gets none and stays `0600` | passes (in place) | passes, both sections ran (`after/acl-checks.txt`) |
| two existing consolidation tests | pass | pass |

Outputs: `before/tests.txt` (2 of 6 test cases fail), `after/tests.txt` (all pass), `after/acl-checks.txt` (the ACL and mode assertions, with successful assertions shown; binary ACL values shown with `.` for NUL and `?` for other bytes). Full `ctest` on that build: 20/20 suites pass.

## Not covered by a test

macOS (with `ContentSecrecy::Secret` only, a folder whose ACL gives new files access is written in place) and Windows (encryption of the temporary file compared with the target's) are verified by reading only. A file written in place can still be left partly written by a failed save: #566. A failed save is only logged and the edit looks saved: #639.
