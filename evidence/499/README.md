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

## Round 1 (review fixes)
- **before:** `deff2d5a05`, the head of #542 before round 1 (on master `b9474888d8`), Linux, Release.
- **#501 before:** master `b9474888d8`, Linux, Release.
- **after:** `05994d0b67` (on master `b9474888d8`), Linux, Release, a fresh build with the new dependencies.

The test outputs of the first round above now show the generated temporary directories as `<temporary directory>`.

### Reproducer
Projects: `resin.3mf` (one SLA printer `SL1`), `two_printers.3mf`, `second_printer_only.3mf`, `one_printer.3mf` (one printer `Prusa MK3 0.4`), and `cube.stl` with `mk3.json` (a configuration of `Prusa MK3 0.4` saved by `--save`). Every transcript runs the same script.

| | before (`deff2d5a05`) | after (`05994d0b67`) |
|---|---|---|
| `resin.3mf --gcode-flavor SL1:klipper` | the option skipped, exit code 0 | `Error for the printer SL1: …`, exit code 1 |
| `resin.3mf --gcode-flavor klipper` (no printer name) | skipped with an error message, exit code 0 | the same |
| `--machine-max-acceleration-extruding "Prusa MK3 0.4:[1000,1200]"` | `Could not convert`, exit code 104 | `1000,1200` for that printer |
| `--machine-max-acceleration-extruding ":[1000,1200]"` | `Could not convert`, exit code 104 | `1000,1200` |
| `--machine-max-acceleration-extruding "[1000,1200]"` | `1000,1200` | `1000,1200` |
| `cube.stl --load mk3.json --printer-notes "Prusa MK3 0.4: verify belt tension"` | `printer_notes =  verify belt tension` (printer name taken) | the full text |
| the same with `--printer-profile "Prusa MK3 0.4"` | the full text | the full text |
| `one_printer.3mf --gcode-comments="Prusa MK3 0.4:maybe"` | `Error: --gcode-comments: …` | `Error for the printer Prusa MK3 0.4: --gcode-comments: …` |
| `--layer-height bad --help` | `Could not convert`, exit code 104 | the help, exit code 0 (as on master) |
| `resin.3mf --export-sla -o out --output-filename-format "{input_filename_base}_given.sl1"` (#501) | master: `Error: PrinterTechnology::SLA doesn't contains configuration key: output_filename_format`, written as `out/resin.sl1` | `out/resin_given.sl1` |

Files: `round1/before/cli-transcript.{txt,png}`, `round1/before/cli-transcript-master.{txt,png}` (the same script on master, for #501), `round1/after/cli-transcript.{txt,png}`.

### Tests
After (`05994d0b67`, master `b9474888d8`, a fresh build):
- `round1/after/ctest-full.txt`: full ctest, 18/18 suites passed. `ctest-full-first-run.txt` and `launcher-tests-first-run.txt` show the first run, in which the new #501 test failed because of a bug in the test (a range-for over a temporary JSON); after fixing the test, the same build directory was rebuilt and both were run again.
- `round1/after/ctest-cli-{1,2,3}.txt`: `ctest -R slic3r-app-cli-tests` three times, passed each time.
- `round1/after/cli-technology-tests.txt`: "CLI refuses a configuration option naming a printer of the other technology", a mixed FFF + SLA project (36 assertions).
- `round1/after/cli-model-file-tests.txt`: "CLI reads no printer name in the values for a model file", with `--load` and with the profiles (7 assertions).
- `round1/after/cli-one-printer-error-tests.txt`: section "An error converting a value naming the printer of a project of one printer names it" (4 assertions).
- `round1/after/cli-option-tests.txt`: the option tests of the CLI, 7 test cases, 209 assertions.
- `round1/after/launcher-bracket-tests.txt`: "CLI reads a list in brackets also after a printer name" (35 assertions).
- `round1/after/launcher-help-tests.txt`: "CLI shows the help whatever the configuration values are" (4 assertions).
- `round1/after/launcher-sla-name-tests.txt`: "Launcher names the SLA archive by --output-filename-format" (#501, 8 assertions).
- `round1/after/launcher-tests.txt`: all launcher tests, 21 test cases, 328 assertions.

## Round 2 (review fixes)
- **before:** `fe5d20a793`, the head of #542 before round 2 (round 1 rebased onto master `b1f5eddd7b`), Linux, Release.
- **master:** `b1f5eddd7b`, the behaviour to keep, Linux, Release.
- **after:** `6ba5509faf` (on master `b1f5eddd7b`), Linux, Release, a fresh build with the new dependencies.

### Reproducer
`round2/{before,master,after}/cli-transcript-r2.{txt,png}` run the same script. `one_printer.3mf` holds one printer `Prusa MK3 0.4`. `mk39.json` is a configuration of `Prusa MK3.9S 0.4 HF` saved by `--save`.

| | before (`fe5d20a793`) | master | after (`6ba5509faf`) |
|---|---|---|---|
| `one_printer.3mf --gcode-substitutions "[Prusa MK3 0.4: ready,ready,i,rename]"` | `" ready";ready;i;rename` (printer name taken from the first item) | `"Prusa MK3 0.4: ready";ready;i;rename` | as on master |
| the same on `two_printers.3mf` (both printers hold objects) | applied to `Prusa MK3 0.4` only | applied to the first printer | error: objects on several printers, as for every value without a printer name |
| `one_printer.3mf --load mk39.json --printer-notes "Prusa MK3.9S 0.4 HF: verify belt tension"` | `printer_notes =  verify belt tension` | the full text | the full text |
| `one_printer.3mf --load mk39.json --layer-height "Prusa MK3 0.4:0.15"` | `Error for the printer Prusa MK3.9S 0.4 HF: Could not convert`, exit code 1 | `Could not convert`, exit code 104 (no printer names) | `layer_height = 0.15` |
| `--query-printer-models --gcode-flavor typo:klipper -o out/models.json` | `models.json` written, exit code 0 | `Invalid value 'typo:klipper'`, exit code 105 | as on master, nothing written |
| `one_printer.3mf --layer-height 0.2,0.3` | `--option: At Most 1 required but received 2`, exit code 114 | `--layer-height: …`, exit code 114 | as on master |

The round 1 transcript (`round1/after/cli-transcript.txt`) gives the same output on `6ba5509faf`.

### Tests
After (`6ba5509faf`, master `b1f5eddd7b`, a fresh build):
- `round2/after/ctest-full.txt`: full ctest, 18/18 suites passed.
- `round2/after/ctest-cli-{1,2,3}.txt`: `ctest -R slic3r-app-cli-tests` three times, passed each time.
- `round2/after/launcher-bracket-tests.txt`: "CLI reads no printer name in a list in brackets" (`ReadCLITests.cpp`), the `--gcode-substitutions` list for a project of one printer and for printers that all hold objects (30 assertions).
- `round2/after/cli-bracket-unit-tests.txt`: section "A list in brackets names no printer" (`ConfigOptionSelectionTests.cpp`, 7 assertions).
- `round2/after/cli-load-names-tests.txt`: "CLI names the printer of a project as loaded before --load" (`CLIMultiBedTests.cpp`, 35 assertions).
- `round2/after/launcher-whole-value-tests.txt`: "CLI reads the configuration values as a whole for an action without printers" (`ReadCLITests.cpp`, 14 assertions): `--query-printer-models --gcode-flavor typo:klipper` exits with 105; the queries, `--help-fff` and the desktop application refuse `--layer-height MK4:0.2`; an export keeps both values.
- `round2/after/launcher-query-tests.txt`: "Launcher checks a configuration value before a query" (`LauncherOutputTests.cpp`, the launcher executable): exit code 105, no `models.json` (3 assertions).
- `round2/after/launcher-arity-tests.txt`: "CLI names the option of a value with too many items" (`ReadCLITests.cpp`): `--layer-height: At Most 1 required but received 2`, exit code 114 (3 assertions).
- `round2/after/cli-option-tests.txt`: the option tests of the CLI, 10 test cases, 270 assertions.
- `round2/after/launcher-tests.txt`: all launcher tests, 26 test cases, 387 assertions.

## Round 3 (review fixes)
- **before:** `6ba5509faf`, the head of #542 before round 3. **master:** `b1f5eddd7b`. **after:** `167f3c7f84` (on master `b1f5eddd7b`). Linux, Release; the after build is a fresh build with the new dependencies.

`round3/{before,master,after}/cli-transcript-r3.txt`: a query with a number given twice and with a list given twice.

| | before (`6ba5509faf`) | master | after (`167f3c7f84`) |
|---|---|---|---|
| `--query-printer-models --layer-height 0.2 --layer-height 0.3 -o out/models.json` | `models.json` written, exit code 0 | `--layer-height: At Most 1 required but received 2`, exit code 114, nothing written | as on master |
| `--query-printer-models --machine-max-acceleration-extruding 1000 --machine-max-acceleration-extruding [1200,1500] -o out/models.json` | written, exit code 0 | written, exit code 0 | written, exit code 0 |

Tests (after, a fresh build):
- `round3/after/ctest-full.txt`: full ctest, 18/18 suites passed.
- `round3/after/ctest-cli-{1,2,3}.txt`: `ctest -R slic3r-app-cli-tests` three times, passed each time.
- `round3/after/launcher-occurrences-tests.txt`: "CLI reads the occurrences of an option as one value for an action without printers" (`ReadCLITests.cpp`, 6 assertions).
- `round3/after/launcher-query-tests.txt`: "Launcher checks a configuration value before a query" (`LauncherOutputTests.cpp`, the launcher executable, now also with the number given twice: exit code 114, no output file; 6 assertions).
- `round3/after/launcher-tests.txt`: all launcher tests, 27 test cases, 396 assertions.

Known limit, not changed in round 3: whether a value starts with a list in brackets is read by scanning the command line, not from the token CLI11 gave the option. CLI11 2.5.0 expands a list before any hook of the option sees it. Rare command lines read another token: a `--` ending an earlier list, an option-shaped value of a string option, `--option= <next>`. See the PR #542 body, "Known limits".
