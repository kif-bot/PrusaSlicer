# #75 - Instant crash on startup after a profile update (alpha14 / alpha15)

Part of epic #1 (E01). The exact trigger of the report could not be reproduced (label `not-reproducible`); the abort on profile data which E01 is about is fixed by commit "Presets: Skip an unknown enum value of a profile instead of aborting".

## Environment
- before: `master` at 415eddc52e (3.0.0-alpha15), Linux x86_64, Release build
- after: branch `epic/1-config-panic-errors` at 60372f2c36 (PR for epic #1), same build configuration
- `prusa-slicer` in the CLI transcripts is the launcher binary of the build (`src/slic3r-app-launcher/slic3r-app-launcher`); `build/` is the build directory.
- Transcripts are shortened (`[...]`); the commands, the messages and the exit codes are unchanged.

## What was tried
1. All published versions of the `prusa-research-fff` profiles (1.0.0 and 1.0.2 to 1.0.27 from the public offline archive of the profile repository; 1.0.1 is not in the archive) were checked against the config schema of the base build: `scan/scan.py` lists every enum value which the build does not know. Result (`scan/enum-scan.txt`): only `support_material = 0` (a number instead of a name) in 1.0.0 and 1.0.2, which goes to the existing "type mismatch" path and does not abort.
2. `scan/scan_hw.py` checks that every `printer_config` template of every version refers to existing printer, tool, feeder and sheet definitions (the release-mode asserts of `HwConfigEvaluator`): all versions are consistent (`scan/printer-config-scan.txt`). The asserts themselves are filed as #454.
3. The enum definitions of the config did not change between alpha13 and the base commit.
4. A profile update from the live repository (`--preset-update`) with an empty data directory does not crash the base build.

## Hardened class
A profile with an enum value unknown to the application (e.g. written for a newer version) aborted the application while the presets were evaluated at startup - the crash class of this report. The unit test "Preset Evaluator skips an unknown enum value of a profile" loads the test profiles with `arc_fitting: emit_from_a_newer_profile`:
- before: `EnumWrapper::set_string()` panics (in the application the panic aborts the process; in the test binary it is reported as an exception).
- after: the value is logged as an error with its location in the profile and the item keeps its default.

![Tests before/after](tests-before-after.png)

## Review round 1 of PR #455
See [review-r1](review-r1/README.md).
