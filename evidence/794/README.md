# #794: preset name placeholders in the custom G-code (PR 1: `printer_preset`, `print_preset`, `filament_preset`)

Head `14e2471d4b` (`epic/23-preset-placeholders-gcode`), base master `d61f8241ca`. Release build, Linux.
`physical_printer_preset` is the stacked follow-up PR.

## Reproducer tests
New tests, run on the head and with `src/libslic3r/src/libslic3r/PrintApply.cpp` of the base (the only file
of the fix; the tests are the same in both runs):

- `slic3r-shared-tests "[PresetPlaceholders]"` (`PresetPlaceholdersTests.cpp`): a custom end G-code
  `; PRESET NAMES <{printer_preset}>|<{print_preset}>|<{filament_preset[0]}>` with empty names, with real
  names (spaces kept), and with a print preset that differs only by its name (the G-code is exported again).
- `slic3r-app-cli-tests "CLI fills the preset name placeholders of the custom G-code"`: the same end G-code
  given on the command line, output file name format `{printer_preset}.gcode`.

| | before (base) | after (head) |
|---|---|---|
| slicing tests | fail: the export fails, the process ends in "Invalid data" (`before/slicing-tests.txt`) | pass (`after/slicing-tests.txt`) |
| CLI test | fails: "Placeholder parser substitution failed. See config keys: end_gcode", exit 1 (`before/cli-test.txt`) | passes (`after/cli-test.txt`) |

Full ctest on the head: 22/22 suites passed (`after/ctest-summary.txt`).

## The values
CLI, `--printer-profile "Prusa MK3.9 0.4" --print-profile "0.20mm SPEED @MK4 0.4" --material-profile
"Prusament PLA @MK4 0.4"`, end G-code with the three placeholders and the three `*_settings_id` values, output
file name format `{printer_preset}__{print_preset}__{filament_preset}.gcode`:

- G-code (`names/gcode-line.txt`): `<Original Prusa MK3.9>|<0.20mm SPEED @MK4 0.4>|<Prusament PLA @MK4 0.4>`,
  the same as `printer_settings_id`, `print_settings_id`, `filament_settings_id[0]`.
- Output file name (`names/output-file-name.txt`): `OriginalPrusaMK3.9__0.20mmSPEED@MK40.4__PrusamentPLA@MK40.4.gcode`.

The G-code and the output file name get the same preset names; the file name removes the spaces. The printer
value is the printer preset name, not the alias that `--printer-profile` takes (model and nozzle). The run was
on `0b133150f7`, which has the same code as the head (only the CLI test differs).

## Bundled profiles
- No bundled preset (`resources/presets`, 484 YAML files) uses `printer_preset`, `print_preset`,
  `filament_preset`, `physical_printer_preset` or a `*_settings_id` value.
- A 20 mm cube sliced by the CLI with Prusa MK4S MMU3, MINI & MINI+, XL and MK3.9 (0.4 nozzle, 0.20mm print
  profile, Prusament PLA; `corpus/printers.txt`) on the fix (`85d0d5b408`) and on its base `d15093b9bc`
  (same code as this head and base): the G-code differs only in the generation time and two generated ids
  of the embedded metadata (`corpus/*.gcode.txt`, the full diffs).
