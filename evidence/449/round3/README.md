# #449 round 3 - changes after review round 2 of #476

Review round 2 of #476 (head 956094d6ab) found the following problems.
- **Blocking 1:** closed shells touching only along edges merge when all of them are reversed and a shell spans several patches (six edge-only tetrahedra). Mixed winding also merged some shells.
- **Blocking 2:** coincident faces with equal patch keys in different vertex fans give parts that depend on the face order.
- **Should fix:** manifold meshes pay for the neighbor index and the statistics; patch keys should be lazy.

Two rounds each found a new counter-example by hand, so this round changes the method: a precise specification (G1, G2, G3), a rule proven for it, and a generator that tests it against ground truth. Specification, rule and proofs are in design note revision 3 on #449.

Commits on branch `epic/3-nonmanifold-parts`:
- 0f43f6c451 "TriangleMesh: Decide ambiguous non-manifold edges by the shell volume" (the rule, no patches)
- 8fa21d7441 "TriangleMesh: Test the parts of generated arrangements of shells" (the generator and the review's fixtures)
- f93ef89293 "TriangleMesh: Group the face edges by their lower end point" (manifold fast path)
- f66f6c35a9 "TriangleMesh: Compare each pair of angles around an edge once" (non-manifold path)

## Specification (summary)
- **G1, every mesh:** the parts and the open edge counts do not depend on the face order, the vertex order within a face or the vertex numbering.
- **G2, closed shells touching along edges or at vertices:** each shell closed, edge-manifold and edge-connected; each oriented outward or entirely reversed, chosen per shell; disjoint interiors; contacts only along edges and at vertices. Then the parts are exactly the shells in both index builders, `calculate_stats()`, Split, the admesh repair graph and the parts of the imported mesh.
- **G3, everything else:** deterministic and G1, otherwise unspecified.

## Generator
`FaceNeighborsGeneratedTests.cpp`, tag `[generated]`, about 5 s. Shells are clusters of face-connected tetrahedra of the Kuhn tetrahedralization of a 2x2x2 or 3x3x3 grid of cubes that share no face with another cluster, kept if closed, edge-manifold and edge-connected: tetrahedra, prisms, cubes and multi-patch shapes, up to three shells around an edge. Variants: outward, reversed, randomly mixed, own vertex copies per shell, jittered, and randomly rotated, scaled and translated (floats). Every mesh gets a random face order, vertex rotation within faces and vertex renumbering. Checked against the ground truth: both builders (`Any`, and `Opposite` for closedness and orientation), their equality, `calculate_stats()`, Split, the admesh repair graph and the parts of the imported mesh. 1000 seeds x 7 variants = 7000 meshes with 499254 faces: 1655 meshes with an edge of three or more shells, 4637 with an edge of only reversed shells, 3417 with an edge of both orientations, 2743 with a face whose edges are all shared with other shells.

G1 outside G2: 1000 seeded meshes with shared faces, flipped, removed, copied (also into another vertex fan) and degenerate faces, each in three random orders and numberings, with the parts compared by geometry. The review's fixtures are included verbatim: the six edge-only tetrahedra in all 64 orientation combinations and 9 orders each (G2), the indexed face list with coincident faces in different fans and its swap (G1), and two tetrahedra sharing a face in all four orientation combinations (G1).

## Before: 956094d6ab with the generator
`before/generated.txt`. The generator test file was added unchanged to 956094d6ab (before formatting, so the line numbers differ from the commit). 4 of the 5 `[generated]` cases fail:

| check | G2, 7000 meshes | review edge-only tetrahedra, 576 | G1, 3000 orders |
|---|---:|---:|---:|
| index (sequential) | 1379 failed | 144 | 640 |
| index (parallel) | 1379 | 144 | 640 |
| orientation consistent index | 1379 | 144 | - |
| statistics | 1278 | 144 | 565 |
| Split | 1379 | 144 | 640 |
| admesh repair graph | 1559 | 144 | - |
| parts of the imported mesh | 1010 | 0 | - |

The first G2 failure is "reversed jittered seed 1 variant 5". The review's face list with coincident faces in different fans gives different parts for the two orders, and 37 of 60 random orders differ from the given one. The face-sharing tetrahedra case passes (deterministic, the parts depend only on the orientations).

## After: f66f6c35a9
- `after/generated.txt`: all 5 `[generated]` cases pass, every check 0 failed.
- `after/face-neighbors.txt`: `[face_neighbors]` passes, 20 test cases, 556032 assertions.
- `after/biz-algorithms-all.txt`: all of `slic3r-biz-algorithms-tests` passes, 79 test cases.
- `after/stl.txt`: `slic3r-shared-tests "[stl]"` passes, 6 test cases.
- `after/ctest.txt`: full ctest, `-j6`, 15 of 15 suites pass.

## Performance
See [perf/](perf/README.md). On the 1.3 million facet sphere the head is faster than the base: `its_face_neighbors()` 30 ms against 43 ms, `its_face_neighbors_par()` 14 against 19, `calculate_stats()` 58 against 68. On grids where nearly every edge is non-manifold, the parallel index is as fast as in round 2 and the sequential index on the voxel grid is 15 to 30 % slower than in round 2.
