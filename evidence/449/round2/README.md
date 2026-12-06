# #449 round 2 - changes after review round 1 of #476

Review round 1 of #476 (head a2f979059f) found the following problems.
- **Blocking 1:** shells that are all reversed merge across their shared edge.
- **Blocking 2:** ties between coincident facets in different vertex fans depend on the facet order.
- **Should fix:** coplanar facets on an oblique edge, and thin wedges, need an exact angular comparison.
- **Should fix:** the parallel builder pairs each shared edge once per incident face.

They are fixed by these commits on branch `epic/3-nonmanifold-parts`:
- 53e68031f4 "TriangleMesh: Compare the angles around a non-manifold edge exactly"
- 331ec42608 "TriangleMesh: Pair each edge shared by more than two faces once"
- 3da666cb54 "TriangleMesh: Pair the facets of each shell around a non-manifold edge"
- d6ce1e8ff0 "TriangleMesh: Speed up the pairing around non-manifold edges"
- 956094d6ab "TriangleMesh: Format the angular order" (whitespace only)

The rule and why it is correct are in design note revision 2 on #449.

## Environment
- before: the PR at a2f979059f with the new tests of round 2 added. The test of the patch rule at the level of `pair_edge_facets()` is left out, because it needs the new API. Linux x86_64, Release build.
- after: the PR at d6ce1e8ff0, same build configuration. The tested sources were already formatted, so they are identical to 956094d6ab, which differs from d6ce1e8ff0 only in whitespace.

## Tests before (a2f979059f + the new tests)
`before/face-neighbors-tests.txt`, `slic3r-biz-algorithms-tests "[face_neighbors]"`: 4 of 13 test cases fail, with 1552 failed assertions.
- "Reversed shells touching along an edge are separate parts for any facet order". The reviewer's reversed tetrahedra on `(0,0,0)-(0,0,10)` plus the outward tetrahedron at `(100,0,0)` give 2 parts where there are 3, in the index, the statistics, Split and after the repair on import.
- "Reversed shells sharing a face with coincident facets are separate parts": all-reversed cubes sharing a face.
- "The parts do not depend on the facet order", in three sections:
  - overlapping tetrahedra whose coincident facets lie in different vertex fans (the reviewer's separate vertex index at `(10,0,5)`): 1 or 2 parts depending on the order;
  - coplanar facets on the oblique edge `(0,0,0)-(1,1,1)`;
  - thin wedges with `1e-16` offsets.
- "Facets with equal angles around an edge are paired by their orientation": at the edge level, in all facet orders and both edge directions.

`before/stl-tests.txt`, `slic3r-shared-tests "[stl]"`: "STL import separates reversed shells touching along an edge" fails. The STL import of the reversed tetrahedra plus the outward one reports 2 parts where there are 3 (`number_of_parts == 3` evaluates to `2 == 3`). The other 5 cases pass.

## Tests after (d6ce1e8ff0)
- `after/face-neighbors-tests.txt`: `[face_neighbors]` passes, with 14 test cases and 478215 assertions. Every fixture runs in its sample orders plus 16 seeded random permutations. Each order checks both index builders, the statistics, Split, and the repair on import (part count, and Split compared by geometry).
- `after/stl-tests.txt`: `slic3r-shared-tests "[stl]"` passes, with 6 test cases, including "STL import separates reversed shells touching along an edge" (3 parts, manifold, volume 4300).
- `after/biz-algorithms-all.txt`: all of `slic3r-biz-algorithms-tests` passes, with 73 test cases.
- `after/ctest.txt`: full ctest on d6ce1e8ff0, run in parallel with `-j6`. 14 of 15 suites pass. In `slic3r-shared-tests`, one test failed out of 836: "PresetUpdaterController checks periodically only while it may work online". That test waits with a timeout for a background check of the preset updater; it does not use meshes. `after/ctest-shared-rerun.txt` reruns `slic3r-shared-tests` alone and it passes. The failed test case alone also passed 5 times out of 5.
- `after/ctest-3da666ce.txt`: full ctest on the intermediate head 3da666cb54. 15 of 15 suites pass. That head differs from d6ce1e8ff0 only in the speed-up commit.

## Performance
See [perf/](perf/README.md). On the grid of 64000 cubes sharing faces, the parallel index takes 50 ms. Round 1 took 96 ms and the sequential index takes 100 ms. On the 1.3 million facet sphere, round 2 is as fast as round 1.
