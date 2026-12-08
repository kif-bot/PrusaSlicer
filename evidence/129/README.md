# #129: the last tool is not retracted as a parked tool

Evidence for the PR of #129 (epic #14), head `3b1d567bec` on master `9aad4e85e6`. The owner chose
option A: on a printer with several tools, which is not a single extruder multi-material printer,
the last tool ends the print retracted by its retraction when the tool is disabled
(`retract_length_toolchange`), as the parked tools.

## Tests

`tests/fff_print/test_multi.cpp`:
- "The last tool of a multi-tool printer ends retracted as a parked tool": a two-tool printer
  with a 1 mm retraction and 10 mm when the tool is disabled, with both tools printing or the first
  one only. It must end retracted by 10 mm.
- "A printer with one extruder ends with the normal retraction": one tool, and a single extruder
  multi-material printer. Both must end retracted by 1 mm.

| file | content |
|---|---|
| `tests-master.txt` | master `9aad4e85e6` with the new tests: both sections of the multi-tool case fail (`1.0 == Approx(10.0)`). The one-extruder case passes; it guards that behaviour |
| `tests-head.txt` | the head: all `[Multi]` cases pass (1806 assertions in 16 test cases), then the full ctest: 22/22 suites |

## G-code corpus

`corpus.sh <build-dir> <out-dir>` slices a 20 mm cube:
- on the Prusa XL 2T with both tools, without and with a wipe tower;
- on the Prusa XL 2T with the first tool only;
- on the Prusa XL 2T with the first tool only and `--retract-length-toolchange 20`. The filament
  profile already sets 20 mm, so this row equals the previous one;
- on the Prusa MK4 (one extruder).

`endretract.py` gives the length each tool is retracted by at the end of the print, before the end
G-code of the filaments and the printer. Its output for master and the head is `endretract.txt`:

| G-code | master: last tool T0 | head: T0 | parked T1 |
|---|---|---|---|
| XL 2T, both tools | 0.8 mm | 20 mm | 20 mm |
| XL 2T, both tools, wipe tower | 0.8 mm | 20 mm | 20 mm |
| XL 2T, first tool only | 0.8 mm | 20 mm | (not used) |
| MK4 | 0.7 mm | 0.7 mm | (one tool) |

`corpus-summary.txt` and `corpus.diff` give the line differences between master and the head. The
time stamps, ids, `M73` progress lines and thumbnails are filtered out:
- each XL G-code gets one line, `G1 E-19.2 F2100`, after the normal end retraction (`G1 E-.8`);
- the estimated time of the first G-code grows by 1 s in silent mode;
- the MK4 G-code is identical.
