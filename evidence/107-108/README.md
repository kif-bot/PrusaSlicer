# #107, #108: 2.x values without a 3.0 equivalent, on master

Revision: master `f6d639ba77` (Release build of the CLI). Input: the test fixture `src/slic3r-shared/test/data/legacy_2_9_7_mk4s_e2e.ini`, a 2.9.7 MK4S configuration. Command: `sh run.sh <slic3r-app-launcher>` next to the fixture, which writes `out.txt`. A log line about a missing bed model (the run's resource path) is removed.

- #107 `avoid_crossing_perimeters_max_detour = 20%`: imported as 0 (no limit), and the import report says so with the original value (owner decision Q3 of E08: no percent mode in 3.0).
- #108 `filament_load_time = 7`, `filament_unload_time = 3.5`: imported as `filament_change_time = 10.5` (the longest load time plus the longest unload time), and the report lists both (owner decision Q4).

The same handling is covered by the tests `[cli][legacy_config]` (CLILegacyConfigTests.cpp) and the legacy config import tests.
