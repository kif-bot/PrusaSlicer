# #224 policy: build of the branch merged with master

Branch `epic/24-224-sanity-warnings` at 622adf4ec6: master 3eb457e631 merged into the reviewed
branch (6ad6b8aade, then dba718b539 with master 9a6959b2f5). Merge base with master: 3eb457e631.
The merge had no conflicts. Master brought, among others, a `Print.cpp` change of the brim
(`Print::brim_extruder()`); the checks of this branch in `Print::validate()` do not use it.

Release build of 622adf4ec6, `scripts/job.sh` (incremental build, the changed files touched first):

| run | result |
|---|---|
| `fff_print_tests "[Print]"` (the #224 tests, the #224 part 4 test) | 127/127 assertions, 9 test cases |
| `fff_print_tests "[ConfigValidation]"` | 131/131 |
| `slic3r-app-cli-tests "[config_validation]"` | 56/56 |
| `fff_print_tests -# "[#test_multi]"` | 1934/1934 |
| `fff_print_tests -# "[#test_skirt_brim]"` | 143/143 |
| full `ctest -j4` (`tests/ctest.log`) | 21/22: `slic3r-shared-tests` failed one assertion, see below |
| rerun of `slic3r-shared-tests` (`tests/rerun-shared-ctest.log`) | passed |

The failed assertion: "Discovery stops a script at its limits and the scan goes on"
(`GCodePostProcessorTests.cpp`), the plugin that allocates without end stopped at the time limit of
0.5 s before it reached the memory limit of 16 MiB, under the load of the parallel suites. This
branch does not touch the Lua plugin code. The test case alone (`tests/rerun-lua-case.txt`, 30/30)
and the whole suite rerun passed.
