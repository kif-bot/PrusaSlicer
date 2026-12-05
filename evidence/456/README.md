# #456 - 3.0 project: malformed configuration data in a project file aborts loading

Found in the review of PR #455 (finding 2) and in the sweep of the defect class. Fixed by commits "3MF: Report malformed volume and layer range settings instead of aborting" and "Config: Check the preset metadata of a project configuration".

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
- "3MF with malformed volume or layer range settings is loaded with an issue": a stored project whose project JSON is edited (volume settings not an object, layer range configuration not an object or missing, layer range z missing). before: the first case (volume settings not an object) hits the release assertion of `Config::load_box()`, SIGABRT (exit code 134). after: a volume or range config issue, the volume keeps its default settings or the range is skipped, the rest of the object is loaded.
- "Loading a project configuration checks its consistency": before: more tool print presets than tools or more materials than slots are accepted (`SelectedPreset::make()` asserts on them later), a missing hardware configuration throws a JSON exception (uncaught by the CLI `--load`). after: an error is returned.
- "HwPrinterConfig json with inconsistent tools is rejected": before: the first case, a tool address over the tool count, is written out of bounds (SIGSEGV, exit code 139), which ends the run before the other cases. after: an error is returned for each.
- "HwPrinterConfig json with addresses counted from 1 is loaded": before: the feeders of a configuration with addresses counted from 1 are not converted and refer to the wrong tool. after: tools, feeders and materials are converted alike.

![Tests before/after](tests-before-after.png)
