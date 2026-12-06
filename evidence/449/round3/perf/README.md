# #449 round 3 - performance of the face neighbor index and the repair on import

`FaceNeighborsBench.cpp` (not part of the repository) is built against the `slic3r-biz-algorithms` test target by `build_bench.sh <build dir>`. It has two cases:
- `./bench "[.bench]"`: the same benchmark as rounds 1 and 2. Each value is the best of 5 calls (3 for the repair and the exact matching) in one process.
- `PROFILE_MESH=<mesh> PROFILE_WHAT=seq|par|stats ./bench "[.profile]"`: one measurement, best of 30 calls. Added in this round to compare the builds precisely and to profile.

Builds, all Release, Linux x86_64:
- `base`: `master` at 415eddc52e.
- `round2`: the PR at 956094d6ab (reviewed in round 2).
- `head`: the PR at f66f6c35a9.

Every run had 8 dedicated CPUs of a shared machine. Other jobs were running on the remaining CPUs, so the absolute values are noisier than in round 2. The three builds were therefore interleaved: 5 rounds of `[.bench]` (`bench-runs.txt`), then 3 rounds of `[.profile]` (`profile-runs.txt`).

Meshes:
- `sphere`: `its_make_sphere(10, 2 pi / 1500)`, 1.3 million facets, manifold.
- `voxels`: 40 x 40 x 40 unit cubes sharing faces, 768000 facets. Nearly every edge is shared by 4 to 8 facets. This is a worst case for the non-manifold path. It is outside G2 (shells sharing faces).
- `checker`: unit cubes in the cells of a 40 x 40 x 40 grid with an even coordinate sum, 384000 facets. The cubes touch only along edges, so every inner edge is shared by two cubes and all of them are oriented alike: every such edge is ambiguous at the edge and decided by the cluster volume. `checker-rev` is the same with all cubes reversed. Both are G2 inputs with 32000 parts.

## Results
Minimum of the five `[.bench]` runs, ms. Part counts in parentheses where they are not always right.

| mesh | measure | base | round2 | head |
|---|---|---:|---:|---:|
| sphere | `its_face_neighbors()` | 43 | 68 | 30 |
| sphere | `its_face_neighbors_par()` | 19 | 26 | 14 |
| sphere | `calculate_stats()` | 68 | 100 | 58 |
| sphere | `its_number_of_patches()` (parallel index) | 38 | 47 | 26 |
| sphere | `stl_check_facets_exact()` | 587 | 408 | 398 |
| sphere | `construct()` with the repair on import | 757 | 603 | 576 |
| voxels | `its_face_neighbors()` | 11 | 89 | 114 |
| voxels | `its_face_neighbors_par()` | 5 | 46 | 57 |
| voxels | `calculate_stats()` | 16 | 97 | 118 |
| voxels | `its_number_of_patches()` | 7 (63979 to 63990 parts) | 51 | 54 |
| voxels | `stl_check_facets_exact()` | 60 | 234 | 256 |
| voxels | `construct()` with the repair on import | 4939 | 5412 | 5306 |
| checker | `its_face_neighbors()` | 4 | 38 | 39 |
| checker | `its_face_neighbors_par()` | 2 | 17 | 18 |
| checker | `calculate_stats()` | 6 | 40 | 41 |
| checker | `its_number_of_patches()` | 3 (31993 to 31999 parts) | 18 | 19 |
| checker | `construct()` with the repair on import | 1256 | 1398 | 1368 |
| checker-rev | `its_face_neighbors()` | 4 | 40 | 41 |
| checker-rev | `calculate_stats()` | 6 | 42 (27669 parts) | 43 |
| checker-rev | `its_number_of_patches()` | 3 (31996 to 32000 parts) | 20 (27669 parts) | 19 |
| checker-rev | `construct()` with the repair on import | 1268 | 1193 (27669 parts) | 1382 |

Minimum of the three `[.profile]` runs (best of 30 calls each), ms:

| mesh | measure | base | round2 | head |
|---|---|---:|---:|---:|
| sphere | `its_face_neighbors()` | 45.5 | 80.6 | 40.5 |
| sphere | `its_face_neighbors_par()` | 26.1 | 31.7 | 16.4 |
| sphere | `calculate_stats()` | 85.1 | 118.0 | 66.4 |
| voxels | `its_face_neighbors()` | 13.6 | 104.2 | 120.4 |
| voxels | `its_face_neighbors_par()` | 6.3 | 59.9 | 60.3 |
| voxels | `calculate_stats()` | 19.0 | 111.6 | 122.6 |
| checker | `its_face_neighbors()` | 4.1 | 45.4 | 50.0 |
| checker | `its_face_neighbors_par()` | 2.1 | 24.3 | 27.1 |
| checker | `calculate_stats()` | 6.9 | 48.4 | 51.5 |

`stl_check_facets_exact()` is measured without the pairing callback, as in the earlier rounds: it shows the edge hash only.

`bench-runs-8fa21d74.txt` holds three interleaved rounds measured at 8fa21d7441. That intermediate head is the new rule with an index built from the vertex fans. It was slower than the base on the sphere (for example `its_face_neighbors()` 144 to 163 ms against 91 to 151 ms for the base in the same, very noisy, rounds), which led to f93ef89293.

## Reading
- **Manifold meshes (sphere) are now faster than the base**: the sequential index by about 10 to 30 %, the parallel index by about 25 to 37 %, `calculate_stats()` by about 15 to 22 %. Each face edge is written once into the bucket of its lower end point and linked from there. The faces are not read again, and `calculate_stats()` takes the open edge count from the same pass. The target of the review (within about 10 % of the base) is met.
- **Many non-manifold edges (voxels, checker)**: the parallel index is as fast as in round 2. The sequential index on voxels is about 15 to 30 % slower than in round 2. The difference is the rule itself: both readings of every edge, and the clusters with their volume when an edge is ambiguous. A profile of the head on voxels puts about 45 % of the sequential index in the pairing of the edges and about 17 % in the clusters. f66f6c35a9 reduced the time of the pairing by about 20 %.
- **Round 2 is wrong on checker-rev** (27669 instead of 32000 parts): reversed cubes touching along edges, the case of blocking 1 at scale. The head gives 32000 for both checker grids.
- **The base parallel index is wrong** on voxels and both checker grids (racing reciprocal writes, see round 1).
- **The repair on import** is dominated by other steps: within about 10 % of the base on the grids and faster on the sphere.
