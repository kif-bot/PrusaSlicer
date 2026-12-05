# #72 - An invalid CLI enum value aborts in EnumWrapper::set_string

Part of epic #1 (E01). Fixed by commits "Domain: Throw InvalidConfigValue for an unknown enum value" and "Fix #16192: CLI: Report an invalid option value instead of aborting".

## Environment
- before: `master` at 415eddc52e (3.0.0-alpha15), Linux x86_64, Release build
- after: branch `epic/1-config-panic-errors` at 60372f2c36 (PR for epic #1), same build configuration
- `prusa-slicer` in the CLI transcripts is the launcher binary of the build (`src/slic3r-app-launcher/slic3r-app-launcher`); `build/` is the build directory.
- Transcripts are shortened (`[...]`); the commands, the messages and the exit codes are unchanged.

## How to reproduce
```sh
reproducer/cli.sh <build dir>          # command line cases, run from a directory next to the build dir
reproducer/run-tests.sh <build dir>    # unit tests of the PR (domain and launcher tests are the #72 ones)
```

## Result
- before: `--support-material off` panics in `EnumWrapper::set_string()` (SIGABRT, exit code 134); an unknown value in an enum list (`--tower-speed layer1,fastest`) is accepted silently.
- after: both are rejected with "Invalid value '...', accepted values are: ..." naming the option, exit code 105 (CLI11 validation error, like other malformed options). A valid value still works.

![CLI before/after](cli-before-after.png)

Unit tests: the `[ConfigValue]` tests of `slic3r-domain-tests` (unknown enum / enum vector value) abort on the base commit; the new `slic3r-app-launcher-tests` for `read_cli()` abort or fail on the base commit (the test sources were added to the base build for the "before" run). All pass on the PR head.

![Tests before/after](tests-before-after.png)
