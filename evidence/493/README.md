# #493: profile options per printer of a multi-printer project

- **before:** head of PR #492 (`d2483c64d4`), Linux, Release.
- **after:** branch `epic/3-cli-profile-per-printer`: transcripts at `50a189eabc` (still the behaviour of the current head), tests at `e89d81ebe2` (after the round 1 review fixes), Linux, Release.
- **round 1:** `round1/`, before = the previous head `ffa7fae0f3`, after = `e89d81ebe2`.

## Reproducer
Projects: `two_printers.3mf` (printers `Prusa MK3 0.4` and `Prusa MK3.9S 0.4 HF`, equal beds, one box on bed 1 of each) and `second_printer_only.3mf` (the same, only the second printer holds a box). They are written by the test helper `write_two_printers_project()` in `src/slic3r-app-cli/test/Slic3r/App/CLI/CLIMultiBedTests.cpp` (the same helper the CLI tests use); they are not stored here because they embed the temporary paths of their source models.

The transcripts run the CLI (`prusa-slicer`, i.e. `slic3r-app-launcher`) with an empty home directory and list the written G-codes with their `; printer_model` line. Log lines are removed. The input file is given first: `--material-profile` takes the following arguments as further materials (unchanged behaviour).

| | before | after |
|---|---|---|
| plain profiles, objects on two printers | `Some objects are not on any bed` (the printers are dropped) | error that lists the printers to use as prefixes |
| profiles for printer 1 only (`"Prusa MK3 0.4:..."`) | profile `'Prusa MK3 0.4:Prusa MK3.9S 0.4 HF'` not found | printer 1 becomes an MK3.9S, printer 2 unchanged; both beds exported |
| profiles for both printers (repeated options) | `--print-profile: At Most 1 required but received 2` | the printers swap their presets |
| plain profiles, only printer 2 holds objects | `Some objects are not on any bed` | printer 2 sliced with the given profiles |
| profiles for printer 2 by name, only printer 2 holds objects | profile not found | printer 2 sliced with the given profiles |

Files: `before/cli-transcript.{txt,png}`, `after/cli-transcript.{txt,png}`.

## Tests
- `before/cli-tests.txt`: the new CLI test cases built on the #492 head (`CLIMultiBedTests.cpp` with a test-only adapter for the old `InputParams` field types: `--printer-profile` and `--print-profile` were single values there). 5 assertions fail: the profiles named by printer are not found, the second printer is not sliced. The section "Profiles without a printer name are refused when several printers hold objects" passes on the base too, with the "not on any bed" error. At that time the section for a one-printer project used a two-bed project; it was changed to one bed afterwards, because the second bed is lost on the unchanged one-printer path (#480).
- `before/launcher-tests.txt`: the new launcher test case on the #492 head: repeated `--printer-profile` / `--print-profile` are refused, a material list is split by the parser so the printer name only covers the first material. (The input file of one section was moved in front of the options afterwards, see above.)
- `after/cli-tests.txt` (also the `--bed` test cases), `after/cli-unit-tests.txt`, `after/launcher-tests.txt`, `after/resultexport-tests.txt`: all pass at `e89d81ebe2`.
- `after/ctest-summary.txt`: full ctest at `e89d81ebe2`, 17/17 suites passed.

## Round 1 review fixes
Rules changed by the review of PR #510:
- A value naming a printer is for that printer also when it holds no objects (before: an error "The printer ... holds no objects"). Whether printers hold objects only decides values without a printer name.
- `--bed` names the printers as the input file does, also after the profiles changed their printer presets (before: the names after the profiles, so `--bed A:1` after swapping the presets of A and B exported B's object).
- A 3MF declaring several printers that does not load as a project is an error (before: an exception escaped the CLI, see below).
- `--printer-profile` / `--print-profile` take their value literally (`[Draft]`, `[A,B]`); the list options keep the parser's bracket handling.

Files:
- `round1/before/cli-transcript.{txt,png}`, `round1/after/cli-transcript.{txt,png}`: `--bed "Prusa MK3 0.4:1"` after swapping the presets exports box_b (the object of the other printer) before and box_a after; profiles for the empty printer of `second_printer_only.3mf` with `--export-3mf` are refused before and stored after (both printers are MK3.9S in the written project). The G-code lists the object names, the written 3MF is read back for its presets.
- `round1/before/cli-tests.txt`: the round 1 version of "CLI selects the profiles of the printers of a project by name" on `ffa7fae0f3`: fails in the sections "--bed names the printers as the input project does" (an MK3 G-code of the object of the other printer), "Profiles for a printer holding no objects change that printer", "Profiles for every printer when no printer holds objects" (both refused) and "A project of several printers that does not load as a project is refused" (an exception escaped `CLI::run`, the `Loaded3MFException` was not caught). The section checking the printer names in the error for unnamed values passes there too.
- `round1/before/launcher-tests.txt`: "A printer or print profile is taken literally, also in brackets" fails on `ffa7fae0f3` (`[A,B]` and `[Draft]` were expanded).
- The unit tests of `ProfilePresetSelectionTests.cpp` and `BedExportTests.cpp` use the changed functions and build on the head only.

Note: `slic3r-app-cli-tests` has to run in `src/slic3r-app-cli` of the build tree (as ctest does); run from elsewhere, the test helper finding two printers fails, on the previous head too.
