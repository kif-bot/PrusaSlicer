# #502: --bed cannot select a printer whose name in output file names is another printer's preset name

- **before:** master `b378fa7629` (`BedExport.hpp`/`.cpp` of master) with the new `BedExportTests.cpp`, Linux, Release.
- **after:** branch `epic/3-502-bed-selectors` at `28bf996352` (one commit on master `b378fa7629`), Linux, Release. Incremental build on the fresh build of master `0c6aaad790`; master changed no build files since.

## Reproducer
The defect is in `printer_names()` and `find_printer()` (`src/slic3r-shared/src/Slic3r/Biz/ResultExport/BedExport.cpp`), which give the names of the printers in output file names and find a printer for `--bed <printer name>:N` and the printer prefix of the profile and configuration options. The reproducer is `slic3r-shared-tests "[ResultExport]"`:

| printers (preset names) | names before | names after |
|---|---|---|
| `Lab, XL`, `Lab_ XL` | `Lab_ XL`, `Lab_ XL_2` | `Lab_ XL_1`, `Lab_ XL` |
| `MK4`, `MK4`, `MK4_2` | `MK4`, `MK4_2`, `MK4_2_3` | `MK4`, `MK4_2_2`, `MK4_2` |

Before, `find_printer()` refused `Lab_ XL` and `MK4_2` as ambiguous: the name of one printer in output file names was the printer preset name of another, so the first printer of `Lab, XL`/`Lab_ XL` and the second `MK4` had no usable name (the preset name `Lab, XL` cannot be given to `--bed`, a comma separates its beds). After, a name made by replaced characters or an appended position is never another printer's preset name, and every printer is found by its name in output file names.

## Tests
- `before/bed-export-tests.txt`: 2 of 11 test cases fail, 12 assertions: the names of the cases above, `find_printer()` of each of their names, and the new check that every printer of six projects with clashing names is found by its name.
- `after/bed-export-tests.txt`: all 11 test cases pass (95 assertions).
- `after/ctest-full.txt`: full ctest, 18/18 suites passed (includes the CLI tests selecting printers by `--bed`).

Paths of the build directory are removed from the logs.
