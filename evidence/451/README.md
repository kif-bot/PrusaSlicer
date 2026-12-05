# #451 - CLI aborts on a malformed number in an option value

Found while working on #72, part of epic #1 (E01). Fixed by commit "Fix #16192: CLI: Report an invalid option value instead of aborting".

## Environment
- before: `master` at 415eddc52e (3.0.0-alpha15), Linux x86_64, Release build
- after: branch `epic/1-config-panic-errors` at 60372f2c36 (PR for epic #1), same build configuration
- `prusa-slicer` in the CLI transcripts is the launcher binary of the build (`src/slic3r-app-launcher/slic3r-app-launcher`); `build/` is the build directory.
- Transcripts are shortened (`[...]`); the commands, the messages and the exit codes are unchanged.

## How to reproduce
```sh
reproducer/cli.sh <build dir>
reproducer/run-tests.sh <build dir>    # "CLI rejects a malformed number" and "CLI accepts a float or percentage config option"
```

## Result
- before: `std::stod` / `std::stoi` throw and terminate the process (exit code 134) for `--seam-gap-distance wide`, `--scarf-seam-start-height half`, `--scale big` and `plugin keygen -k large`; `--seam-gap-distance 40%%` is accepted as 40 %.
- after: "Expected a number, got '...'" naming the option (exit code 105), the key size fails its conversion (exit code 104, CLI11 conversion error). `40%` is still accepted.

![CLI before/after](cli-before-after.png)

![Tests before/after](tests-before-after.png)
