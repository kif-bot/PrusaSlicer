# #215 physical_printer_preset placeholder in output file names

Command (3.0, no `--output`, so the output file name comes from the format):
`--printer-profile "Prusa MK4 0.4" --print-profile "0.20mm SPEED @MK4 0.4" --material-profile "Prusament PLA @MK4 0.4" -g --output-filename-format "pp-{physical_printer_preset}-x.gcode" cube20.stl`

| build | result |
|---|---|
| 2.9.7 (`--output-filename-format "pp297-{physical_printer_preset}-x.gcode"`) | `pp297--x.gcode`: the placeholder is empty without a physical printer |
| 3.0 base `330ddd5f00` | "Failed to parse output filename: ... Not a variable name", falls back to `cube20.bgcode` |
| 3.0 head | `pp--x.gcode`, as 2.9.7 |

Files:
- `cli-output-name-base-and-297.txt`: base and 2.9.7 CLI output.
- `cli-output-name-head.txt`: head CLI output.
- `before-cli-test.txt`: the new section of "CLI names the bed outputs by the output filename format" on the base: the format `part{physical_printer_preset}{bed_number}.gcode` is rejected and the beds are named after the input (`two_beds_bed1.bgcode`), 1 assertion fails.
- `after-ctest.txt`: head, `slic3r-app-cli-tests` and `slic3r-shared-tests` pass. The full ctest of the first head (before the runtime printer change, which touches only `ExportNameParser.cpp`) passed the other 20 suites.

The name of a configured physical printer is covered by the slic3r-shared test added in round 2 (see below). A project loaded from a 3MF without a configured printer gets a runtime stand-in printer named after the printer preset; the placeholder stays empty for it, as in 2.9.7, where a 3MF never selects a physical printer.

## Merge result (round 2)
Head 550dfd30cb merged into master 701b134337 (merge `d658ae2b65`): full build and ctest, 22/22 suites passed (`merge-result-ctest.txt`).
The new slic3r-shared test "The physical printer placeholder of the output file name is the name of the selected printer" fails on the base 330ddd5f00 (the format does not parse, `data.has_value()` is false) and passes on the head. On the base it reports `REQUIRE( data.has_value() )` with expansion `false` (`ExportNameParserTests.cpp:86`), then the CHECK fails on the resulting exception; 1 of 13 `[ResultExport]` test cases fails.
