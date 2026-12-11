# #650 review round 1

Head `bd77f7c40d` (new commits `e525988502` "AppConfig: Release the startup lock once the files are
kept" and `bd77f7c40d` "AppConfig: Test the startup without the lock, and its lock through a link"),
Linux, Release. Steps: `round1.sh`, run from the source root with the build dir `build` and
`SLIC3R_TEST_REQUIRE_OFFSCREEN_GL=1`.

## Focused tests, repeated
- `[Recovery]` (6 test cases, 84 assertions) 20 times in a row: no failure.
  `recovery-tests.log` is the last run.
- `[AppConfig]` (36 test cases, 645 assertions) 5 times in a row: no failure.
  `appconfig-tests.log` is the last run.

## Mutation checks (each a rebuild of the test program with one change to AppConfig.cpp)
- `mutation1-always-move.log`: `keep(path, lock.has_value())` replaced by `keep(path, true)`,
  so the damaged file is moved also without the lock. Fails: all three sections of "A start
  without the lock for another reason copies a damaged file and does not move it" (the settings
  path is empty), and "A start which cannot lock the settings copies a damaged file and does not
  move it".
- `mutation2-no-link.log`: the startup locks `<settings path>.lock` without following the link
  (`lock_path(path)` instead of `lock_path(target)` in `lock_settings_for_startup()`). Fails:
  both sections of "A start locks the settings file which a link points to" (no wait for the
  holder of the shared file's lock; 50 attempts while only a lock beside the link is held).
- The source was restored before the full build (`cmp` against the saved copy).

## Full ctest
`ctest.log`: 22/22 suites pass (`ctest -j4`).

The new tests were not run on master: master has no lock at startup, so the moved file and the
lock attempts they check cannot match there; the mutations above check each new piece of code.
