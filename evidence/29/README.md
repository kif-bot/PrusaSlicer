# E29: pressure advance (#263, #264, #265)

Evidence for the pressure advance PR #668 of epic #29, head `14364279b3` on master `9aad4e85e6`
(round 5). The tests and ctest are from that head. The corpus is from the round 3 head `e9f80b6a68`.
The round 3 and 4 fixes change only a pressure advance of zero, which the corpus does not use (0.05).

- #263, #264: a filament whose pressure advance is set outside the slicer got
  `SET_PRESSURE_ADVANCE ADVANCE=0` (or the command of another flavour) at every tool change.
- #265: the wipe tower wrote a pressure advance command of its own, which did not match the
  flavour: `M900 K0` on Marlin 2 printers set with `M572`, and `M572 D<tool>` on RepRapFirmware,
  whose pressure advance the slicer sets with `M572 D0`.

The owner decided #264 as follows:

- The wipe tower switches pressure advance off only for a filament whose pressure advance the
  slicer manages (`enabled` or `automatic_calibration`). It uses the same flavour-aware command
  as the rest of the G-code.
- Pressure advance is set again at the next tool select.
- A `disabled` filament gets no pressure advance command.
- `enabled` with a value of 0 emits an explicit 0. On RepRapFirmware this applies only where drive 0
  is the drive of the tool (one extruder, or a single extruder multi-material printer), see round 3.

Round 1 of the review changed two things. RepRapFirmware stays on drive 0, because the slicer does
not know which drive a tool uses (follow-up #670). A change of the pressure advance mode or of the
printer vendor now slices the wipe tower again. The Klipper `EXTRUDER=` question is #671.

Round 2 of the review found that the wipe tower switched off drive 0 for every RepRapFirmware
tool. The tool select names drive 0 for every tool, on every printer (#670). Drive 0 is the right
drive only on a single extruder multi-material printer. On a multi-tool printer the wipe tower again switches off the drive of the
unloaded tool (`D<tool>`), as on master. Only the command for a filament that the slicer does not
manage goes away there.

Round 3 of the review found the same problem at the tool select. An `enabled` zero switched off
drive 0 when a tool with a drive of its own was selected, while master emitted nothing for a zero.
The tool select of such a printer now sets no zero. A positive value goes to drive 0 as before
(#670).

Round 4 of the review found that this check counted the tools of the job, so a job with the first
tool only still set the zero. It now counts the tools of the printer.

## Tests

`tests/fff_print/test_pressure_advance.cpp` has 10 test cases. Most of them run over every flavour
that has a pressure advance command.

| file | content |
|---|---|
| `tests-after.txt` | the head: all 10 cases pass (113996 assertions). The round 4 fix: with the sources of `1b0b20866d`, the new case of a job with the first tool only fails. The round 3 fix: with the `GCodeWriter.cpp` of `e9f80b6a68`, the new RepRapFirmware zero case fails. The round 2 fix: on the previous head `827cf48123`, the two RepRapFirmware drive checks fail. Round 1: on master `5119c68ae8`, 6 of the then 7 cases fail. The automatic calibration case passes on master; it guards that behaviour |
| `tests-before.txt` | the first failures on master: the wipe tower of Marlin 2 writes `M900 K0`, a command of another flavour |
| `ctest-after.txt` | full ctest of the head on master `9aad4e85e6`: 22/22 suites |

## G-code corpus

`corpus.sh` slices a 20 mm cube on a 2-tool printer with a wipe tower. Tool 1 prints the
perimeters and tool 2 the infill. It runs for each flavour (`klipper`, `marlin2`, `marlin`,
`reprapfirmware`, `prusabuddy`), with pressure advance `disabled` and `enabled` (value 0.05).
Each of those runs with multi-tool ramming off (`--no-filament-multitool-ramming`) and on
(`--filament-multitool-ramming`). Every G-code records the setting it got: `filament_multitool_ramming = 0,0` or `1,1`.

Round 2 of the review found that the printer preset already turns ramming on. So the earlier
"no-ramming" rows, which only left the option out, were really ramming rows. The corpus now sets
both explicitly.

Master is `9aad4e85e6`, built fresh. The head is `e9f80b6a68` on that master. `compare.sh` makes
the two files below.

- `corpus-summary.txt`: for each G-code, the number of added and removed lines, and the number of
  pressure advance commands on master and the head.
- `corpus.diff`: the line differences. The time stamps, ids, `M73` progress lines and G-code
  thumbnails are filtered out.

Without ramming, master and the head give identical G-code. The wipe tower writes a pressure
advance command only around ramming, so only the tool select sets pressure advance there. That
is 101 commands for `enabled` and none for `disabled`.

All changed lines in `corpus.diff` are in the ramming rows:

| lines | change | where |
|---|---|---|
| 303 | `M900 K0` removed | `disabled` for Marlin and Marlin 2 (#264). For Marlin 2 `enabled`, it is replaced by `M572 S0` (#265) |
| 101 | `M572 S0` added | Marlin 2 `enabled`: the wipe tower uses the command that sets pressure advance (#265) |
| 101 | `SET_PRESSURE_ADVANCE ADVANCE=0` removed | Klipper `disabled` (#263, #264) |
| 101 | `M572 S0` removed | Prusa Buddy `disabled` (#264) |
| 101 | `M572 D0 S0`, `M572 D1 S0` removed | RepRapFirmware `disabled` (#264): each tool's drive at its unload |

RepRapFirmware `enabled` is unchanged: the wipe tower switches off the drive of the unloaded tool,
as on master. Nothing else in the G-code changes. The `M572` lines of the printer profile's custom
G-code are not generated by this code and stay as they are.
