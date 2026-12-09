# #518: Two overlapping saves of the settings can lose a change

Before: fork master `f4235160ee` plus the first commit of the PR (`Utils: Let a test act before write_file_atomically() replaces a file`, a test hook that is empty by default and changes no behaviour) and the reproducer test cases of the PR. After: PR head `13f8e56ef7` (rebased on master `3d56913680`). Linux, Release.

The reproducers are deterministic: a hook, called just before `write_file_atomically()` replaces a file, runs the second instance's save between the first instance's read and its replacement of the file. `scripts/run-new-tests.sh` runs them.

## Settings (`PrusaSlicer.json`)
`Two instances which save at the same time keep each other's changes`: two instances change different settings. The second one saves while the first one has read the file and written the backup, and is about to replace the file. Then the second one saves again periodically.

| | before | after |
|---|---|---|
| change of the second instance after a restart | **lost** (`restore_win_position` is back to `true`) | kept |
| `PrusaSlicer.json.bak` | **differs** from `PrusaSlicer.json` (it holds the second instance's version) | equal to the file |

Before: `before/appconfig.txt` (exit code 42, 2 failed assertions). After: `after/appconfig.txt` (also `A save which finds the settings locked keeps the change for the next save`, which needs the lock and has no "before").

## Printer configurations (`configs/printer_configs.json`)
`Two instances which store at the same time keep each other's changes`: one instance changes a nozzle of the XL 5T, the other one of the XL 2T. The second one stores while the first one has read `printer_configs.json` and is about to replace it.

| | before | after |
|---|---|---|
| XL 2T nozzle in the file | **`0.4`**: the change is lost, and neither instance writes it again | `0.6` |

Before: `before/presets.txt` (exit code 42). After: `after/presets.txt` (also `A store which finds the files locked keeps the change for the next call`).

## Lock
`after/filelock.txt`: the `FileLock` tests, among them a holder process killed with SIGKILL while it holds the lock: the lock is free afterwards, and while it was held the wait ended after its timeout.

## Full test suite
`after/ctest-summary.txt`: 20/20 test suites pass on the PR head.

# Review round 1

**Before:** the previous PR head `13f8e56ef7`, plus only the test seams and the new tests:
- the reworked `write_file_atomically()` test hook (round-1 commit `Utils: Give the test hook of write_file_atomically() a file and no destructor`);
- a call of the new lock-attempt hook before `flock()`, see `round1/before/test-seam-on-previous-head.diff`;
- the new test cases that compile against the previous API. Tests that need `FileLock::is_unsupported()` or `SaveAttempt` cannot be built there.

**After:** the new PR head `3a952ebf51`, rebased on master `eecc40906c`. Linux, Release. `scripts/run-round1-tests.sh` runs the tests.

## Lock identity: two profiles that link one shared file
"Two profiles which link the same settings file keep each other's changes" and "Two profiles which link the same printer configurations keep each other's changes". Each profile's file is a symbolic link to one shared file. The second instance saves while the first one is about to replace the shared file.

| | before | after |
|---|---|---|
| settings | **a change is lost** (`round1/before/appconfig.txt`): the two profiles lock two different lock files | both changes kept |
| printer configurations | **XL 2T nozzle `"0.4" == "0.6"`**: the change is lost (`round1/before/presets.txt`) | both changes kept |

## Lock errors
"A save which cannot lock the settings writes them only without lock support" and "A store which cannot lock the files writes them only without lock support".

| injected error of the lock attempt | before | after |
|---|---|---|
| `EACCES` (as reported by an SMB share) while another instance holds the lock | **written without the lock** | nothing written, the change is kept for the next save |
| `EIO` | **written without the lock** | nothing written, the change is kept for the next save |
| `ENOLCK` (no lock support) | written without the lock | written without the lock |

`FileLock` itself ("A file lock tries again after an attempt which another holder makes fail", `round1/before/filelock.txt`):
- **Before:** an `EACCES` is returned at once as an error.
- **After:** it is retried. If another holder keeps the lock, the call ends with `timed_out` after the budget. If the lock is free, a later attempt takes it.

## Final save at exit
"The last save of the settings waits longer for another instance". Another instance holds the lock and releases it after 1.5 s. The settings are destroyed, as at exit.
- **Before:** the 0.5 s wait times out and the change is **lost** (`round1/before/appconfig.txt`).
- **After:** the final attempt waits up to 5 s, and the change is saved.

## New tests that have no "before" run
These need the new API, or the old code never returns:
- "The last store of the printer configurations waits longer for another instance" (uses `SaveAttempt`).
- "A file lock reports a file system without locks" (uses `is_unsupported()`).
- "A file lock which signals keep interrupting ends with its budget" (the old loop never ends).

These pass on the new head:
- "A file lock moved into another lock releases the lock that one held".
- "The test hook acts only before the replacement of its file".
- The reworked test with a child process that holds the lock.

## After
- `round1/after/appconfig.txt`, `round1/after/presets.txt`, `round1/after/filelock.txt` and `round1/after/atomicfile.txt`: all pass.
- `round1/after/ctest-summary.txt`: 20/20 test suites pass on `3a952ebf51`.

# Review round 2

**Before:** the previous PR head `3a952ebf51` with the new test cases. The case that uses the new `FileLock::Step` / `describe_failure()` API cannot be built there.
**After:** the new PR head `0c575bce74`, rebased on master `cd0dc6d60a` (with #636 and #637). Linux, Release. `scripts/run-round2-tests.sh` runs the tests. Before the rebase, the same commits (`29e819d59e`, on master `eecc40906c`) gave the same results.

| Test | before (`round2/before/`) | after (`round2/after/`) |
|---|---|---|
| `FileLock`: an injected `ENOLCK` is not "unsupported" | **taken as unsupported** | reported at once, not unsupported |
| Settings: `ENOLCK` while another instance holds the lock | **written without the lock**: the file and the backup change | nothing written, the change stays pending |
| Printer configurations: `ENOLCK` while another instance holds the lock | **stored without the lock** (`Saved`) | `Failed`, files unchanged, the change stays pending |
| `FileLock`: 2 ms budget, the first attempt finds the lock held | **a second attempt after the budget takes the lock** | `timed_out` after one attempt |
| `resolve_link()` on a file in a folder that may not be searched | **success**: taken as no link | the error of the check |
| The failed step and the lock file are reported (new API) | (cannot be built) | pass |

The "no lock support" sections now inject `EOPNOTSUPP` and still save without the lock.

`round2/after/ctest-summary.txt`: 20/20 test suites pass on the new head `0c575bce74`.

# Review round 3, and the integration with #649

**Head:** `386d85ad4f`, rebased on master `e6468f1e04` (with #649). Linux, Release. `scripts/run-round3-tests.sh` runs the tests.

## Round-3 fixes (commit 10)
**Before:** the previous head `0c575bce74` with only the extended test hook (`round3/before/test-seam-on-previous-head.diff`).

| Test | before (`round3/before/`) | after (`round3/after/`) |
|---|---|---|
| `EOPNOTSUPP` from opening the lock file (`FileLock`) | **taken as missing lock support** | not missing lock support |
| the same, for the settings save | **saved without the lock** | change pending, files unchanged |
| the same, for the printer configurations | **stored without the lock** | change pending, files unchanged |
| `EOPNOTSUPP` from the first link check of the printer configurations | **stored without the lock** | change pending, files unchanged |
| error of a folder that may not be searched (`AtomicFile`) | **errno category** | system category, "permission denied" |

## One exit budget (commit 11)
**Before:** the rebased head without commit 11 (`dd6fef5555`), with the new test. "The saves before one exit wait for another instance once in all" fails there (`round3/before-exit-budget/appconfig.txt`): the second `save_before_exit()` waits another 5 s (`5000282182 ns < 1 s`) and attempts again (983 attempts instead of 489). It passes on the head (`round3/after/appconfig.txt`).

## Full test suite
- `round3/after/ctest-summary.txt`: 22/22 test suites pass on `386d85ad4f`, with the offscreen OpenGL context required (`SLIC3R_TEST_REQUIRE_OFFSCREEN_GL=1`).
- `round3/after/ctest-summary-before-rebase.txt`: 20/20 on the round-3 commit before the rebase (`e5c2979134`, on master `cd0dc6d60a`).
