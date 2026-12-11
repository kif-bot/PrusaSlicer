# #794 PR 2: `physical_printer_preset` in the custom G-code

Head `bae63c9b82` (`epic/23-physical-printer-placeholder-gcode`), stacked on PR 1 #842 (`14e2471d4b`, on master
`d61f8241ca`). Release build, Linux.

## Tests
Run on the head and with the `src/libslic3r/src/libslic3r/PrintApply.cpp` of PR 1 (which defines the preset
name placeholders but not the physical printer ones); the rest of the tree, tests included, is the head.

| | before (PR 1 `PrintApply.cpp`) | after (head) |
|---|---|---|
| `slic3r-shared-tests "[PresetPlaceholders]"` | fail: the export ends in "Invalid data" (`before/placeholders-tests.txt`) | pass (`after/placeholders-tests.txt`) |
| `slic3r-shared-tests "[ResultExport]"`, "The custom G-code gets the physical printer name of the output file name" | fail: after slicing, error 40 `PlaceholderParser` (`before/export-name-tests.txt`) | pass, 14 test cases (`after/export-name-tests.txt`) |
| `slic3r-app-cli-tests "CLI fills the preset name placeholders of the custom G-code"` | fail: "Placeholder parser substitution failed", exit 1 (`before/cli-test.txt`) | pass (`after/cli-test.txt`) |

- The end G-code of the tests: `... |<{physical_printer_preset}>` (empty without a physical printer; the
  selected file-export printer "Office MK4 printer"; after its rename "Home MK4 printer", exported again).
- The status lines with error 4 (`ToolOverridesInSingleToolPrint`) at the start of
  `before/export-name-tests.txt` are the project's own updates before the test fixture disables the tool
  overrides that the test preset bundle enables on its single-tool printer (explained in the test).
- Affected suites on the head: `slic3r-shared-tests "[slicing],[PhysicalPrinter],[ProjectInteractor]"`, all
  passed (`after/affected-suites-summary.txt`).
- Full ctest on the head: 22/22 suites passed (`after/ctest-summary.txt`).

## Bundled profiles
No bundled preset uses `physical_printer_preset` or `physical_printer_settings_id` (see `../README.md`); the
G-code of a profile without them does not change.
