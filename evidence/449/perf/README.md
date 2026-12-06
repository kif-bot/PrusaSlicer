# #449 - performance of the face neighbor index and the repair on import

`FaceNeighborsBench.cpp` (not part of the repository) is built against the `slic3r-biz-algorithms` test target by `build_bench.sh <build dir>` and run as `./bench "[.bench]"`. Every value is the best of 5 calls (3 for the repair and the exact matching) in one process; each process was run three times, base and head interleaved, with 8 dedicated CPUs of a shared Linux x86_64 machine, Release builds.

Meshes:
- `sphere`: `its_make_sphere(10, 2 pi / 1500)`, 1.3 million facets, manifold.
- `voxels`: a grid of 40 x 40 x 40 unit cubes with merged vertices, 768000 facets; neighboring cubes share faces, so nearly every edge is shared by 4 to 8 facets. A worst case for the non-manifold path, not a realistic print.

## Final binaries (base 415eddc52e, head a2f979059f)
Minimum of the three runs in `bench-final-runs.txt`, ms. The machine was heavily loaded during these runs, so the absolute times are about 2 to 3 times those of the development runs below.

| mesh | measure | base | head |
|---|---|---:|---:|
| sphere | `its_face_neighbors()` | 117 | 164 |
| sphere | `its_face_neighbors_par()` | 77 | 96 |
| sphere | `calculate_stats()` | 159 | 227 |
| sphere | `its_number_of_patches()` | 125 | 171 |
| sphere | `stl_check_facets_exact()` | 1139 | 650 |
| sphere | `construct()` with the repair on import | 1476 | 1022 |
| voxels | `its_face_neighbors()` | 28 | 86 |
| voxels | `its_face_neighbors_par()` | 24 | 206 |
| voxels | `calculate_stats()` | 40 | 107 |
| voxels | `its_number_of_patches()` | 25 | 218 |
| voxels | `stl_check_facets_exact()` | 98 | 385 |
| voxels | `construct()` with the repair on import | 13003 | 8182 |

## Development runs (lower load)
Minimum of the three runs in `bench-development-runs.txt` (head: the code of the PR before the final formatting), ms.

| mesh | measure | base | head |
|---|---|---:|---:|
| sphere | `its_face_neighbors()` | 44 | 49 |
| sphere | `its_face_neighbors_par()` | 18 | 22 |
| sphere | `calculate_stats()` | 62 | 85 |
| sphere | `its_number_of_patches()` | 33 | 39 |
| sphere | `construct()` with the repair on import | 590 | 574 |
| voxels | `its_face_neighbors()` | 11 | 51 |
| voxels | `its_face_neighbors_par()` | 5 | 80 |
| voxels | `calculate_stats()` | 15 | 57 |
| voxels | `its_number_of_patches()` | 8 | 84 |
| voxels | `construct()` with the repair on import | 4895 | 5119 |

## Reading
- Manifold meshes (sphere): building the neighbor index costs 10 to 40 % more, depending on the load; `calculate_stats()` about 40 % more, because it now also checks the orientation of each neighbor to count the open edges from the one index. The repair on import is faster, because the new admesh edge hash removes long hash chains (`stl_check_facets_exact()` about 0.6 times the base).
- Non-manifold heavy meshes (voxels): every non-manifold edge is now sorted by angle. Sequentially each edge is paired once; in parallel every face pairs its edges itself, so the parallel index is slower than the sequential one on this mesh. The base parallel index was wrong here: its reciprocal writes raced, `its_number_of_patches()` reported 63981 to 63999 parts instead of 64000 in 4 of the 6 base runs (see the run logs). The repair on import is dominated by other steps: within 5 % in the development runs, faster in the final runs.
