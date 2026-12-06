# #448 - data race in the parallel face neighbor index

## Commits
- **before**: `d3394559a0`, `master` just before PR #476 (#449) was merged. `create_face_neighbors_index()` in `MeshSplitImpl.hpp` builds the index face by face with `execution::for_each()`. The task of face `i` reads its own slot (`MeshSplitImpl.hpp:266`) and also writes the reciprocal slot `neighbors[other_face][vertex_index]` of a face with a higher index (`MeshSplitImpl.hpp:282`), which another task may read or write at the same time.
- **after**: `5671ab7dda` (PR head of round 1; the later heads differ only in a comment of the test and the commit message) = current `master` `8e7238a5ff` plus one new test. PR #476 replaced the builder: both the sequential and the parallel index come from one function, `meshsplit_detail::create_face_neighbors_index()` in `TriangleMesh.cpp`. The face edges are grouped by their end point with the lower index (counting sort with atomic counters); an edge shared by two faces is linked by the task of that end point, which writes only the slots of its two faces; an edge shared by more than two faces is collected there and written later by a per-edge pass, which writes only the slots of the faces of that edge. Each `(face, slot)` belongs to exactly one edge, so each slot is written by at most one task (an open edge keeps its initial value). Edges shared by more than two faces are paired per edge into disjoint ranges; the clusters of ambiguous edges are resolved sequentially. The PR itself changes no production code.

## Reproducer
`harness/RaceCheck.cpp` uses only the API common to both commits, so the same source builds on both. `make-builds.sh` builds it against the `slic3r-biz-algorithms-tests` target twice: Release, and ThreadSanitizer (`-fsanitize=thread -g -O1` for the project and for oneTBB, rebuilt from the sources of the dependency bundle with the same flags, so that TBB's own synchronization is visible to the sanitizer). `run-checks.sh` runs it.

`[.race]`: two grids of 16 x 16 x 16 cells with shuffled faces, `voxels` (unit cubes in all cells, sharing faces; 49152 faces) and `checker` (only the cells with an even coordinate sum, the cubes touch along edges only; 24576 faces). For each, it compares `its_face_neighbors_par()` with `its_face_neighbors()` and calls `its_number_of_patches()` (which uses the parallel index by default) 20 times (3 times under ThreadSanitizer).

`tsan.supp` suppresses one report inside oneTBB's own ITT instrumentation stubs (`__itt_nullify_all_pointers`), which occurs on both commits and is not in the tested code.

The ThreadSanitizer binaries were run outside the build container, which does not allow disabling address space randomization.

## Results

| | before | after |
|---|---|---|
| Release, `voxels`: parallel index differs from the sequential one | 20 of 20 runs | 0 of 20 |
| Release, `voxels`: `its_number_of_patches()` (sequential index gives) | 727 to 1422, 19 distinct values (713) | 4096 in every run (4096) |
| Release, `checker`: parallel index differs | 18 of 20 runs | 0 of 20 |
| Release, `checker`: `its_number_of_patches()` (sequential index gives) | 13 to 76, 11 distinct values (13) | 2048 in every run (2048) |
| ThreadSanitizer, reproducer | 51 data race reports, all in `create_face_neighbors_index()` (`MeshSplitImpl.hpp:266` and `:282`) | no report |
| ThreadSanitizer, `slic3r-biz-algorithms-tests "[face_neighbors]"` (23 test cases including the generated meshes of #449 and the new test) | (does not build: API of #449) | no report, all pass |

The part counts differ between the commits because #449 changed which faces are neighbors (2048 = the number of cubes in `checker`, guarantee G2). What matters for this issue is that "before" is not even consistent with itself.

Files: `before/race-release.txt`, `before/race-tsan-excerpt.txt` (the full log is 2 MB of stacks; the excerpt keeps the first report and the list of all report locations), `after/race-release.txt`, `after/race-tsan.txt`, `after/tests-tsan.txt`, `after/tests-release.txt`, `after/ctest-summary.txt` (full ctest on the head: 17 of 17 suites pass).

The new repository test (`The parallel face neighbor index equals the sequential one on large meshes`) runs the same checks on the same two grids, in both orientations, 4 times each, plus `its_split()` and `its_is_splittable()`. It does not build on the before commit `d3394559a0` (it uses `NeighborOrientation`, added by #449); the harness above is its before/after counterpart. On the before commit `d3394559a0` the harness check failed in 38 of 40 runs, so the test would catch a reintroduced race with high probability, though not with certainty: a race is not deterministic. ThreadSanitizer is a stronger check, but it also only sees the accesses of the recorded runs: in one harness invocation (3 runs per grid) on the before commit `d3394559a0` it reported 51 races in total (the log does not map them to runs), and it reported none in the recorded after runs. Together with the ownership argument above (each slot is written by at most one task), this supports the conclusion; neither alone proves it.

## Callers
All of them go through the one builder:
- `its_split(its)`, `its_number_of_patches(its)`, `its_is_splittable(its)` without an index: `ItsWithNeighborsIndex_<indexed_triangle_set>::get_index()` calls `create_face_neighbors_index(ex_tbb, its, Any)`. Users: OpenVDB conversion, CSG mesh conversion, merging volumes, the splittable flag of a volume, STL import part count.
- `its_face_neighbors_par()`: `TriangleMeshSlicer.cpp` (slab slicing), `ShortEdgeCollapse.cpp`, `SurfaceMesh.hpp`. They use the returned index after the builder's tasks have joined: the slicer and `SurfaceMesh` only read it, and `ShortEdgeCollapse` updates its own copy sequentially when it removes faces.
- `its_face_neighbors()` and `calculate_stats()` use the same function with `parallel = false`.

## Performance
`[.bench]` of the harness, Release, best of 5 interleaved runs (before, after, before, ...), 8 dedicated CPUs, ms. `voxels`/`checker` are the 40 x 40 x 40 grids (768000 / 384000 faces), shuffled. Part counts in parentheses. Raw runs: `perf/bench-runs.txt`.

| mesh | measure | before | after |
|---|---|---:|---:|
| sphere | `its_face_neighbors()` | 65 | 41 |
| sphere | `its_face_neighbors_par()` | 28 | 15 |
| sphere | `its_number_of_patches()` | 52 (1) | 32 (1) |
| sphere | `its_is_splittable()` | 49 | 30 |
| voxels | `its_face_neighbors()` | 190 | 227 |
| voxels | `its_face_neighbors_par()` | 36 | 111 |
| voxels | `its_number_of_patches()` | 70 (18412 to 20805, wrong) | 126 (64000) |
| voxels | `its_is_splittable()` | 64 | 110 |
| checker | `its_face_neighbors()` | 37 | 80 |
| checker | `its_face_neighbors_par()` | 7 | 35 |
| checker | `its_number_of_patches()` | 14 (605 to 1020, wrong) | 38 (32000) |
| checker | `its_is_splittable()` | 17 | 36 |

- Manifold mesh (sphere, 1.3M faces): the parallel index is 1.9 times faster than before (28 -> 15 ms), and 2.7 times faster than the sequential one.
- Meshes where nearly every edge is shared by more than two faces: the parallel index is 3 to 5 times slower than before, but the before values are wrong (random part counts). The cost is the deterministic pairing rule of #449 (both readings of each edge, volume clusters for ambiguous edges), measured already in PR #476. The parallel index is still 2 to 2.3 times faster than the sequential one on the same mesh.

Round 2 and 3 (heads `cf882f7504` and `76b5c2c260`, only a test comment and the commit message changed): `slic3r-biz-algorithms-tests` rebuilt and run, all 82 test cases pass (`after/tests-round2.txt`; the source tree is identical to the later head `76b5c2c260`).
