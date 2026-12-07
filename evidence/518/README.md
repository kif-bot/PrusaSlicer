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
