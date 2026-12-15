# #952: Fix check (malformed paintings and transformations in a 3MF)

This check covers the branch `fix/952-3mf-malformed-data`, which has two commits:

- `856029a63f` adds the tests alone.
- `916c21abe3` adds the fix.

It answers three questions:

- Do the new tests fail on the master code and pass with the fix?
- Does the full test suite still pass?
- Do the `evidence/952` CLI cases now load, save and slice without an abort?

Every model is a tiny generated file (`scripts/gen952.py`). No reporter file is used.

## Build

- One build tree (Release, `results/build_type.txt`) in one job (`scripts/job_952fix.sh`), from master `13bca4a641` plus the files in `scripts/files952.txt`. The job image has no git, so the two states were copied in as file sets.
  - **base:** the master version of each source, plus the test file of the tests commit. The hashes in `results/base_files.sha256` match the git blobs of `856029a63f`.
  - **fix:** the files of `916c21abe3` (`results/fix_files.sha256`).
- Each `put` copied the files and touched them, so the build really recompiled them.
  - base built the `slic3r-shared-tests` target.
  - fix built everything: 548 compile steps (`results/compiled_units.txt`).
- Launcher of the fix build: `results/launcher.sha256`.

## New tests: base against fix

Each of the 7 new test cases ran alone through `scripts/bounded.py`, with a 600 s limit and an 8 GB address-space cap. The test names are in `scripts/tests952.txt`; the tables are `results/base_tests.tsv` and `results/fix_tests.tsv`.

| Test case | base | fix |
|-----------|------|-----|
| t1 A malformed painting string of a triangle is not loaded | SIGABRT, `TriangleSelector.cpp:50` | passed (28 assertions) |
| t2 A valid painting string of a triangle is loaded with its states | passed | passed (16) |
| t3 The painting of a triangle given out of order is not loaded | SIGABRT, `FacetsAnnotation.cpp:101` | passed (5) |
| t4 3MF with a malformed painting is loaded without the painting | SIGABRT, `TriangleSelector.cpp:50` | passed (137) |
| t5 3MF with a valid painting is loaded with the painting | passed | passed (20) |
| t6 3MF with a transformation that is not finite or is singular loads and saves | SIGABRT, `Model3mf.cpp:1450` | passed (224) |
| t7 3MF store refuses a transformation that is not finite or is singular | SIGABRT, `Model3mf.cpp:1450` | passed (18) |

- t2 and t5 are the valid controls.
- A test binary stops at its first abort, so a base row names only the first site it reached.
- Every run took under 0.5 s, with a peak RSS of at most 105 MB.

## Full test suite

The table for this section is `results/ctest_summary.txt`.

- `ctest -j4 --timeout 1800` on the fix build: 20 of 22 suites passed.
- `slic3r-shared-tests` and `slic3r-app-cli-tests` hit the 1800 s timeout. During the run the build server was overloaded: load average 165–195 on 32 CPUs, and other jobs were killed by systemd-oomd. Both suites have needed more than 1800 s under load before.
- The two suites were run again from the same build tree, without a build, by `scripts/job_952ct.sh` (`results/ctest_rerun.txt`). The launcher hash is the same as in the fix build.
  - **Attempt 1** (`ctest -j2`): systemd-oomd killed it after 38 min, for memory pressure on the whole server, before either suite finished.
  - **Attempt 2** (`ctest -j1`): `slic3r-app-cli-tests` **passed** in 1288 s. Then the job was OOM-killed while `slic3r-shared-tests` ran; the job's memory peak was 7.9 GB.
- **Confirmed: 21 of 22 suites pass.** `slic3r-shared-tests` has not finished on this build. Its 7 new cases pass when run alone (above). The rest of the suite still needs a run on a server with free memory.

## CLI cases

The `evidence/952` cases were rerun on the fix launcher, using the same profiles and the same `save` / `slice` modes. Each run was bounded by `scripts/bounded.py` at 120 s and 8 GB.

Two cases are new (`gen952.py --fix-cases`):
- **T_comp_nan:** a `nan` component transform next to a valid component.
- **LT_nan:** a 2.x-style 3MF with a `nan` item transform.

The table is `results/cli_cases.tsv`. The master column there comes from `evidence/952/results/summary.jsonl`.

| Case | master save / slice | fix save / slice |
|------|---------------------|------------------|
| L_ok_4, N_ok_4, T_ok, E_empty (controls) | exit 0 / exit 0 | exit 0 / exit 0; the G-code has the same size as on master |
| L_trunc_C, N_trunc_C | SIGABRT / SIGABRT | exit 0 / exit 0 |
| L_hex_Z, L_hex_c, N_hex_c | SIGABRT / SIGABRT | exit 0 / exit 0 |
| N_order_10 | SIGABRT / SIGABRT | exit 0 / exit 0 |
| L_split_1 | exit 0 / SIGSEGV | exit 0 / exit 0 |
| L_wide_FFEC, N_tri_99 | exit 0 / exit 0 | exit 0 / exit 0; same G-code size as on master |
| T_nan | SIGABRT / SIGABRT | exit 0 / exit 0 |
| T_zero, T_flat | exit 1 (empty project) / exit 1 | exit 0 / exit 0 |
| T_comp_nan, LT_nan | not run | exit 0 / exit 0 |

Notes:
- **None of the 36 runs aborts, crashes or times out.** They took 1.5–9.1 s, with a peak RSS of 0.81–1.02 GB (`results/runs.jsonl`).
- **Controls:** master's job recorded only the G-code size, and every control has the same size as on master. The fix job also records a hash of each G-code without its time and version lines, for later comparisons.
- **Painting cases:** the malformed painting is dropped, and the object slices unpainted. Its G-code is larger than the control of its family by exactly 2 bytes for each extra character in the case name, and the case name appears in the G-code.
  - The 2.x reader logs "Painting of object … has malformed data at triangle 0, it was not loaded".
  - The 3.0 reader records `facets_dividing_data_issue` in the load result. The CLI does not print load issues.
- **T_nan, T_zero, T_flat, T_comp_nan:** the invalid transform is replaced by the identity, and `model_item_invalid_transformation` / `model_component_invalid_transformation` is recorded.
  - T_zero and T_flat therefore now load an object, where master dropped the zero-scale item later in the load and saw an empty project.
- **LT_nan:** the 2.x reader logs "An instance has a transformation which is not finite or is singular, it was not used".

## Reproduce

Run from the root of a 3.0 tree at `916c21abe3`, with the build directory at `/build`. Place this folder's `scripts/` at `e33/scripts/`, and the two file sets at `e33/base952/` and `e33/fix952/`, as the header of `job_952fix.sh` describes:

```
bash e33/scripts/job_952fix.sh
bash e33/scripts/job_952ct.sh    # the two suites again, without a build
python3 -B e33/scripts/ev952fix.py e33/out952fix <evidence/952/results> <results>
```
