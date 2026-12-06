# #82: beds of several printers

Owner decision: https://github.com/kif-bot/PrusaSlicer/issues/82#issuecomment-7452929208

Before: 5625b72439 (head of `epic/3-cli-multi-bed`, PR #470), which refused projects with objects
on the beds of more than one printer. After: head of `epic/3-cli-multi-printer`.

## Reproducer (`run.sh`)
`run.sh <cli-binary> <work-dir>` makes the models with `../make_models.py`, a two-bed MK4 project
with the CLI (`--merge` of four 200x90 mm plates), and a one-bed MK3.9 project. `make_two_printers.py`
turns the two-bed project into a project of two printers with one bed each:
- `two_printers.3mf`: Prusa MK4 0.4 (bed 1) and Prusa MK3.9 0.4 (bed 1), beds of the same size;
- `twins.3mf`: Prusa MK4 0.4 twice.

The listing after each run shows the `; printer_model` line of each G-code, i.e. which printer's
configuration sliced it.

| Scenario | before | after |
|---|---|---|
| default, `-o out/print.gcode` | refused, exit 1 | `print_Prusa MK4 0.4_bed1.gcode` (MK4), `print_Prusa MK3.9 0.4_bed1.gcode` (MK3.9) |
| two printers of the same name | refused | `print_Prusa MK4 0.4_bed1.gcode`, `print_Prusa MK4 0.4_2_bed1.gcode` |
| format `{printer_name}-{bed_number}.gcode` | refused | `Prusa MK4 0.4-1.gcode`, `Prusa MK3.9 0.4-1.gcode` (no suffix) |
| format `part{bed_number}.gcode` | refused | `part1_Prusa MK4 0.4.gcode`, `part1_Prusa MK3.9 0.4.gcode` |
| format `{printer_name}.gcode` | refused | `Prusa MK4 0.4_bed1.gcode`, `Prusa MK3.9 0.4_bed1.gcode` |
| format `job.gcode` | refused | `job_Prusa MK4 0.4_bed1.gcode`, `job_Prusa MK3.9 0.4_bed1.gcode` |
| format reading both placeholders but making one name | refused | collision before slicing, nothing written, exit 1 |
| `--bed "Prusa MK3.9 0.4:1"` | not a valid `--bed` value | `out/print.gcode` exactly, sliced for MK3.9 |
| `--bed "Prusa MK4 0.4_2:1,Prusa MK4 0.4:1"` (twins) | not a valid `--bed` value | both files, printer name and bed number |
| `--bed 1` with two printers holding objects | refused | error listing the printers, exit 1 |
| `--bed "Prusa XL 0.4:1"` / `--bed "Prusa MK4 0.4:2"` | not a valid `--bed` value | unknown printer / missing bed error, exit 1 |

| before (5625b72439) | after |
|---|---|
| ![before](before/cli-transcript.png) | ![after](after/cli-transcript.png) |

## Tests
- `before/cli-tests.txt`: the new CLI tests built against 5625b72439 (test sources only; the `--bed`
  selection tests use the new `BedSelection` type and are left out there). 7 assertions fail: the
  two-printer naming and format cases (the project is refused) and the command line option
  applied to a printer that is not the first one (the name came from that printer's own format,
  `two_printers_0.2mm_PLA_MK2S_2h10m.gcode` instead of `part.gcode`).
  These are the test sources of the first version of the PR; the review round 1 tests (only the
  output filename format reaches every printer, commas, a name in output file names that is
  another printer's preset name, FFF and SLA printers in one project) were added later.
- `after/cli-tests.txt`, `after/launcher-tests.txt`, `after/shared-tests.txt`: the CLI suite, the
  launcher suite (`--bed` parsing) and the `[ResultExport]` tests (printer names, lookup, suffix)
  pass on the head after review round 1. The CLI tests pick two printers of the bundle with beds of
  the same size, so the printer names in `after/cli-tests.txt` can differ between runs.
- `after/ctest-summary.txt`: full ctest on the new head.

Absolute paths of the build machine are replaced by repo-relative paths in the test outputs.
