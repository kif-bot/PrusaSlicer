# #452 - Legacy config import converts per-filament enum values by index and without bounds check

Found while working on epic #1 (E01). Fixed by commit "Legacy: Convert per-filament enum values by name".

## Environment
- before: `master` at 415eddc52e (3.0.0-alpha15), Linux x86_64, Release build
- after: branch `epic/1-config-panic-errors` at 60372f2c36 (PR for epic #1), same build configuration
- `prusa-slicer` in the CLI transcripts is the launcher binary of the build (`src/slic3r-app-launcher/slic3r-app-launcher`); `build/` is the build directory.
- Transcripts are shortened (`[...]`); the commands, the messages and the exit codes are unchanged.

## How to reproduce
```sh
reproducer/run-tests.sh <build dir>    # "Legacy per filament enum is converted by name for every filament"
```
The test rewrites `cooling_slowdown_logic` of the 5-extruder test config `test_fdm.ini` of the repository to an empty value, a single value and one value per extruder, and imports it.

## Result
- before: the single value (fewer values than extruders) is read past the end of the legacy vector, which is undefined behaviour; in the recorded run the garbage index makes `EnumWrapper::set_index()` assert (SIGABRT, exit code 134). With one value per extruder the legacy integer is used as an index of the new enum, so `consistent_surface` is imported as `uniform_cooling` (an earlier run of the test without the empty case, in which the out-of-bounds read did not abort, failed 4 checks `"uniform_cooling" == "consistent_surface"`).
- after: every filament gets the value with the same name; a short list falls back to its first value like the other per-filament options.

![Tests before/after](tests-before-after.png)

## Review round 1 of PR #455
See [review-r1](review-r1/README.md).
