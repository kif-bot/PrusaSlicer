# #500: Printer names that differ only in non-ASCII case are not made unique

- **before:** master `7e09135f96` (`BedExport.hpp`/`.cpp` of master) with the new tests, Linux, Release.
- **after:** branch `epic/3-500-unicode-case` at `2322c080c9` (one commit on master `7e09135f96`; the PR head `f1fe699a5f` differs from it only by a source comment and the added `resources/licenses/Unicode-License-v3.txt`, so the results hold for it), Linux, Release. Incremental build on the fresh build of master `0c6aaad790` (master changed no build files since; the commit adds two source files to `src/slic3r-shared/CMakeLists.txt`, CMake reconfigured).

## Reproducer
`printer_names()` (`src/slic3r-shared/src/Slic3r/Biz/ResultExport/BedExport.cpp`) makes the names of the printers in output file names unique. The reproducer is `slic3r-shared-tests "[ResultExport]"`:

| printers (preset names) | names before | names after |
|---|---|---|
| `Étage`, `étage`, `ÉTAGE`, `Etage` | `Étage`, **`étage`**, `ÉTAGE_3`, `Etage` | `Étage`, `étage_2`, `ÉTAGE_3`, `Etage` |
| `ΠΡΙΝΤΕΡ`, `πρίντερ`, `Πριντερ` | `ΠΡΙΝΤΕΡ`, `πρίντερ`, **`Πριντερ`** | `ΠΡΙΝΤΕΡ`, `πρίντερ`, `Πριντερ_3` |
| `Étage`, `étage`, `étage_2` | `Étage`, **`étage`**, `étage_2` | `Étage`, `étage_2_2`, `étage_2` |

Before, only the ASCII letters were compared ignoring case, so the names in bold are the same file name as an earlier one on a case-insensitive file system. After, the names are also compared by the simple case folding of Unicode 16.0 (`simple_case_fold()`, a table made from `CaseFolding.txt`, the same on every platform). Only a name that is the same as an earlier one by the folding is changed, to a name taken by no other printer and no printer preset name of another printer (review round 1: `étage_2` stays the third printer's name and selects it); the renamed printer is still found by its earlier name (`étage`). Letters with different accents (`πρίντερ`) stay different names.

## Tests
- `before/result-export-tests.txt`: 2 of 12 test cases fail, 5 assertions: the names of the cases above, and `find_printer()` of the new name `étage_2_2`. The new `simple_case_fold()` tests pass (the function is new).
- `after/result-export-tests.txt`: all 12 test cases pass (131 assertions).
- `after/ctest-full.txt`: full ctest, 18/18 suites passed.

Paths of the build directory are removed from the logs.
