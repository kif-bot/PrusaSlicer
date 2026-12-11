# #650: Startup recovery can move a settings file which another instance just saved

Fix: branch `fix/650-appconfig-recovery-lock`, head `0c7f830ff8`
(commits `522d173add` "Tests: Let a test act before a rename into a folder" and
`0c7f830ff8` "AppConfig: Move a damaged settings file aside only under the save lock").

## Reproducers
`src/slic3r-shared/test/Slic3r/App/AppConfigConcurrentSaveTests.cpp`, tag `[Recovery]`:

1. "A start which moves a damaged settings file aside moves only the file it read" (Linux).
   Another instance runs, the settings file is damaged, a second instance starts. Just before
   the start moves the damaged file aside, the other instance saves a change (through
   `Tests::ScopedBeforeRename`, which uses the `rename()` the test program already defines, so
   the code under test has no hook). Then both instances make their periodic saves and the
   settings are loaded again.
2. "A start which cannot lock the settings copies a damaged file and does not move it".
   Another instance holds the settings lock while the second one starts.
3. "A start which finds the settings locked loads a good settings file".
4. "A start which moves a damaged settings file aside keeps a copy and tells it" (the normal
   recovery: file moved, copy kept, load report for the startup dialog, lock released).

Run: `build/src/slic3r-shared/slic3r-shared-tests "[Recovery]"` (Linux, Release).

## Before: master `601ccd9df9` with the tests
The tree of the head with `AppConfig.cpp` taken from master, so only the tests and the test
helper are added. `before/recovery-tests.log`: 2 of 4 test cases fail.
- Test 1: the kept copy holds the other instance's good file instead of the damaged content
  (line 404), and after a restart the other instance's change is lost
  (`restore_win_position` is `true`, line 415).
- Test 2: the damaged file was moved although another instance held the lock; the settings path
  is empty (line 447).
- Tests 3 and 4 pass on master.

## After: head `0c7f830ff8`
- `after/recovery-tests.log`: all 4 test cases pass (39 assertions).
- `after/appconfig-tests.log`: all `[AppConfig]` test cases pass (34 test cases, 600 assertions).
- `after/ctest.log`: full ctest, 22/22 suites pass (Linux, Release, `ctest -j4`,
  `SLIC3R_TEST_REQUIRE_OFFSCREEN_GL=1`).

Not run: Windows and macOS.
