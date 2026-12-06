# #495: Project backup (PR #561)

Before: fork master `b1f5eddd7b` (plus the new test files). After: PR head `cfe406e1d0`. Linux, Release.

Automated tests in `src/slic3r-shared/test/Slic3r/Biz/BackupStoreTests.cpp`, run one by one with `../494/scripts/run-tests.sh` (`before/tests.txt`, `after/tests.txt`):

| test case | before | after |
|---|---|---|
| A failed project backup does not end the application and later backups still run | the job exception is rethrown on the main thread (`type_error`), and the next backup never runs | passes: logged, next backup written |
| Project backups without a backup folder do not end the application | the constructor throws (`create_directories`) | passes |
| Closing with a damaged backup folder does not end the application | **process aborted** (`terminate` from `~BackupStore`) | passes |
| A crashed project which cannot be discarded does not end the application | `restore_backups` throws (`remove: Directory not empty`), the restore is never completed | passes |

`scan_for_crashes()` (timer callback) and `~CLIRuntime()` were fixed by reading the code; they use the same error code calls and catch handler. They have no separate reproducer.

Full `ctest` on the PR head: 18/18 suites pass.
