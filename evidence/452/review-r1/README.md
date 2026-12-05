# #452 - review round 1 of PR #455: empty legacy vectors

Finding 3 of the review of PR #455 and its siblings in the legacy import. Fixed by commit "Legacy: Check for an empty vector before reading a per-filament value".

## Environment
- before: branch `epic/1-config-panic-errors` at 60372f2c36 (the PR head reviewed in round 1) with only the new tests of round 2 applied, Linux x86_64, Release build
- after: branch `epic/1-config-panic-errors` at 43c1fefdfd, same build configuration
- `build/` is the Release build directory, `build-assertions/` a Release build with `-D_GLIBCXX_ASSERTIONS` (libstdc++ bounds checks), used where an out-of-bounds read is not observable in Release.
- Transcripts are shortened (`[...]`, stack traces); the commands, the messages and the exit codes are unchanged.

## How to reproduce
```sh
cd <build dir>/src/slic3r-shared
reproducer/run-tests.sh ./slic3r-shared-tests <output dir>    # runs every reproducer of round 2 separately
```

## Result
- "Legacy empty per filament override is not used": the 5-extruder test config with a blank `filament_retract_length =`. before: `is_nil(filament_id)` reads the first value of the empty vector. In the Release build the read hits stale capacity and the test passes, so the out-of-bounds read is shown with libstdc++ assertions: `Assertion '__n < this->size()' failed`, SIGABRT (exit code 134). after: the empty value is skipped, the filament has no override.
- "Legacy extruder offset has a value per extruder": an empty, single, two and six values for 5 extruders. before: kept as 0, 1, 2 or 6 values. after: 5 values (default for the empty value, repeated or cut otherwise).
- "Legacy empty nozzle diameter describes one extruder": before: zero tool and filament boxes. after: one of each.

![Tests before/after](tests-before-after.png)
