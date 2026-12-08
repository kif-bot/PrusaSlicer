# #129: the last tool is not retracted as a parked tool

Evidence for the PR of #129 (epic #14), head `1e120bdcdf` on master `9aad4e85e6` (review round 3;
round 1 was `3b1d567bec`, round 2 `6d399ab117`). The owner chose option A: on a printer with several tools, which is not a
single extruder multi-material printer, the last tool ends the print retracted as the parked tools.

The head ends the print with the retraction and wipe of a tool change
(`retract_and_wipe(..., Retraction::EndOfPrint)`, the tool-change length and wipe without the restart extra), as when a tool is parked at a tool
change. So the last tool reaches the parking length of its filament (`retract_length_toolchange`),
also when that is shorter than the travel retraction. For absolute E, the E reset is the last
command before the end G-code, which therefore starts at E0 (on the flavours that write the E reset;
Mach3, MakerWare and Sailfish do not, as before). The print does not restart the last tool, so no
extra length on restart is kept for it (`Retraction::EndOfPrint`): the extra length of a tool change
may be negative (#688), and a job with one tool does not depend on it. The tools of the printer count
(`hw_config().tool_count`), not those of the job.

## Tests

`tests/fff_print/test_multi.cpp`. The printer end G-code starts with a marker; the filament end
G-code is empty. The checker tracks the retraction of each tool (`T<n>` lines) up to the marker and
the tools that extruded while moving. Travel retraction 1 mm, parking retraction 10 mm, no wipe
tower.
- "The last tool of a multi-tool printer ends retracted as a parked tool":
  - both tools print: both did print, and the last tool is retracted by 10 mm;
  - only the first tool prints: only T0 printed, it is last and retracted by 10 mm;
  - the filaments set different parking lengths (filament overrides, generated: 10 and 3 mm, then
    0.5 and 0 mm): the last tool is retracted by the length of its filament. In both runs the last
    tool was T1 (3 mm and 0 mm), the second shorter than the 1 mm travel retraction;
  - no negative extra length on restart: a job with T0 only, an extra length on restart of a tool
    change of -0.1 mm, and an end G-code that reports a further 2 mm retraction
    (`{e_retracted[current_extruder] = e_retracted[current_extruder] + 2}`). The slice succeeds,
    the last tool is retracted by 10 mm and the end G-code sees an extra length of 0;
  - absolute E: the last tool is retracted by 10 mm and the end G-code starts at E0.
- "A printer with one extruder ends with the normal retraction": one tool, and a single extruder
  multi-material printer: 1 mm.

| file | content |
|---|---|
| `tests-master.txt` | master `9aad4e85e6` with the round 2 tests (without the negative extra length section): every section of the multi-tool case fails with 1 mm at the end (5 of 16 assertions). The one-extruder case passes |
| `tests-r2head.txt` | the round 2 head `6d399ab117` with the new tests: the negative extra length section fails, the slice throws (`Slicing exception`), as the end G-code reports a retraction while the negative extra length is kept |
| `tests-head.txt` | the head: `[Multi]` passes (1827 assertions in 16 test cases); the multi-tool case with every assertion (`-s`, filtered to the checks); the full ctest: 22/22 suites |

The round 1 head would fail the 0 mm section (it retracted by the travel 1 mm first, and the tool
change retraction does not shorten it) and the absolute E section (its extra retraction came after
the E reset).

## G-code corpus

`corpus.sh <build-dir> <out-dir>` slices a 20 mm cube on the Prusa XL 2T with both tools (without and
with a wipe tower) and with the first tool only, and on the Prusa MK4 (one extruder). The output
directory must not exist. The CLI has no option for a filament override, so the shorter parking
length is covered by the tests only. The XL profiles use relative E, and an absolute-E XL run is
refused by the profile (`G92 E0` in the before-layer G-code), so absolute E is also covered by the
tests only.

`endretract.py` gives, at the `;TYPE:Custom` tag that starts the end G-code (the last such tag of the
file), the active tool, the retraction of each tool and the E mode. `endretract.txt`:

| G-code | master: last tool T0 | head: T0 | parked T1 |
|---|---|---|---|
| XL 2T, both tools | 0.8 mm | 20 mm | 20 mm |
| XL 2T, both tools, wipe tower | 0.8 mm | 20 mm | 20 mm |
| XL 2T, first tool only | 0.8 mm | 20 mm | (not used) |
| MK4 | 0.7 mm | 0.7 mm | (one tool) |

The head corpus is identical (after the filtering below) to the round 2 head: the XL filaments have
no extra length on restart. `compare.sh <master-dir> <head-dir>` checks that both directories hold
the same non-empty G-codes (exit 2 otherwise) and writes `corpus-summary.txt` and `corpus.diff`, the line
differences after filtering the time stamps, ids, `M73` progress lines and thumbnails:
- XL with a wipe: the end retraction is the tool-change one. The retraction before the wipe is 80 %
  of 20 mm (`G1 E-16`, was `G1 E-.64`), and the wipe moves are longer and retract more, as the wipe
  of a tool change. Both tools: the wipe gives 4 mm (`E-2.03137`, `E-1.9624`, was `E-.15377`) and
  ends the 20 mm. First tool only: the wipe path is short, so a stationary rest follows
  (`G1 E-3.88759`, was `E-.04759`);
- XL with the wipe tower: no wipe at the end; `G1 E-.8` becomes `G1 E-20`;
- the estimated time of the first G-code grows by 1 s in silent mode;
- the MK4 G-code is identical.

Not verified: a print on a printer. The PR has the `needs-print-test` label.
