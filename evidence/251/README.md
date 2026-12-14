# #251 step 1: negative volumes lost after an export / re-import round trip (measuring only, no fix)

Base: master `3eb457e631`. `MergeObjectVolumes.cpp`, `MeshBoolean.cpp`, `MeshExportLogic.cpp`, `Format/STL.cpp`, `TriangleMesh.cpp` and `ModelObject.cpp` are identical to master on the measured tree. CGAL 5.6 from the project's dependencies, Linux build container, release build.

**Inputs.** All generated: a 30 x 20 x 10 mm cube with negative cylinders and boxes (`its_make_cube`, `its_make_cylinder`). The upstream project file (`prusa3d/PrusaSlicer#10864`) is not used (no licence).

## Harness
`harness/repro251.cpp` is a standalone program built as a temporary target inside the build tree (`harness/build.sh` appends it to the CMake list of `slic3r-biz-cgal-algorithms`, builds it and restores the file). Each chain repeats the GUI round trip:

1. Object = imported mesh + the next negative volume (the first round starts from the cube). `center_around_origin` and an instance at (100, 100, 10), as the import does.
2. Export as `MeshExportLogic::mesh_for_object_export`: the product `merge_object_volumes()`, the positive-parts fallback when it fails, then the instance transform. Written with the product `store_stl` (binary).
3. Re-import with the product `load_stl` (admesh repair on import), then go to 1.

For every export it logs:
- whether the product merge failed, and the volume against the positive-parts volume;
- each CSG part as `check_csgmesh_booleans` sees it: accepted or the check that rejected it, faces, self-intersecting face pairs (`PMP::self_intersections`), degenerate and needle faces, shortest edge, `does_bound_a_volume`;
- the product mesh before and after the instance transform, the written file, and the re-imported mesh (with the admesh repair counts);
- the intersecting face pairs (shared vertices, areas, angle between normals, position);
- for a failing export, the merge again with each repair of the rejected part. A repair counts only if the part is then closed, free of self-intersections and bounds a volume. The result volume shows whether the holes survived.

Chains:
- A: axis-aligned through holes;
- B: rotated negatives at odd offsets;
- C: the reporter's steps, a positive box first (all-positive export, shells concatenated), then negatives;
- D: caps flush (coplanar) with the cube faces;
- E: two instances exported together;
- F: blind rotated holes.

Each chain gets three further negative cylinders (6 or 7 exports in all). The second half of the log repeats every chain with an export-side cleanup (below). `stl/` holds the written file of chain A, export 3 (`A-aligned-export3.stl`, self-intersecting) and the same export with the cleanup (`fix-A-aligned-export3.stl`).

## Results
Exports whose written file has defects (baseline chains, `logs/repro251.txt`, first half):

| chain, export | product merge | object coordinates: SI pairs / degenerate | written file: SI pairs / degenerate | after `load_stl` |
|---|---|---|---|---|
| A 3 | ok | 0 / 0 | **6 / 0** | **6 SI** |
| A 4, 5, 6 | **FAILED: positive-parts fallback, all negatives lost** (`import3: self-intersects`) | 6 / 0 | 6 / 0 | 6 SI |
| B 5, B 6 | ok | 0 / 0 | 8 / 2 | 0 (admesh drops the 2 degenerate faces) |
| C 1 | ok (all positive) | 14 / 0 | 14 / 0 | 14 (two overlapping shells; split on re-import, harmless) |
| C 5 | ok | 0 / 0 | 8 / 2 | 0 |
| C 7 | ok | 0 / 0 | **4 / 0** | **4 SI** (the next negative would fail) |
| D 3 | ok | 0 / 0 | 22 / 4 | 0 |
| E 5 | ok | 0 / 0 | 8 / 2 | 0 |
| E 6 | ok | **4 / 0** | 4 / 0 | **4 SI** |
| F 5 | ok | 0 / 0 | 8 / 2 | 0 |

All other exports (24 of 37) are clean. In 9 exports a new defect appears (A 4–6 inherit the broken import, C 1 is by design). Chain A, export 4 onward, is the reported bug: the hole added after the round trip is missing, and so are the earlier holes. The export warns "Only positive parts will be exported".

The intersecting pairs are float-snapped slivers folded over on the flat faces. In chain A, at z = 15 (the top face in bed coordinates), a triangle of 3.4e-6 mm² shares an edge with its neighbour, the normals are opposite (cos = -1), and the shortest edge is 3.9e-5 mm.

Repairs of the rejected part (chain A, exports 4 / 5 / 6; the expected volumes are 5250.6 / 5288.3 / 5303.6 mm³, the positive parts are 5341.6):

| repair before the boolean | result | volume |
|---|---|---|
| none (product) | fallback | 5341.6 (holes lost) |
| `its_merge_vertices` + `its_remove_degenerate_faces` | still self-intersecting | – |
| `PMP::experimental::remove_self_intersections` (preserve_genus 1 or 0) | unchanged, still 6 pairs | – |
| `PMP::experimental::autorefine` / `autorefine_and_remove_self_intersections` | throws "Non-handled triple intersection of input triangles" | – |
| `PMP::remove_almost_degenerate_faces`, default parameters | accepted but **destructive**: the part becomes 68 faces, earlier holes filled | 5432 / 5470 / 5485 (wrong) |
| same, `collapse_length_threshold` = `flip_triangle_height_threshold` = 0.001 mm | 6 → 5 pairs, rejected | – |
| **same, 0.01 mm** | **accepted, part volume 5341.62 → 5341.61** | **5250.56 / 5288.27 / 5303.53 (correct)** |
| same, 0.05 mm | accepted | 5250.59 / 5288.29 / 5303.55 |
| no self-intersection pre-check (corefinement with `throw_on_self_intersection`) | 2 of 3: export 5 throws (the new hole is near a fold), and the folds stay in the result | 5250.56 / – / 5303.53 |

Export-side cleanup (second half of the log): `remove_almost_degenerate_faces` at 0.01 mm, applied to the final float mesh (after the instance transform) when it self-intersects or has degenerate faces, before writing.
- Every new defect is fixed, 9 of 9 (SI → 0, degenerate → 0). C 1, whose overlapping shells are by design, is left as is.
- The largest volume change is 0.13 mm³ (0.001 %).
- With it, no chain falls back in any round: all 37 exports keep their holes.

Timing: the product check takes about 0.25 s for a 6600-face part, and the 0.01 mm cleanup about 4 ms.

## Conclusion
- The float-rounding hypothesis is confirmed, with one detail: most defects come from the float **instance transform to bed coordinates** when exporting (8 of the 9 new defects are clean in object coordinates). The remaining one comes from converting the CGAL result to float.
- The rounding folds near-degenerate slivers. The STL load repair removes them only when they become exactly degenerate (B, C 5, D, E 5, F). Otherwise the re-imported part self-intersects, `check_csgmesh_booleans` rejects it, and the export drops every negative volume.
- The CGAL repairs named in the plan (autorefine, remove self-intersections) do not fix these folds. A tight `remove_almost_degenerate_faces` (0.01 mm) does, keeping the volume, on the import side and on the export side.
