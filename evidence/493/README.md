# #493: profile options per printer of a multi-printer project

- **before:** head of PR #492 (`d2483c64d4`), Linux, Release.
- **after:** branch `epic/3-cli-profile-per-printer` (`50a189eabc`), Linux, Release.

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
- `after/cli-tests.txt`, `after/cli-unit-tests.txt`, `after/launcher-tests.txt`: all pass.
- `after/ctest-summary.txt`: full ctest, 17/17 suites passed.
