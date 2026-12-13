# #277: memory surge with many tools, the wipe tower and height ranges

Upstream: `prusa3d/PrusaSlicer#16388`. Base: 3.0 master `53f5702a5a`. Fix: `WipeTower: Read the wiping volumes matrix
only within its size` (`GCode/WipeTower.cpp`, `WipeTower::extract_wipe_volumes()`, and a test in
`tests/fff_print/test_multi.cpp`).

All runs: the 3.0 command line, the bundled CORE One INDX 8T profile (8 tools; its wipe tower is off by default, the
runs give `--wipe-tower`) with generated models of ten 2 mm height ranges on 6 and 7 tools (`ranges_6.3mf`,
`ranges_7.3mf`, the models of the E32 triage), Release build, 8 CPUs, a 10 GB memory limit. A run is killed above
3 GB resident; a normal run peaks at about 1.04 GB.

## Diagnosis (`results/diag/`, `scripts/diag*.sh`, `scripts/diag-src/`)

The E32 triage blamed the voxel walk of the conflict checker (`line_rasterization()` in `GCode/ConflictChecker.cpp`).
The diagnostic builds of master show that the walk ends and that the cause is earlier.

- `scripts/raster_sim.py` ports master's walk to Python: it visits at most |Δi| + |Δj| + 1 voxels; random and edge
  case lines found none which does not end.
- `diag.sh`, `diag2.sh`, `diag3.sh`: master with a logging conflict checker (long lines, negative coordinates, walk
  overruns; line and voxel counts per layer). The surging runs have a wipe tower of a huge depth: the fake wipe tower
  paths of the conflict check (`getFakeExtrusionPathsFromWipeTower()`: the border and parallel lines every 3 mm)
  become tens of thousands of lines per layer, whose voxels fill the memory (or whose coordinates overflow `int`).
  The counts: diag 3 surges in 80 runs, diag2 0 in 8, diag3 7 in 60.
- `diag4.sh` (`diag-src/WipeTower.diag.patch`, `Print.diag.patch`): logs the tool change planning. The volume to
  purge at a tool change comes from `WipeTower::extract_wipe_volumes()`, which slices `wiping_volumes_matrix` row by
  row with the tool count of the printer (`material_slot_count()`, 8) as the stride. The matrix of the defaults has
  25 values (5 tools): from row 3 on, the rows are read past the end of the vector. Without single extruder multi
  material only the 25 real values are zeroed, so the memory read there survives
  `max(…, filament_minimal_purge_on_wipe_tower)` and becomes the purging volume.
  `diag4-matrix-vs-surge.txt`: 29 of 60 runs read a value above 10 mm³ (the minimal purge of the profile), and all
  6 surges are among them. Moderate values (10⁴–10¹⁵) usually give the surge; huge ones (10²⁰ and more) mostly do not (run r6-28 surged at
  3.7e31), and all of them are read past the end. `diag4-r6-3.txt`, `diag4-r6-10.txt`, `diag4-r7-17.txt`: surging runs (first layer
  tower depths of 15220, 184045 and 1037 mm); `diag4-r6-1-normal.txt`: a normal run (depth 2.975 mm).
- Why the tool count and the matrix differ: since `da303e2046` (the nozzle diameter and the tool count from the
  hardware configuration of the printer) the stride is the tool count of the printer, before it was
  `sqrt(matrix size)`. The desktop app resizes the matrix to the tool count
  (`Slic3r/Biz/ProjectSettingsInteractor.cpp`) only when the user opens and confirms the Purging volumes dialog;
  nothing else resizes it, so a desktop project with more tools than the default 25 values reads past the end too.
  The command line never resizes it (review round 1, F2). The XL 2T (2 tools) and the 5 tool
  printers read within the 25 values.

## The fix

`extract_wipe_volumes()` reads the matrix with its own size (the largest square of its values, so a size which is
not a square is read only within its square). The pairs of tools outside of it get the values the desktop app fills
in when it resizes the matrix: nothing on the diagonal, `multimaterial_purging` × `filament_purge_multiplier` of
the new tool elsewhere; for single extruder multi material only, as before (other printers use only the minimal
purge). Then the defaults of single extruder multi material without a custom matrix and the minimal purge, as
before. A warning is logged when the size does not match the tool count (`SPDLOG_WARN`: libslic3r logs with spdlog).
No other code reads the matrix: `Print::generate_wipe_tower_data()` and the wipe tower use the result of
`extract_wipe_volumes()`.

## Tests (`results/tests/`)

`[WipeTower]` of `fff_print_tests`, the new test case "The wipe volumes are read only within the size of the wiping
volumes matrix": an 8 tool configuration with distinct values per pair, filament and printer.

| section | master | head |
|---|---|---|
| a 25 value matrix: SEMM with and without a custom matrix, no SEMM with and without | fails | passes |
| a larger (9×9) matrix | fails | passes |
| a 27 value matrix (not a square) | fails | passes |
| an 8×8 matrix: used as it is | passes | passes |

- Master: the test with master's `WipeTower.cpp`, run three times: 171, 172, 172 failed assertions
  (`tests-master-{1,2,3}.txt`). The SEMM sections fail by values on every run: the rows read with the wrong stride
  are within the vector. The sections without SEMM fail only where the memory read past the end exceeds the minimal
  purge (7 assertions in run 1), so they can pass by chance on master. An AddressSanitizer build would report that read as a heap buffer
  overflow on every run; no such build was run (review round 1, F1).
- Head: all pass (`tests-head.txt`). Full `ctest -j4`: 22/22 (`ctest.txt`).
- `status-master-tests.txt` is the first build. Its launcher and ctest are not used: the build tree still held
  objects of the diagnostic `Print.cpp` and `ConflictChecker.cpp` (the restored sources had older times than their
  objects), which do not change `extract_wipe_volumes()`. `status-head.txt` is the clean rebuild (no object with
  the diagnostic strings), which gave the head tests, the ctest, the head runs and the corpus.

## Reproduction (`results/repro/`, `scripts/repro.sh`, `scripts/repro2.sh`, `scripts/gc277.py`)

INDX 8T + `--wipe-tower` + `ranges_6.3mf` / `ranges_7.3mf`, 25 runs each per binary (50 per binary).
`gc277.py` reads each G-code: a hash without the time and the random ids of the metadata (the only lines which
differ between two runs of the same input), the tool changes, the volume extruded in the wipe part of each tool
change on the tower (mm³), the extent of the wipe tower extrusions.

| | master | head |
|---|---|---|
| runs killed above 3 GB (surge) | 2 / 50 (r6-4 reached 3.63 GB in 23 s, r6-13 in 4 s) | 0 / 50 |
| peak resident set (min / median / max) | 1.04 / 1.04 / 3.63 GB | 1.04 / 1.04 / 1.07 GB |
| G-code: wipe tower extrusions spanning 2.95 × 10⁹ mm in Y | 13 of 48 G-codes | 0 |
| first layer depth of the tower | 29.59 mm, once 729.71 mm (r7-19) | 29.59 mm in every run |
| wipe volume per tool change | 0.6 mm³, once 6837 mm³ (r7-19) | 0.6 mm³ in every run |
| G-code hashes | not compared (the first version of `gc277.py` hashed the time too) | one per model (25/25 identical) |
| matrix size warning | – | logged once per run |

The wipe on the tower is small on the INDX: its purge station purges in the tool change G-code, the tower gets the
rest of the minimal purge. The master runs are from `repro.sh` (the master launcher of `53f5702a5a`, without
diagnostics); the head runs are from `repro2.sh` (the clean rebuild).

## Corpus (`results/corpus/`)

Master vs head, G-code compared by the hash above:

| case | result |
|---|---|
| XL 2T (25 value matrix for 2 tools: read within it), `two_tools.3mf` | identical |
| XL 5T, `five_tools.3mf` | identical |
| MMU3 (SEMM, 5 tools), `five_tools.3mf`, wipe tower | identical |
| INDX 8T without the wipe tower | identical |
| INDX 8T with the wipe tower (25 value matrix) | different, as intended: master has wipe tower extrusions spanning 2.95 × 10⁹ mm in Y |

Not checked: an INDX with an 8×8 matrix and an MMU3 with a custom matrix from the command line. The command line
cannot set the project settings: `--load` of a saved configuration with the matrix changed is ignored when the
profiles are given (`c-*-A`: the G-code has the 25 values of the defaults), and refused without them for a 2.x 3MF
(`c-*-B`). The unit test covers an 8×8 matrix.

## Not done

- The command line still does not resize the matrix to the tool count (follow-up).
- No AddressSanitizer build.
