# #74 - review round 1 of PR #455: print selector after saving a print with tool presets

Finding 5 of the review of PR #455. Fixed by commit "Presets: Refresh the print list after saving a print with tool presets".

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
"Print and tool print presets can be saved with a custom layer height" now also checks the print preset selector after saving (XL, XL 2T and CORE One INDX 4T, a layer height with and without tool print presets).
- before: with a supported layer height the selected entry of the print preset list is still the previous print preset and the saved print preset is not listed, although the selected preset in memory is the saved one (only the refresh of the tool print presets ran).
- after: the selected entry is the saved print preset, which is listed exactly when tool print presets apply to it.

![Tests before/after](tests-before-after.png)
