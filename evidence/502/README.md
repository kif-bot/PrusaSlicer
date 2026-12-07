# #502: --bed cannot select a printer whose name in output file names is another printer's preset name

- **before:** master `b378fa7629` (`BedExport.hpp`/`.cpp` of master) with the new `BedExportTests.cpp`, Linux, Release.
- **after:** branch `epic/3-502-bed-selectors` at `ba036723d3` (one commit on master `b378fa7629`), Linux, Release. Incremental build on the fresh build of master `0c6aaad790`; master changed no build files since.

## Reproducer
The defect is in `printer_names()` and `find_printer()` (`src/slic3r-shared/src/Slic3r/Biz/ResultExport/BedExport.cpp`), which give the names of the printers in output file names and find a printer for `--bed <printer name>:N` and the printer prefix of the profile and configuration options. The reproducer is `slic3r-shared-tests "[ResultExport]"`:

| printers (preset names) | names before | names after |
|---|---|---|
| `Lab, XL`, `Lab_ XL` | `Lab_ XL` (ambiguous), `Lab_ XL_2` | `Lab_ XL_1`, `Lab_ XL_2` |
| `MK4`, `MK4`, `MK4_2` | `MK4`, `MK4_2` (ambiguous), `MK4_2_3` | `MK4`, `MK4_2_2`, `MK4_2_3` |
| `Lab, XL`, `Lab_ XL`, `Lab_ XL,2` | `Lab_ XL` (ambiguous), `Lab_ XL_2`, `Lab_ XL_2_3` | `Lab_ XL_1`, `Lab_ XL_2`, `Lab_ XL_2_3` |

Before, `find_printer()` refused the names marked ambiguous: the name of one printer in output file names was the printer preset name of another, so the first printer of `Lab, XL`/`Lab_ XL` and the second `MK4` had no usable name (the preset name `Lab, XL` cannot be given to `--bed`, a comma separates its beds). After, only such a name changes: it gets the position appended again until it is neither another name nor a printer preset name. Every printer is found by its name in output file names, and every name that found a printer before finds the same printer (review round 1: `Lab_ XL_2` stays the second printer).

## Tests
- `before/bed-export-tests.txt`: 2 of 11 test cases fail, 15 assertions: the names of the cases above, `find_printer()` of each of their names, and the check that every printer of six projects with clashing names is found by its name.
- `after/bed-export-tests.txt`: all 11 test cases pass (103 assertions).
- `after/ctest-full.txt`: full ctest, 18/18 suites passed (includes the CLI tests selecting printers by `--bed`).
- `after/bed-help.txt`: the `--bed` entry of `--help`, which now says that the printers are named as loaded, before `--printer-profile` changes their presets.

Paths of the build directory are removed from the logs.
