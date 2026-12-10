# #196 Filament end G-code for unused extruders

Base = master `ebdad07e7b`. Round 1 head `ac1692c8d7` limited the filament end G-code at the end of the print to `print.extruders()`. Round 2 head `fa1219ebeb` (squashed with round 1 into `e92a84daee`, same tree) limits it to the extruders the G-code uses, the extruders of the G-code writer (multi-extruder printers, not single extruder multi material). The sections below up to "Round 2" describe round 1.

## Test
- `before-unit-test.txt`: "The filament end G-code is emitted for the used extruders only" with the base `GCode.cpp`: the unused extruder's end G-code is in the end-of-print block (`1 == 0`). The "both used" guard section passes.
- `after-unit-test.txt`: the head, 8 of 8 assertions pass.
- `after-ctest.txt`: full ctest of the round 1 code: 21/22 suites with the first version of the new test, then `fff_print_tests` 1/1 with the corrected test. The first run used the first version of the new test, which counted the strings in the whole file (the configuration dump at the end of the file and the filament end G-code at tool changes) and failed on head and base alike. The test now counts whole lines in the custom block at the end of the print; `fff_print_tests` was run again with it. The code did not change.

## Corpus
`c196.sh`: the issue's project (Original Prusa XL 5T, `single_extruder_multi_material = 0`, wipe tower on, only T0 used; saved with ASCII G-code instead of binary G-code, nothing else changed), sliced by the same build tree with the base and the head `GCode.cpp`.

`corpus-i196.diff` (base `<`, head `>`): 37358 -> 37331 lines. Every difference:
- the timestamp, the `"time"` field and the random `config_id` / material ids in the metadata block;
- lines 36350..36376 of the base are removed: the filament end G-code of the unused extruders 2..5. Extruder 2 has the issue's bed cool-down sequence (six `G4 S300` waits, 30 minutes); extruders 3..5 have the comment `; Filament-specific end gcode`.

The end G-code of the used extruder 1 (with the same cool-down) and everything before the end of the print are unchanged. 2.9.7 emits both cool-down copies too (triage comment on #196).

No wider corpus: the fleet rule of 2026-12-10 postpones corpus sweeps. The change is limited to the end-of-print block of multi-extruder prints that leave a tool unused; single-tool printers and SEMM take other branches or have one extruder.

## Round 2 (review r1 B1)
`print.extruders()` misses an extruder started by a tool change of the custom G-codes. Round 1 dropped its filament end G-code, a regression. Round 2 uses `m_writer.extruders()`: the extruders of the tool ordering (with the wipe tower extruder and the tool changes of the custom G-codes), or of the print in a sequential print. That is also the set of the `is_extruder_used` placeholder. Deliberate consequence (owner-confirmed): a support extruder that never prints, because no support is generated, gets no filament end G-code.

`t196r2.sh` builds `fff_print_tests` with the head, the round 1 and the base `GCode.cpp` and runs three test cases on each (`r2-<version>-<test>.txt`):

| test | base | round 1 | head |
|---|---|---|---|
| `multi`: unused extruder / support extruder without support / both used | fails (unused 1 == 0, support 1 == 0) | fails (support 1 == 0) | passes |
| `tc`: an extruder started by a tool change of the custom G-codes ends its filament | passes | fails | passes |
| `wt`: the extruder of the wipe tower only ends its filament | passes | passes | passes |

- `r2-ctest.txt`: full ctest of the round 2 head, 22/22.
- `corpus-i196-r1-r2.diff`: the issue's project, round 1 head vs round 2 head: only the timestamp and random metadata ids differ, so `corpus-i196.diff` (base vs round 1) is also base vs round 2.
