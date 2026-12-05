# #74 - Saving a preset with a different layer height crashes (CORE One INDX 4T)

Part of epic #1 (E01). Fixed by commit "Fix #15875: Presets: Do not offer a print preset without tool print presets". A product question is open on the issue (label `needs-human`).

## Environment
- before: `master` at 415eddc52e (3.0.0-alpha15), Linux x86_64, Release build
- after: branch `epic/1-config-panic-errors` at 60372f2c36 (PR for epic #1), same build configuration
- `prusa-slicer` in the CLI transcripts is the launcher binary of the build (`src/slic3r-app-launcher/slic3r-app-launcher`); `build/` is the build directory.
- Transcripts are shortened (`[...]`); the commands, the messages and the exit codes are unchanged.

## How to reproduce
```sh
reproducer/run-74.sh <build dir>
```
The unit test "Print and tool print presets can be saved with a custom layer height" (`slic3r-shared-tests`) drives `PresetInteractor` headless with the test profile bundle of the repository (`hw_config_connect`) for "Prusa XL", "Prusa XL 2T" and "Prusa CORE One INDX 4T": it sets the print layer height, then saves the print preset and the tool print presets of all tools through the save dialog (mocked), as in the report.

## Result
- before: with 0.15 mm (a layer height with tool print presets) the save works; with 0.17 mm the process terminates with an uncaught `std::out_of_range` (index `INVALID_ID` into the empty tool print preset list) thrown from the refresh after the save, SIGABRT, exit code 134 - the "PrusaSlicer immediately closes" of the report.
- after: no abort; the saved print preset is written, but it is not offered for the printer (none of the vendor tool print presets applies to 0.17 mm), so another print preset is selected and every tool has a tool print preset.

![Tests before/after](tests-before-after.png)

## Review round 1 of PR #455
See [review-r1](review-r1/README.md).
