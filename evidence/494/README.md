# #494: Project save (PR #561)

Before: fork master `b1f5eddd7b` (plus the new test files, which do not change the application). After: PR head `cfe406e1d0` (rebased on `618cc406db`). Linux, Release.

## Desktop app: Ctrl+S on a project whose file is read-only
`scripts/gui-save-failure.sh` exports a small project with the command line, makes the file read-only, opens it in the desktop app (headless, in-app test server) and presses Ctrl+S.

| | before | after |
|---|---|---|
| app | **terminated**: `terminate called after throwing an instance of 'boost::filesystem::filesystem_error'` | keeps running, shows an error notification |
| project file | unchanged (it could not be opened for writing) | unchanged |

| before (app gone) | after |
|---|---|
| ![before](https://raw.githubusercontent.com/kif-bot/PrusaSlicer/evidence/evidence/494/before/gui-1-after-save.png) | ![after](https://raw.githubusercontent.com/kif-bot/PrusaSlicer/evidence/evidence/494/after/gui-1-after-save.png) |

## Command line: `--export-3mf` over an existing project file
`scripts/cli.sh` (full transcripts: `before/cli-summary.md`, `after/cli-summary.md`).

| case | before | after |
|---|---|---|
| input file name not valid UTF-8 | exit 134, `terminate called ... nlohmann ... type_error`, project file **replaced by an empty file** | exit 1, `Saving the project failed: [json.exception.type_error.316] ...`, previous file intact |
| full disk (file size limit, write fails with EFBIG) | exit 1, project file **replaced by a corrupt 8 KiB file** | exit 1, reason printed, previous file intact |
| folder without write permission, file writable | exit 0, file written in place | exit 1, `Permission denied`, previous file intact (documented behaviour change) |
| normal save | exit 0 | exit 0, new file 644 with umask 022, no temporary file left |

## Automated tests
`scripts/run-tests.sh` runs each new test case on its own (`before/tests.txt`, `after/tests.txt`). `scripts/ProjectSaveTests.base.cpp` is the variant of `ProjectSaveTests.cpp` that compiles on the base (the base has no `ProjectSaveResult`; a failed save throws there).
- `A 3MF store which cannot store an object keeps the previous file`: before fails (the file is replaced), after passes.
- `A 3MF store on a full disk keeps the previous file`: before fails, after passes.
- `A failed project save keeps the project as it was and reports why`: before fails (version and file path already changed), after passes.
- `A project which cannot be stored keeps the previous file`: before fails, after passes.
- `[AtomicFile]` cases for `write_file_atomically_with()` are new API (after only).

Full `ctest` on the PR head: 18/18 suites pass.
