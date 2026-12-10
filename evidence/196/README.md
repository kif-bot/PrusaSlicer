# #196 Filament end G-code for unused extruders

Base = master `ebdad07e7b`, head `ac1692c8d7`. The fix processes the filament end G-code at the end of the print only for the extruders in `print.extruders()` (multi-extruder printers, not single extruder multi material).

## Test
- `before-unit-test.txt`: "The filament end G-code is emitted for the used extruders only" with the base `GCode.cpp`: the unused extruder's end G-code is in the end-of-print block (`1 == 0`). The "both used" guard section passes.
- `after-unit-test.txt`: the head, 8 of 8 assertions pass.
- `after-ctest.txt`: full ctest of the head code, 22/22 suites. The first run used the first version of the new test, which counted the strings in the whole file (the configuration dump at the end of the file and the filament end G-code at tool changes) and failed on head and base alike. The test now counts whole lines in the custom block at the end of the print; `fff_print_tests` was run again with it. The code did not change.

## Corpus
`c196.sh`: the issue's project (Original Prusa XL 5T, `single_extruder_multi_material = 0`, wipe tower on, only T0 used; saved with ASCII G-code instead of binary G-code, nothing else changed), sliced by the same build tree with the base and the head `GCode.cpp`.

`corpus-i196.diff` (base `<`, head `>`): 37358 -> 37331 lines. Every difference:
- the timestamp, the `"time"` field and the random `config_id` / material ids in the metadata block;
- lines 36350..36376 of the base are removed: the filament end G-code of the unused extruders 2..5. Extruder 2 has the issue's bed cool-down sequence (six `G4 S300` waits, 30 minutes); extruders 3..5 have the comment `; Filament-specific end gcode`.

The end G-code of the used extruder 1 (with the same cool-down) and everything before the end of the print are unchanged. 2.9.7 emits both cool-down copies too (triage comment on #196).

No wider corpus: the fleet rule of 2026-12-10 postpones corpus sweeps. The change is limited to the end-of-print block of multi-extruder prints that leave a tool unused; single-tool printers and SEMM take other branches or have one extruder.
