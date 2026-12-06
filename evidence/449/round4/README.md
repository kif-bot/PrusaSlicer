# #449, round 4 (PR #476 after review round 3)

Head `9e55e98d44` (commits `5230cc389c` and `9e55e98d44` on top of round 3 `f66f6c35a9`). Release builds.

## Edges of zero length (review round 3, blocking)
Reproducer: `slic3r-biz-algorithms-tests "[face_neighbors]"`, which contains the review's two fixtures verbatim
("Renumbering the end points of an edge whose end points coincide keeps the parts and open edges") and the G1
generator, extended with fans of faces around an edge between a vertex and its copy at the same position.

- **Before**, round 3 `f66f6c35a9` with the new tests: `before-f66f6c35a9-face_neighbors.log`.
  2 of 22 cases fail, with 315 failed assertions.
  - First fixture: swapping vertices 0 and 1 turns the parts `{0,3,4} {1,2}` into `{0,1,2,3,4}`. This
    happens in both builders, Split and the statistics part count.
  - Second fixture: one part of all seven faces becomes `{0,3,4,5} {1,2,6}`, and the open edge count goes from 13
    to 15.
  - Generator, 1000 meshes outside of G2, 718 of them with a collapsed edge shared by more than two faces: the
    sequential index, parallel index and Split each fail 945 of 3000 checks, the statistics 544.
- **After**, `9e55e98d44`: `after-face_neighbors.log`. All 22 cases pass (556924 assertions). G1 has 0 failures, and
  G2 still has 0 failures in 7000 meshes.

## Empty edge buckets (review round 3, should fix)
The insertion sort formed `begin + 1` for an empty bucket. GCC's UBSan (`pointer-overflow`) does not report
that, but AddressSanitizer with `-fsanitize=pointer-compare` and `detect_invalid_pointer_pairs=2` reports the
comparison `it < end` with a pointer past the end of the edge array. Only `slic3r-biz-algorithms-tests` was built
with these flags, and `"[face_neighbors]~[generated]"` was run.
- **After**, `9e55e98d44`: `asan-after.log`. 17 cases pass, no report.
- **Control**: the same build with the early return removed. `asan-control-without-early-return.log` shows
  `invalid-pointer-pair` in `sort_vertex_edges()` already in the first test with two tetrahedra, from the bucket
  of the vertex with the highest index.
- The new test "Face neighbors of meshes with vertices without edges" covers a tetrahedron, a mesh of only
  degenerate faces (empty edge array) and a face that leaves out the lowest and highest vertex.

## Full test suite
`after-ctest.log`: 15 of 15 suites pass on `9e55e98d44`.
