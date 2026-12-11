# #772 review round 1: evidence

Head 5f1db5b48c (two commits on a084f3e5ca), master bed1d7bd2c. Review r1 of PR #904: APPROVE
with nits N1 to N4 (N5, the PR text, is done by the lead).

| nit | change | where |
|---|---|---|
| N1 | `sequential_clearance_shape()` chooses the generic box by `sequential_printer_has_gantry_model()`, the condition of the check (`read_extruder_slices()` is empty), not by the nozzle slice being empty | `SequentialPrint.{hpp,cpp}`, `SequentialClearance.cpp` |
| N2 | a missing generic box fails an `assert`; the release build still draws nothing rather than reading past the map; tests require the box for clearance heights -5, 0, 0.05, 0.1, 0.5, 1, 1.5, 20 and 300 mm, equal to the check's slice | `SequentialClearance.cpp`, `test_sequential_gantry_zones.cpp` |
| N3 | several tall objects (bands apart: 2 areas, their sum; overlapping: 1 area, not counted twice); line scan with the tall object printed after the probe (no conflict anywhere, 2 mm steps); clearance height changed to exactly the object height (zone recomputed, still there) and above it (recomputed, gone, empty fill), radius 20 to 30 mm (recomputed, band 20 mm deeper) | `SequentialClearanceTests.cpp`, `test_sequential_gantry_zones.cpp` |
| N4 | the plater's tall box is put on the bed (`ensure_on_bed`) and asserted 0..20 mm (bounding box) and, as the check sees it, a hull at 20 mm and none at 20.01 mm | `SequentialClearanceTests.cpp` |

Also: a table test that the shape and the check agree on which printers have a gantry model (COREONE,
MK3S, an entry matched by `printer_notes` only; MK2.5S, unknown and empty models without one).

## Results (head 5f1db5b48c)

| | result |
|---|---|
| fff_print `[SequentialPrint]` | all pass, 8280 assertions in 31 test cases (`fff-sequentialprint.txt`) |
| slic3r-shared `[SequentialClearance]` | all pass, 556 assertions in 13 test cases (`shared-sequentialclearance.txt`) |
| ctest -j4, all suites | 22 / 22 pass (`ctest.txt`) |

No GUI change in this round: the drawn zones are the same as in the main evidence (`../README.md`).
