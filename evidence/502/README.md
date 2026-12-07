# #502: --bed cannot select a printer whose name in output file names is another printer's preset name

- **before:** master `b378fa7629` (`BedExport.hpp`/`.cpp` of master) with the new `BedExportTests.cpp`, Linux, Release.
- **after:** branch `epic/3-502-bed-selectors` at `f71695aeb5` (one commit on master `b378fa7629`), Linux, Release. Incremental build on the fresh build of master `0c6aaad790`; master changed no build files since.

## Reproducer
The defect is in `find_printer()` (`src/slic3r-shared/src/Slic3r/Biz/ResultExport/BedExport.cpp`), which finds a printer for `--bed <printer name>:N` and the printer prefix of the profile and configuration options, by its name in output file names (`printer_names()`) first, then by its printer preset name. The reproducer is `slic3r-shared-tests "[ResultExport]"`:

| printers (preset names) | names in output file names (unchanged) | name refused before, selects after |
|---|---|---|
| `Lab, XL`, `Lab_ XL` | `Lab_ XL`, `Lab_ XL_2` | `Lab_ XL`: the first printer |
| `MK4`, `MK4`, `MK4_2` | `MK4`, `MK4_2`, `MK4_2_3` | `MK4_2`: the second printer |

Before, `find_printer()` refused a name in output file names that is the printer preset name of another printer as ambiguous, so the first printer of `Lab, XL`/`Lab_ XL` and the second `MK4` could not be selected by name at all (the preset name `Lab, XL` cannot be given to `--bed`, a comma separates its beds). After, the name in output file names takes precedence; these names are unique, so every printer is found by its name. The names do not change, so the output file names, the names recognised as printer prefixes and every name that found a printer before stay as they were; the other printer is found by its own name (`Lab_ XL_2`, `MK4_2_3`).

## Tests
- `before/bed-export-tests.txt`: 1 of 11 test cases fails, 8 assertions: `find_printer()` of the names above, and the check that every printer of seven projects with clashing names is found by its name in output file names.
- `after/bed-export-tests.txt`: all 11 test cases pass (95 assertions).
- `after/ctest-full.txt`: full ctest, 18/18 suites passed (includes the CLI tests selecting printers by `--bed`).
- `after/bed-help.txt`: the `--bed` entry of `--help`: the name in output file names takes precedence; the printers are named as loaded, before `--printer-profile` changes their presets.

Paths of the build directory are removed from the logs.
