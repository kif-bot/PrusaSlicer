# #509: User state files written atomically (PR #636)

Linux, Release. The writers are library code without a user interface of their own, so the reproducers are unit tests. A write which fails part way is produced with a file size limit (`RLIMIT_FSIZE`, the write fails with `EFBIG` after the bytes up to the limit, as on a full disk), see `Tests::ScopedFileSizeLimit`. A rename which fails is produced with `Tests::ScopedRenameFailure` (Linux only: the test program's `rename()` fails for targets with a given suffix). Binary file contents in the output are shown with `.` for NUL bytes and `?` for other non-printable bytes; absolute paths are removed.

## Round 1 (review round 1), tested revisions

- Base: `cf68f5fb14` (current master) with the round 1 test files and the test helper.
- Previous head: `e8f9bb3f14` with the same test files; its code unchanged.
- Head: `4222aa9f97` on `cf68f5fb14`, the commit pushed to the PR.

Runner: `round1/newtests509.sh` (each test case run on its own, `--reporter compact`).

| test | base `cf68f5fb14` | previous head `e8f9bb3f14` | head `4222aa9f97` |
|---|---|---|---|
| A named pipe is written through and stays a pipe (both functions) | fails: the pipe is replaced by a regular file, the reader gets nothing | fails: the same | passes |
| A folder is not replaced | passes | passes | passes |
| Writing a file whose written data cannot replace it is no write error (the rename fails, `EACCES`) | fails: no exception (written in place, no rename) | fails: `WriteError` ("A serialization error: ... Permission denied") | passes |
| A preset which cannot be saved stays as it was, section "... the file written aside cannot be published" | fails: nothing to inject (the base writes the file aside in place, no rename into it), the save succeeds and the switch goes on | fails: the switch goes on after the `WriteError`, the other print preset is selected and the changes are **dropped** (layer height 0.25 for 0.13) | passes |
| write_string and write_file (paths moved into a test folder) | passes | passes | passes |
| PresetUpdater keeps the stored sources when they cannot be written (limit: the size of the stored sources) | fails at the selection write: the rewrite when the database opens fits, the deselection (one byte longer) is cut and no error is reported | passes | passes |
| A copy onto an empty folder fails and keeps the folder | fails: the copy succeeds and the folder is gone | passes | passes |
| Text styles which cannot be stored keep the stored file (moved, unchanged) | fails | passes | passes |

On `4222aa9f97`: `slic3r-shared-tests "[CopyFile],[AtomicFile],[yaml],[preset_updater],[Emboss]"` passes (5067 assertions in 165 test cases); full `ctest`: 20/20 suites pass.

Outputs: `round1/new-tests-base.txt`, `round1/new-tests-previous-head.txt`, `round1/new-tests-head.txt`, `round1/focused-head.txt`, `round1/ctest-head.txt`.

## Round 0, tested revisions

- Before: fork master `f4235160ee` plus the new test files (they do not change the application).
- After: `e8f9bb3f14` built on `f4235160ee`, before the rebase onto `cf68f5fb14`. That rebase changed only `SLAObjectRequestTests.cpp`. The full-suite run below is of that build, not of a later head; the current head is covered by round 1.

Command (both builds):

```
slic3r-shared-tests "A rename which fails keeps the target,A renamed file replaces the target,Writing a file fails if the data cannot be written,PresetUpdater keeps the stored sources when they cannot be written,Text styles which cannot be stored keep the stored file,PresetBundle caching reports a failure to write the cache file" --reporter compact
```

| test | writer | before | after |
|---|---|---|---|
| A rename which fails keeps the target | `Biz::Utils::rename_file()` | fails: the target is **deleted** (`"" == "old"`) | passes |
| A renamed file replaces the target | `Biz::Utils::rename_file()` | passes | passes |
| Writing a file fails if the data cannot be written | `Yaml::write_file()` (user presets) | fails: the file holds the partial new content (`"xxxxxxxxxxxx"`) | passes, `WriteError`, previous content kept |
| PresetUpdater keeps the stored sources when they cannot be written | `RepositoryManifest.json` | fails: no error reported, the manifest is **cut** | passes, error reported, manifest kept. Correction: with the round 0 limit (half the manifest) the write which failed on this build was the rewrite when the database opens, so the job ended before it wrote the selection; round 1 changed the limit so that the selection write fails |
| Text styles which cannot be stored keep the stored file | text styles | fails: the style file is cut | passes |
| PresetBundle caching reports a failure to write the cache file | bundle cache | fails: the cache is cut | passes |

Outputs: `before/new-tests.txt` (5 of 6 test cases fail), `after/new-tests.txt` (all pass). Full `ctest` on that build: 20/20 suites pass.

## Not covered

A file which the helper writes in place (another owner, hard links; Windows: EFS, own access control entries) can still be cut by a failed write: #566. Windows is verified by reading only.
