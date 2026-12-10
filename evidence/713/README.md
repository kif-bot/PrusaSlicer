# #713: The same input sliced twice gives different G-code

Two independent causes, one fix each. 2.9.7 has both causes and is not deterministic either, so
both fixes go beyond parity.

- **Fix 1**: `TriangleMeshSlicer: Sort the intersection lines of a slice before chaining them`
  (`9de4e29077`, base master `b1872db96b`).
  The facets of a mesh are sliced in parallel. Each thread appends its intersection lines to the
  vector of a slice under a mutex, so the order of the lines depends on thread scheduling.
  The loops are chained starting from the first unused line, so the start point and the order of
  the loops vary between runs. The slab slicing (`slice_mesh_slabs`) collects its lines the same way.
  The differences reach the layer slices, the perimeters, the infill and the G-code. The fix sorts
  the lines of each slice by content before chaining them.
- **Fix 2**: `Fill: Compute the support base arch costs from the line spacing of each call`
  (`d83a715a1e`, on top of fix 1).
  `Fill::connect_base_support` declared its three cost thresholds as `static const double`,
  computed from the line spacing. The first call in the process fixes them for all later calls.
  Sparse support interfaces are filled by the same code as the base layers, with a line spacing
  several times smaller (0.56 mm against 2.36 mm with the CLI defaults). Support layers are filled
  in parallel, so the thresholds depend on whether a thread reaches a base or an interface layer
  first: a base layer first gives the interfaces thresholds about four times too large, an interface
  layer first gives the base layers thresholds about four times too small. In the GUI they also
  persist across reslices and projects. The fix computes them on each call, which affects the sparse
  interfaces as well as the base.

## Tests

- `[TriangleMeshSlicer]` "Slicing the same mesh twice gives the same polygons": a sphere with
  shuffled facets, sliced 10 times by `slice_mesh` and 10 times by `slice_mesh_slabs`, must give
  identical polygons, including start points.
  - Master fails in 3 of 3 runs (`before/slicer-test-master.txt`).
  - Fix 1 passes in 5 of 5 runs (`after/slicer-test-head.txt`).
- `[launcher][determinism]` "Launcher slices the same input to the same G-code in every run":
  `tests/data/overhang.obj` with support everywhere, grid and snug styles. Six processes run concurrently
  and their G-code must be identical, ignoring comments.
  - Master fails in 3 of 3 runs (`before/launcher-test-master.txt`).
  - Fix 1 without fix 2 fails in 3 of 3 runs (`before/launcher-test-without-fix.txt`).
  - Fix 1 with fix 2 passes in 3 of 3 runs (`after/launcher-test-head.txt`). ctest 22/22 at that head.

## Repeated slicing

Each input was sliced 8 times by the CLI, 4 processes at a time (`scripts/corpus.sh`,
`scripts/rep.sh`). `scripts/runhash.py` hashes each G-code with comments, M73 and M117 removed.
Raw hashes are in `before/runs-*.txt` and `after/runs-*.txt`.

Inputs:
- `tests/data/overhang.obj` and `tests/data/A_upsidedown.obj`, both with
  `--support-material everywhere --brim-width 5 --brim-type outer_only` and the grid or snug
  support style;
- the projects attached to #230, #234 and #236, with their own settings (#236 has two beds).

The table shows the distinct results over 8 runs, e.g. 7+1 means two different G-codes, one of
them in 7 runs.

| Input | 2.9.7 | master | fix 1 | fix 1 + fix 2 |
|---|---|---|---|---|
| A_upsidedown, grid | 6+1+1 | 7+1 | 8 | 8 |
| A_upsidedown, snug | 7+1 | 6+2 | 7+1 | 8 |
| overhang, grid | 8 | 7+1 | 4+4 | 8 |
| overhang, snug | 8 | 8 | 5+3 | 8 |
| #230 project | n/a | 8 | 8 | 8 |
| #234 project | n/a | 5+3 | 7+1 | 8 |
| #236 project, bed 1 | n/a | 8 | 8 | 8 |
| #236 project, bed 2 | n/a | 7+1 | 8 | 8 |

The 2.9.7 runs pass `--support-material --support-material-auto` (2.9.7 has no `everywhere` value).
2.9.7 gives different G-code from master for these inputs, so only the number of distinct results
can be compared.

With both fixes, every input gives one result in 8 of 8 runs. For every input, that result is one
that fix 1 alone also produced, so fix 2 adds no new geometry. It only removes the outcomes that
depended on which support layer was filled first. On master, two runs of `A_upsidedown` grid
differed by up to about 18 mm of base support per layer, in 2 to 29 more support segments
(`scripts/difflayers.py`).

## Corpus diff for fix 1

Fix 1 changes the start points of the sliced loops, so it can change G-code even where master was
stable.
- In the table above, the result with both fixes equals the most frequent master result for
  overhang grid and snug, #230, #234 and both #236 beds.
- Only `A_upsidedown` changes: 15 layers with grid and 3 with snug.

`corpus-diff-fix1.txt` compares master with fix 1 for that model:
- `coverage.py` samples every extrusion every 0.05 mm on a 0.05 mm grid and compares the covered
  cells per layer and role. The covered area differs by at most one cell per layer and role, at
  the points where a path is split or starts.
- `difflayers.py` compares the extrusion segments per layer and role. The path length per role is
  equal to 0.1 mm, while the number of segments differs.

So the paths are split and started at different points, and the same area is filled with the same
amount of material. No print test is needed for this.

## Not fixed here

`PrintObject::slice_volumes()` keeps the first-layer closing distance in a function-level
`static`, computed from `slice_closing_radius` of the first object sliced (#741). This is a
cross-object dependency, not a run-to-run one, and none of the inputs above is affected.
