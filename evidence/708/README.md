# #708: CLI aborts (exit 134) on an empty or invalid --gcode-substitutions value

Base: `master` `afeb085b6f`. The code involved is unchanged in `6df3d415ee`, the base of the PR.
Head: branch `epic/708-gcode-substitutions-validation` at `54635e75c4`.
Linux x86_64, Release build. `prusa-slicer` is the launcher binary of the build (`src/slic3r-app-launcher/slic3r-app-launcher`).

## CLI and load paths (`before/cli-summary.txt`, `after/cli-summary.txt`)

`scripts/repro.sh <slicer> src/slic3r-shared/test/data/legacy_2_9_7_mk4s_full.ini <dir>` slices a 20 mm cube with the default printer.
The command line drops empty items of a comma-separated list (#725), so the reproducer gives every field of a substitution.

| Case | master | head |
|---|---|---|
| `--gcode-substitutions ""` | exit 134, `terminate` (`Invalid length of gcode_substitutions parameter`) | exit 0, G-code written, no substitutions (as 2.9.7) |
| `--gcode-substitutions "" --gcode-substitutions "M107,M107 ; replaced,i,n"` | exit 134 | exit 0, 6 lines replaced (the empty occurrence adds no values) |
| `--gcode-substitutions "" --gcode-substitutions ""` | exit 134 | exit 0, G-code written, no substitutions |
| `--gcode-substitutions a` | exit 134 | exit 1, "Invalid G-code substitutions. ... the number of values is 1." |
| `--gcode-substitutions "a;b;;"` | exit 134 | exit 1, the same error |
| `--gcode-substitutions "G1,G0,i,n,M107"` (5 values) | exit 134 | exit 1, "... the number of values is 5." |
| `--gcode-substitutions "(,x,r,n"` (invalid regular expression) | exit 134 | exit 1, "The regular expression of substitution 1 is invalid: Unmatched marking parenthesis ..." |
| `--gcode-substitutions "M107,M107 ; replaced,i,n"` (valid) | exit 0, 6 lines replaced | exit 0, 6 lines replaced |
| 3MF project holding `gcode_substitutions = a` (written by `--export-3mf`), then `--export-gcode project.3mf` | exit 134 | exit 1, the error |
| `--load` of a PrusaSlicer 2.9.7 MK4S configuration and a 2.x ini with `gcode_substitutions = "G1";"G0"` | exit 134 | exit 1, "... the number of values is 2." |

Every error names the key: "See config keys: gcode_substitutions".

![CLI before/after](cli-before-after.png)

## Desktop app (`gui/`)

`scripts/gui-steps.sh <build dir> <dir>` writes a project with `gcode_substitutions = a` with the CLI, opens it headless with the test server (`scripts/gui.sh`), and clicks Slice.

- master: the app terminates while exporting the G-code (`gui/before-app-log-excerpt.txt`: `terminate called after throwing an instance of 'Slic3r::RuntimeError'`); `gui/before-after-slice.png` is the empty screen after the crash, the test server no longer answers.
- head: `gui/after-after-slice.png`, the bed is marked INVALID, the notification shows the error, the app keeps running (`gui/after-status-after-slice.json`).

![Desktop after Slice, head](gui/after-after-slice.png)

## Tests

`scripts/targeted.sh <build dir> <dir>` runs the new tests. On master, the two tests using the new error code are replaced by probes that compile there (`scripts/*_base_probe.cpp`: the type of the exception, the InvalidData state).

| Test | master | head |
|---|---|---|
| fff `[GCodeFindReplace]` "Find/Replace reports invalid substitutions as a slicing error" | fails (RuntimeError, not a slicing error) | passes |
| slic3r-shared "Malformed G-code substitutions: slicing reports InvalidGCodeSubstitutions error" | aborts (134) | passes |
| slic3r-shared "ConfigItemSubstitutions: shows an incomplete substitution" | fails its first assertion: the incomplete value `{"a", "b", ""}` shows zero rows (the master editor counts only whole groups of four) | passes |
| slic3r-shared "ConfigItemSubstitutions: keeps an incomplete substitution as it is" (edit of another row, edits of the incomplete row, add, remove) | not on master (it needs the new editor API) | passes |
| master probe "ConfigItemSubstitutions: shows a complete substitution followed by an incomplete one" (`scripts/ConfigItemSubstitutionsTests_base_probe.cpp`) | throws `std::out_of_range` (`vector::_M_range_check: __n (which is 7) >= this->size() (which is 5)`) for `{"a", "b", "", "", "M107"}` | not needed on the head (covered by the tests above) |
| slic3r-app-cli "CLI reports invalid G-code substitutions*" | aborts (134) | passes |
| slic3r-app-launcher "CLI reads an empty value of a list option as an empty list" (`""`, `""` repeated, `""` with a valid value in either order, no value) | fails (a list of one empty value) | passes |

Outputs: `before/test-*.txt`, `after/test-*.txt`. The master editor run (`before/test-shared-editor.txt`) contains both the first test and the probe. Full ctest on the head: `tests/ctest-head.txt`, 22 of 22 suites pass with `SLIC3R_TEST_REQUIRE_OFFSCREEN_GL=1`.

## Not fixed here: a regular expression too complex to match (#740)

`scripts/regex-probe.sh <slicer>` slices the cube with `--gcode-substitutions "(.+)+ZZZZZ,x,r,n"`. The expression compiles, so it passes the new check, but matching it on the G-code exceeds the complexity bound of boost::regex. Master and head both exit 134 with `boost::wrapexcept<boost::regex_error>` (`before/regex-probe.txt`, `after/regex-probe.txt`). Filed as #740.
