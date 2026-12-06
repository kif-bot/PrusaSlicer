# #499: configuration options per printer of a multi-printer project

- **before:** `bbd6e930a4` (head of #510, merged as `55ce9bfae7`), Linux, Release. Its application code (`src/slic3r-app-cli`, `src/slic3r-app-launcher`, `src/slic3r-shared`) is the same as in master `645ff12fe1`.
- **after:** branch `epic/3-cli-options-per-printer` at `32e423b461` (on master `645ff12fe1`), Linux, Release, a fresh build.

Commits:
1. `a1627ad0c5` CLI: Read the printer name of a profile or option value up to the first colon
2. `af11a027f7` CLI: Name the printer of a project of one printer as loading it does
3. `32e423b461` CLI: Give the configuration options for each printer of a project

## Reproducer
Projects: `two_printers.3mf` (printers `Prusa MK3 0.4` and `Prusa MK3.9S 0.4 HF`, equal beds, one box on bed 1 of each), `second_printer_only.3mf` (the same, only the second printer holds a box) and `renamed_one_printer.3mf` (one printer `Prusa MK3 0.4`, its stored name changed to `Renamed printer`). They are written by the test helpers in `src/slic3r-app-cli/test/Slic3r/App/CLI/CLIMultiBedTests.cpp`; they are not stored here because they embed the temporary paths of their source models.

The transcripts run the CLI (`prusa-slicer`, i.e. `slic3r-app-launcher`) with an empty home directory and list the written G-codes with their `; printer_model`, `; layer_height`, `; gcode_comments` and `M117` lines. Log lines are removed.

| | before | after |
|---|---|---|
| `--start-gcode`/`--layer-height` given per printer (`"Prusa MK3 0.4:0.15"`, `"Prusa MK3.9S 0.4 HF:0.3"`) | `--layer-height: At Most 1 required but received 2` | each printer gets its own value |
| value without a printer name, both printers hold objects | applied to the first printer only, silently | error listing the printers, with an example |
| `--gcode-comments="Prusa MK3.9S 0.4 HF:true"` | ignored (both G-codes `gcode_comments = 0`) | set for that printer only |
| unprefixed `--no-gcode-comments` (before: `two_printers.3mf --bed "Prusa MK3 0.4:1"`; after: `second_printer_only.3mf`) | `gcode_comments = 1` (an existing flag bug, kept on purpose) | printer 2 holding objects, the value read as before (`1`) |
| unprefixed `--no-gcode-comments`, both printers hold objects | not run before | error, as for every unprefixed value |
| `--output-filename-format "Prusa MK3 0.4:x.gcode"` | taken as the file name format `Prusa MK3 0.4:x` | refused: the option is job-wide; `":Prusa MK3 0.4:x.gcode"` keeps the text |
| `--start-gcode ":M117 Prusa MK3 0.4: ready"` (leading colon), only printer 2 holds objects | not applied to printer 2 | printer 2 gets `M117 Prusa MK3 0.4: ready` |
| one-printer project stored as `Renamed printer`, profiles named by the installed name `Prusa MK3 0.4` | `Printer profile 'Prusa MK3 0.4:Prusa MK3.9S 0.4 HF' wasn't found` | sliced with the profiles (the transcript gives `--bed`; the test covers it with and without) |
| the same project, profiles named by the stored name | sliced | `'Renamed printer:Prusa MK3.9S 0.4 HF' wasn't found` (the project is named as loading it names its printer, as `--bed` and multi-printer projects already did) |

Files: `before/cli-transcript.{txt,png}`, `after/cli-transcript.{txt,png}`.

## Tests
Before (the new tests built on `bbd6e930a4`):
- `before/cli-unit-tests.txt`: "A profile value may start with the name of a printer" (`ProfilePresetSelectionTests.cpp`), 5 assertions fail: the printer name did not end at the first colon, a leading colon was not an escape.
- `before/cli-alignment-tests.txt`: section "A project with one printer is named as loading it names the printer" (`CLIMultiBedTests.cpp`) fails: profiles naming the installed printer were refused without `--bed`.
- `before/cli-occupancy-tests.txt`: section "The other options change the printer holding objects only" fails: `--start-gcode` changed the first printer instead of the one holding objects.
- `before/launcher-tests.txt`: a reproducer test case in `ReadCLITests.cpp` (not kept, it read the old `config_overrides`): `--layer-height MK4:0.2` was refused (`Could not convert`), a repeated option was refused (`At Most 1`), `--gcode-comments=MK4:true` read as false.

After (`32e423b461`, master `645ff12fe1`, fresh build):
- `after/ctest-full.txt`: full ctest, 18/18 suites passed.
- `after/ctest-cli-{1,2,3}.txt`: `ctest -R slic3r-app-cli-tests` three times, passed each time.
- `after/cli-unit-tests.txt` (68 assertions), `after/cli-alignment-tests.txt` (41), `after/cli-occupancy-tests.txt` (42): the reproducers above pass.
- `after/cli-option-tests.txt`: 7 test cases, 202 assertions: "CLI gives the configuration options for the printers they name", "CLI gives the configuration options of a single printer as before" (`CLIMultiBedTests.cpp`) and the unit tests of `ConfigOptionSelectionTests.cpp`.
- `after/launcher-tests.txt`: 12 test cases, 170 assertions (`ReadCLITests.cpp`): the new cases (value kept for the CLI, flags with and without a printer name, conversion per printer and technology, a value converting neither as a whole nor after a colon is refused, `--help`) and the tests of `prusa3d/PrusaSlicer#455` (enum and number validation), adapted to convert through the new option values.
- `after/help-note.txt`, `after/help-fff-note.txt`: the rule as `--help` and `--help-fff` print it.

Note: `slic3r-app-cli-tests` has to run in `src/slic3r-app-cli` of the build tree (as ctest does).
