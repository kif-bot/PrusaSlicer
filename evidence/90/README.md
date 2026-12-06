# #90: PrusaSlicer invalidates its own settings file

Part of epic #5 (E05). Fixed by "Fix #11073: AppConfig: Save the settings atomically and recover a damaged file" and "Utils: Add write_file_atomically() to replace a file without a torn state". The physical printer files are not changed by this PR, see #532. The recovery was extended after review round 1 by "AppConfig: Keep every settings file that recovery could overwrite".

## Environment
- **before:** `master` at 9a4c6439f7 (3.0.0-alpha15), Linux x86_64, Release build
- **after:** branch `epic/5-settings-persistence` (PR for epic #5), same build configuration. The desktop runs and unit tests were repeated on the head after review round 2, from a clean build.
- **Desktop application:** runs under Xvfb and is driven through its test server (`--test`), with a throwaway profile (`--datadir`) seeded from `reproducer/seed.json`: services off, first run done.

## Reproducer
`reproducer/s90.sh`, run from the root of a build tree with `reproducer/` copied to `evidence-5/`:
1. In Preferences > Services, enable Printables, then quit through Menu > Exit (a normal close, which saves the settings).
2. Cut `PrusaSlicer.json` to half its size. This is what the in-place write (`ofstream` on the target) leaves behind when it is interrupted, and it is the kind of damaged file the original report shows.
3. Start the application again.

## Result

![after restart, before/after](after-restart-before-after.png)

- **before:** the cut file cannot be parsed, so the application starts with default settings (`initialized=false`, `enable_printables=false`) and shows the first-run wizard again. The defaults are saved over the user's file. See `before/transcript.txt`, `before/1-after-restart.png`, `before/2-services-after-restart.png`.
- **after:** each save writes `PrusaSlicer.json.bak` and then `PrusaSlicer.json`, each atomically: a temporary file, flushed to disk, then renamed. On the restart, the settings come from the backup (Printables still enabled, no wizard). The damaged file is kept as `PrusaSlicer.json.damaged-<time>`. The backup is also kept as a copy whenever it was not fully loaded, and saving is disabled (and reported) when no copy can be made. The user is told about it at startup (`after/startup-dialog.txt`; in test mode the dialog is recorded by the test server instead of being shown). After review round 4, its first sentence ends "from the last backup copy it saved, so the latest changes may be missing" instead of "from its backup copy, which is written with every save"; the transcript was recorded before that wording change. See `after/transcript.txt`, `after/1-after-restart.png`, `after/2-services-after-restart.png`.

## Unit tests (`slic3r-shared-tests`, `AppConfigPersistenceTests.cpp`)
The tests use only API that exists on the base commit, so they build and run on both commits. See `before/unit-tests.txt` and `after/unit-tests.txt`.

| Test | before | after |
|---|---|---|
| Every setting keeps a changed value after a restart (table-driven over all settings) | passes (regression guard) | passes |
| A settings file cut short by an interrupted save keeps the settings | fails | passes |
| An empty settings file keeps the settings | fails | passes |
| A settings file which cannot be read is not overwritten | fails | passes |
| A settings file without its advanced part keeps the settings | fails | passes |
| A setting with an unreadable value does not reset the others | fails | passes |
| Settings of another version are kept | fails | passes |
| An instance which changed nothing does not overwrite the settings at exit (#89) | fails | passes |
| A settings section which is not an object does not lose the file | aborts (SIGABRT in `load_box`) | passes |
| Two instances keep each other's changes (#89) | fails | passes |
| Two instances started from the backup keep each other's changes (#89) | fails | passes |
| Sections and members of another version are kept | fails | passes |
| An advanced setting which cannot be read does not reset the others | fails | passes |
| Settings restored from the backup stay after a restart | fails | passes |

The load report (backup copies, a missing primary with a damaged backup, a settings path that is a folder, unreadable advanced members) is covered by `AppConfigTests.cpp`. It uses API added by this PR, so it runs only after.

## Not verified here
Only Linux was run. Windows and macOS code paths were not executed:
- **Windows:** the replacement is `MoveFileExW(MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)`, retried for up to 0.3 s while another process holds the file. It never removes the old file first. The new file gets the access rights its folder gives to new files, and a read-only file is not replaced. The flush goes through `_commit()`.
- **macOS:** the flush uses `F_FULLFSYNC`.

Windows does not guarantee that the rename is atomic on every file system. The backup covers that case: it is complete before the settings file is replaced.

The original report is from 2.6 on Windows (an `.ini` with null characters). The 3.0 file is JSON, so the scenario here is the equivalent 3.0 failure, not the 2.6 one.
