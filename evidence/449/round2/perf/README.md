# #449 round 2 - performance of the face neighbor index and the repair on import

Same benchmark as [../../perf/](../../perf/README.md): `FaceNeighborsBench.cpp` (not part of the repository), built against the `slic3r-biz-algorithms` test target by `build_bench.sh <build dir>`, run as `./bench "[.bench]"`. Every value is the best of 5 calls (3 for the repair and the exact matching) in one process. Each process ran three times, the three builds interleaved, with 8 dedicated CPUs of a shared Linux x86_64 machine, Release builds.

- `base`: `master` at 415eddc52e.
- `round1`: the PR at a2f979059f (reviewed in round 1).
- `head`: the PR at d6ce1e8ff0.

Meshes:
- `sphere`: `its_make_sphere(10, 2 pi / 1500)`, 1.3 million facets, manifold.
- `voxels`: 40 x 40 x 40 unit cubes with merged vertices, 768000 facets. Neighboring cubes share faces, so nearly every edge is shared by 4 to 8 facets. This is a worst case for the non-manifold path, not a realistic print.

## Results
Minimum of the three runs in `bench-runs.txt`, ms.

| mesh | measure | base | round1 | head |
|---|---|---:|---:|---:|
| sphere | `its_face_neighbors()` | 59 | 93 | 86 |
| sphere | `its_face_neighbors_par()` | 29 | 42 | 34 |
| sphere | `calculate_stats()` | 92 | 131 | 120 |
| sphere | `stl_check_facets_exact()` | 779 | 434 | 439 |
| sphere | `construct()` with the repair on import | 987 | 696 | 670 |
| voxels | `its_face_neighbors()` | 14 | 58 | 100 |
| voxels | `its_face_neighbors_par()` | 8 (wrong parts) | 96 | 50 |
| voxels | `calculate_stats()` | 19 | 64 | 108 |
| voxels | `its_number_of_patches()` (parallel index) | 10 (wrong parts) | 97 | 57 |
| voxels | `stl_check_facets_exact()` | 74 | 255 | 304 |
| voxels | `construct()` with the repair on import | 5707 | 5893 | 5974 |

`bench-runs-3da666ce.txt` contains the same three-round comparison measured at 3da666cb54. That intermediate head is the rule of round 2 before the speed-up commit d6ce1e8ff0. On voxels it took 149 ms sequential and 80 ms parallel.

## Reading
- **The parallel index computes each shared edge once.** On voxels it takes 50 ms against 100 ms for the sequential index. In round 1 it took 96 ms against 58 ms, because every face sorted its shared edges itself. `its_number_of_patches()`, which uses the parallel index, went from 97 ms to 57 ms.
- **On manifold meshes (sphere), nothing changed** compared with round 1, within noise. The round-2 rule only runs on edges shared by more than two facets, and the patches are computed only if such an edge exists.
- **The sequential index on voxels costs more than in round 1** (100 ms against 58 ms). Every edge there needs the patches (a union-find over all facets, plus the facet hashes of the patch keys) and the exact angular order; round 1 used one `atan2` per facet. The exact predicates evaluate a floating-point filter first and build their exact form only when it cannot decide. The reversed reading runs only when it can win.
- **The base parallel index was wrong on voxels.** Its reciprocal writes raced, and `its_number_of_patches()` reported 63980, 63988 and 63992 parts instead of 64000 (see `bench-runs.txt`).
- **The repair on import** is dominated by other steps: within 5 % of the base on voxels and faster on the sphere.
