# #450: Result export preparation aborts the process or hides the failure

Base: fork `master` 8e7238a5ff. After: the head of the PR fixing #450. Release builds.

## Unit tests (items 1, 2, 4 and the local export found by the sweep)

`reproducer/run-tests.sh <build-dir>` runs each new test on its own, because an abort ends the
whole test binary. The tests are in `src/slic3r-shared/test/`.

![tests before and after](tests-before-after.png)

Before, every new test aborts with SIGABRT (exit code 134): the `ASSERT` in
`write_lineview_to_path()` (item 1), `std::terminate()` from the worker thread (item 2), the
`ASSERT` around `ZipArchive::add_entry()` (item 4) and the `ASSERT` in `PrintHostLocal::move_file()`.
After, all pass. The two existing finalizer tests pass on both.

## Command line (items 2 and 4)

`reproducer/cli.sh <build-dir> <work-dir>`:

- G-code export with `TMPDIR` naming a regular file (item 2).
- 3MF export of a model of 900 cubes with the size of written files limited to 2 KiB, so that
  writing the model entry fails as on a full disk (item 4). The signal of the limit is ignored,
  the write fails with `EFBIG`.

![CLI before and after](cli-before-after.png)

Before, both abort the process (exit code 134; the 3MF case aborts in the `ASSERT` in
`ZipContextScoped::~ZipContextScoped()`, its message is not printed). After, both print an error
and exit with code 1.

Item 1 (a temporary folder removed while the application runs) is covered by the unit test only:
the CLI cannot remove the folder between its start and the export.

## Desktop app (item 3)

`reproducer/gui-export-failure.sh <out-dir>` starts the app headless (Xvfb) with a throwaway
profile, loads a 20 mm cube, slices it, makes the temporary folder read-only (`chmod 555`, as lost
permissions would) and exports the G-code with Ctrl+G, answering the save dialog through the
in-app test server. The temporary file of the export cannot be created, so no export job starts.

Before: nothing visible happens; the failure is only in the log
(`ResultExportDataFinalizer has failed: Failed to open file for writing: ...`).

![before](before/gui-export.png)

After: an error notification "Export failed" with the reason, like a failed export job.

![after](after/gui-export.png)
