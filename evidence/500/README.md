# #500: Printer names that differ only in non-ASCII case are not made unique

- **before:** master `7e09135f96` (`BedExport.hpp`/`.cpp` of master) with the new tests, Linux, Release.
- **after:** branch `epic/3-500-unicode-case` at `f5e52903be` (one commit on master `7e09135f96`), Linux, Release. Incremental build on the fresh build of master `0c6aaad790` (master changed no build files since; the commit adds two source files to `src/slic3r-shared/CMakeLists.txt`, CMake reconfigured).

## Reproducer
`printer_names()` (`src/slic3r-shared/src/Slic3r/Biz/ResultExport/BedExport.cpp`) makes the names of the printers in output file names unique. The reproducer is `slic3r-shared-tests "[ResultExport]"`:

| printers (preset names) | names before | names after |
|---|---|---|
| `Étage`, `étage`, `ÉTAGE`, `Etage` | `Étage`, **`étage`**, `ÉTAGE_3`, `Etage` | `Étage`, `étage_2`, `ÉTAGE_3`, `Etage` |
| `ΠΡΙΝΤΕΡ`, `πρίντερ`, `Πριντερ` | `ΠΡΙΝΤΕΡ`, `πρίντερ`, **`Πριντερ`** | `ΠΡΙΝΤΕΡ`, `πρίντερ`, `Πριντερ_3` |

Before, only the ASCII letters were compared ignoring case (`ÉTAGE` got its suffix because of `TAGE`), so `Étage` and `étage` kept names that are the same file name on a case-insensitive file system. After, the names are compared by the simple case folding of Unicode 16.0 (`simple_case_fold()`, a table made from `CaseFolding.txt`, the same on every platform). Letters with different accents (`πρίντερ`) stay different names.

## Tests
- `before/result-export-tests.txt`: 1 of 12 test cases fails, 2 assertions: the two cases above. The new `simple_case_fold()` tests pass (the function is new).
- `after/result-export-tests.txt`: all 12 test cases pass (113 assertions).
- `after/ctest-full.txt`: full ctest, 17/18 suites passed: `slic3r-shared-tests` had one failure in `SLAObjectRequestTests.cpp:92` (`Running == Modified`), a timing-dependent test unrelated to this change (filed as #586). The test passed 10 times alone on the same build.
- `after/shared-tests-rerun.txt`: the whole `slic3r-shared-tests` suite run again on the same build: all 1029 test cases pass (17571 assertions).

Paths of the build directory are removed from the logs.
