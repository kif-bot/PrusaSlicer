# #952: Release-mode ASSERT aborts on import (Phase A check)

This check asks which release-mode `ASSERT`s a malformed 3MF reaches in the 3.0 CLI. Every input is a tiny generated file (`scripts/gen952.py`). No reporter file is used.

## Build

- Source: master `3eb457e631`, Release (`results/build_type.txt`). Only the launcher was rebuilt.
- The cached build tree had last been built with the job-only instrumentation of `evidence/279`. The launcher in the cache before this job had hash `2d98422f…` (`results/launcher_before.sha256`), the same as `evidence/279/results/launcher.sha256`.
- The job touched the sources in `scripts/touch952.txt` before building, so the build really recompiled them: 289 compile steps (`results/compiled_units.txt`).
- The launcher used here has hash `cc8dfeade9d7e63d9b8ade4b21281381780a09e602b62faed8121f8d1906b1a7` (`results/launcher.sha256`). This differs from the `evidence/279` launcher, and it contains no instrumentation symbol (`results/instrumentation_symbols.txt` = 0). The backtrace job used the same binary (`results/launcher_backtrace_job.sha256`).
- Baseline tests on this build: `slic3r-domain-tests` and `slic3r-shared-tests` pass (`results/ctest_summary.txt`).

## Method

- Each model is one tetrahedron. Each case runs twice, through `scripts/bounded.py` with 120 s and an 8 GB address-space cap. Both runs use the MK3S profiles and `--dont-arrange`:
  - **save:** `--export-3mf` (load, then the 3MF writer);
  - **slice:** `-g` (load into the scene, then slice).
- Every run finished in 0.6–2.7 s with a peak RSS of 0.82–1.03 GB (`results/runs.jsonl`).
- `results/summary.jsonl` holds per run: the exit status, the ASSERT site and expression, the first stack frames (function names only) and the last CLI messages. It was produced by `scripts/sum952.py` from the run logs; the raw logs are not published. The summary step inside `job_952.sh` used an earlier version of `sum952.py`, and this file was regenerated from the same logs with the final version.
- The job image has no debugger (`results/tools_job_image.txt`). The one segmentation fault was therefore placed by a second, separate job (`scripts/job_952g.sh`). It preloads `scripts/segv/segv_bt.c`, which prints the faulting thread's backtrace, and resolves the frames with `addr2line` (`results/backtrace_L_split_1_slice.txt`).

## Inputs and results

Inputs:
- **L_\*:** a 2.x-style 3MF (loaded by the legacy reader), with a painting string in `slic3rpe:mmu_segmentation` of triangle 0.
- **N_\*:** a 3.0-style 3MF with `Metadata/Slic3r_facets_annotation.json`.
- **T_\*:** a plain 3MF; the transform is on the build item.
- **E_empty:** a plain 3MF with an object that has no triangles, referenced by a build item, next to a valid object.

| Case | Input | save | slice |
|------|-------|------|-------|
| L_ok_4, N_ok_4, T_ok | valid controls | exit 0 | exit 0 |
| L_trunc_C, N_trunc_C | painting `"C"` (the leaf needs a second nibble) | **SIGABRT** `TriangleSelector.cpp:50` on load | same |
| L_hex_Z, L_hex_c, N_hex_c | `"Z"`, lowercase `"c"` | **SIGABRT** `FacetsAnnotation.cpp:113` on load | same |
| N_order_10 | facets for triangle 1, then 0 | **SIGABRT** `FacetsAnnotation.cpp:101` on load | same |
| L_wide_FFEC | `"FFEC"` (encoded state 272) | exit 0 | exit 0 |
| L_split_1 | `"1"` (a split code without its children) | exit 0 | **SIGSEGV**: `TriangleSelector::perform_split` ← `TriangleSelector::deserialize` ← `FacetsAnnotation::get_all_facets_strict_with_colors` ← `MMPainting::create_mm_painted_volume_geometry`, while the loaded object is added to the scene |
| N_tri_99 | facets for triangle 99 of 4 | exit 0 | exit 0 |
| T_nan | `nan` in the item transform | **SIGABRT** `Model3mf.cpp:1450` (the writer's singular-matrix check), in `save_project` | **SIGABRT** `Model3mf.cpp:1450`, in the automatic project backup job (`perform_job` → `store_3mf`), with no save requested |
| T_zero, T_flat | all-zero matrix; zero z scale | exit 1, "file is empty", "Cannot export empty projects." | exit 1, "Cannot slice empty projects." |
| E_empty | empty object referenced by an item | exit 0 | exit 0 |

Notes:
- **L_wide_FFEC:** `update_used_states` casts the decoded state to `uint8_t` before its range check, so 272 becomes 16 and the ASSERT at `TriangleSelector.cpp:67` is not reached. The out-of-range code is loaded as a different state without any message.
- **L_split_1:** the crash has no ASSERT. `deserialize` reads past the end of the painting data.
- **T_zero, T_flat:** these do not abort. The zero-scale item is dropped on load, so the project is empty.
- **E_empty:** the empty object does not reach an abort in the CLI.

## Reproduce

Run from the root of a 3.0 tree, with the build directory at `/build`:

```
bash e33/scripts/job_952.sh    # scripts/ of this folder placed at e33/scripts/
bash e33/scripts/job_952g.sh   # needs e33/models952 from the first job
```
