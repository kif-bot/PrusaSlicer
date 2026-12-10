# #788: convex hull above a height lost the points of small TBB ranges

Fork issue #788, part of epic #7 (sequential printing). Branch `epic/7-788-hull-ranges`, head 78ed8d96ea, based on `master` f8926ab4f7.

`its_convex_hull_2d_above()` took the hull of each TBB range of triangles and then the hull of the hulls. A range with fewer than 3 distinct points has an empty hull, so its points were lost. `ModelObject::convex_hull_2d()` did the same one level up, per model part. The sequential collision check, the sequential arrange and the plater clearance outline use the first function; the G-code object labels, the bed containment check of a loaded project and bed tracking use the second.

## Setup

- **after** = the branch head.
- **before** = the branch head with the fixes reverted (`tools/without-fix.patch`: the kept points of a degenerate range or part, and the ranges of 128 to 256 triangles). The test hook `its_convex_hull_2d_above_in_ranges()` stays, so that the new tests can run; the public functions are then the code of `master`, including the default TBB split (grain 1).
- Both are Release builds of the same tree on the same Linux machine.

## 1. New unit tests: red before, green after

`slic3r-biz-algorithms-tests "[convex_hull]"`: the 12-triangle frustum at 33 mm, the seeded property test (300 random triangle sets × 3 transformations × 4 heights × 6 range splits) and the object with a part that touches the bed in one point.

| | Test cases | Assertions |
|---|---|---|
| before | 3 of 3 failed | 1794 of 21612 failed |
| after | 3 of 3 passed | all 21612 passed |

Excerpt of the frustum failure before the fix (`before/unit-tests-excerpt.txt`): the hull lacks the crossing (−21.116, 0.586) of the vertical side face with the plane. In that run the public function failed as well (the TBB split put a degenerate triangle alone into a range).

Full `ctest` on the head: 22 of 22 suites passed.

## 2. Hulls on real meshes

`tools/HullCorpusTool.cpp` (a hidden test case added to the test target for this measurement only). For each mesh, three placements (as is; turned by 0.3 rad about Z; tilted by (0.4, −0.2, 0.7) rad and sunk by a quarter of its height), and heights every 0.5 mm from the bed to the top, it compares with the exact hull (`convex_hull()` of `its_collect_mesh_projection_points_above()`):
- the hull the check computes (`its_convex_hull_2d_above()`, default TBB split);
- the hull with one triangle per range (`its_convex_hull_2d_above_in_ranges(…, 1)`, the worst split);
- `ModelObject::convex_hull_2d()` of a one-part object, at the bed.

Meshes (120 files, 119 loaded: `tests/data/test_stl/ASCII/20mmbox-CR.stl` is a malformed test file that does not load): the objects of the E07 V3 corpus (`evidence/7-v3`, regenerated with its `gen_corpus.py`), the three meshes of the public #96 project (fetched by `fetch_issue96.sh`), the meshes of `tests/data` and the STL files of `resources` (beds, temperature tower).

| Mesh | Triangles | Cases | Check hull ≠ exact, before | after | Largest miss, before (mm) | Missing area, before (mm²) | One triangle per range ≠ exact, before | after | Largest miss (mm) | Object hull changed |
|---|---|---|---|---|---|---|---|---|---|---|
| **all 119 meshes** | | 24758 | 1147 | 0 | 19.2456 | 649.7142 | 1158 | 0 | empty hull | 0 |

Per mesh: `results/hulls.md`. Raw rows (hashes of each hull): `before/hulls.tsv.gz`, `after/hulls.tsv.gz`.

- **After the fix the hull equals the exact hull in every case**, with any split.
- Before, the hull the check used differed from the exact hull in 1147 of 24758 cases (5.6 % on the 12-triangle boxes, 4 % on the other meshes). Almost all of these differences are below a micrometre: a crossing that one triangle computes from the other end of the edge, which rounds differently, and is lost with its range.
- **The #96 base (`small-tree-base.stl`) at 40 mm, its top, lost up to 19.2 mm of its outline (650 mm²).** Its top is a rim where two walls meet, with no top face, so each triangle has only one or two points at the height of the rim, and a range of a few rim triangles has no hull. With one triangle per range the whole outline at that height was lost ("empty hull" in the table). The same holds for any object whose ridge or rim is exactly at the height of an extruder slice.
- The object hull did not change on these meshes (no part touches the bed in one or two points).

## 3. Sequential check verdicts on the V3 corpus

The 30 layouts of V3 through the CLI (`evidence/7-v3/tools/run30.sh`): the collision warning of each layout as given, the exit code of `--fail-on-sequential-collision`, the project runs of #96, and the sequential arrange (twice) with the slice of each arranged project.

**All 30 layouts give the same result before and after, in every run:** the same collision warnings, the same exit codes, and the same positions of the arranged objects (the build item transforms of the arranged projects).

Per layout: `results/cli.md`; the verdicts of every run: `results/cli-before.tsv`, `results/cli-after.tsv`. The #96 layout as given exits 1 on both sides ("Some objects are not on any bed": a project with profile options, see the V3 evidence); its project runs exit 0 with no collision on both sides, so this fix does not explain #707.

## 4. Speed

`its_convex_hull_2d_above()` at 0.1 mm above the lowest point, median of 7 timings per run, best of 5 runs that alternate the two builds, in one job on 8 reserved cores.

**The head is faster on every mesh:** after / before is 0.20 at the median, from 0.12 (8.7 times faster, on `simplification.obj` and `mini_bed.stl`) to 0.91 (the 28,388-triangle CORE One L bed). A 12-triangle box takes 0.4 µs instead of 1.8 µs, the 61,000-triangle #96 tree 1.23 ms instead of 1.70 ms.

Per mesh: `results/timing.md`.

The fix keeps 1 or 2 points of a degenerate range instead of none. With the default grain of 1, TBB split meshes of up to a few thousand triangles into ranges of single triangles, so the hull of the hulls, which runs on one thread, got almost every point, and the kept points made it up to a third slower. The head therefore splits into ranges of 128 to 256 triangles, which makes the function faster than before.

## Reproduce

1. Corpus: `python3 evidence/7-v3/tools/gen_corpus.py corpus` and `evidence/7-v3/tools/fetch_issue96.sh corpus` (from the `evidence` branch).
2. Put `corpus/`, the V3 `tools/` (as `v3tools/`) and the files of `tools/` here into `evidence-788/` at the root of a checkout of the branch.
3. After: configure and build (Release); add `target_sources(slic3r-biz-algorithms-tests PRIVATE ${CMAKE_SOURCE_DIR}/evidence-788/HullCorpusTool.cpp)` to `src/slic3r-biz-algorithms/CMakeLists.txt`, build the test target, run `BUILD=<build dir> evidence-788/run_side.sh after evidence-788`.
4. Before: apply `evidence-788/tools/without-fix.patch` (`patch -p1`), touch the two patched files, rebuild, run `run_side.sh before evidence-788`.
5. `evidence-788/timing.sh evidence-788` (on reserved cores), then `python3 tools/compare.py evidence-788/out-before evidence-788/out-after results`.
