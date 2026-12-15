# #970 Phase A: where Bridge over infill spends its time

Master 40fb171eca with the timer patch in `scripts/boi970-timers.patch`; models from `scripts/gen970.py`, plus the byte-exact `holes_128` of `evidence/284/` (`holes_128_284`). 2.9.7 runs use the MK3S profile (header checked). Run script: `scripts/run970.sh`.

Times are wall clock of one job (`--cpus 8`) on a loaded node. `evidence/results/summary.tsv`, `runs.tsv`,
`lines/` (timer lines only).

| run | step | S1 gather | S5 loop | notes |
|---|---|---|---|---|
| 30-holes_128_284 (byte-exact evidence/284 file) | 220.9 s | 217.7 s | 2.8 s | |
| 30-holes_128_ll4 (same, `--loglevel 4` = the evidence/284 command) | 220.5 s | 217.9 s | 2.3 s | log level irrelevant |
| 30-holes_128 (gen970, same geometry) | 89.6 s | 85.2 s | 3.6 s | |
| 30-seg_16/32/64/128/256 (6 mm) | 3.9/14.6/6.9/15.9/13.4 s | 1.8/12.6/5.0/13.6/10.8 s | 1.7-2.2 s | |
| 30-cnt_12/24/48 (6 mm, 144/576/2300 holes) | 0.3/3.9/7.8 s | 0.15/2.3/0.19 s | 0.10/1.45/7.3 s | |
| 297-holes_128_284 / 297-holes_128 | 158.3 / 64.0 s | | | |
| 297-seg_16/32/64/128 | 10.7/20.9/14.4/22.9 s | | | |
| 297-cnt_12/24 | 1.1/10.1 s | | | |

2.9.7 headers: all eight runs `printer_settings_id = Original Prusa i3 MK3S & MK3S+`, `bed_shape =
0x0,250x0,250x210,0x210`. 3.0 does not write `printer_settings_id`; its `bed_shape` is the same MK3S bed and the
profiles are given by name. evidence/284 measured 356 s for this step at 3eb457e631 on a more loaded node; same
order as the 221 s here.

### Findings

1. **S1, the gather section, is 95-98 % of the step** on the 20 mm plates (85 / 218 s), and its time grows with
   the number of layers with holes (seg_128 6 mm: 13.6 s; holes_128 20 mm: 85 s). It follows no power law in H or K:
   seg_32 12.6 s vs seg_64 5.0 s, cnt_48 (2300 holes) 0.19 s, and two meshes of the same geometry (evidence/284 vs
   gen970) 218 s vs 85 s, reproducibly (217.7 / 217.9 s), in 2.9.7 too (158 vs 64 s). So it depends on how the
   layers slice, not on the hole count itself. Per layer, S1 runs, for EVERY `stInternalSolid` surface of the layer,
   `intersection(to_polygons(s->expolygon), unsupported_area)` against the whole-layer `unsupported_area` (the
   lower layer's fill area minus its solids, with all hole contours). Cost per layer = (internal solid surfaces) x
   (points of the layer). Hypothesis, consistent with all numbers but not yet counted: these plates produce many
   small internal solid surfaces (ensuring/shell slivers around the holes) on the layers with holes; their number
   depends on the slice details, which is why identical geometry differs 2.5x. The counters for this are in the
   updated timers patch (`BOI970 gather layer=…`: internal solids, unsupported hits, unsupported_area points, loop ms).
2. **S5, the per-candidate loop (what the issue named), is quadratic in the candidate count but small here:**
   hole-bottom layer with C = 144 / 576 / 2300 candidates: 68 / 1369 / 7285 ms. The collision check runs C^2/2
   times (10 k / 162 k / 2.45 M `intersection()` calls; C_collide 5.5 / 88 / 3586 ms). On the top layer (one
   candidate with H holes) the `remove_if` filter, one whole-layer `intersection()` per polygon, is O(H^2):
   71 ms (145 polygons) / 1350 ms (577). In K it is flat: the slices are simplified, the points per layer saturate
   (layer 25 ~31-37 k points for K = 16…256).
3. **Not a 3.0 regression:** 2.9.7 has the same code (S1 and S5 identical in structure) and the same times within
   1.5x, including the 2.5x difference between the two meshes. 3.0 is 1.4x slower on the 20 mm plates and faster on
   the 6 mm plates.
4. The issue's "scales with the vertex count" came from holes_16 (7 s) vs holes_128 (356 s) of evidence/284; the
   series here shows the vertex count is not the driver (seg_256 13 s).

### Proposed fix (one function, `PrintObject::bridge_over_infill()`; no behaviour change intended)

- **F1 (main, S1 gather lambda):** clip the whole-layer `unsupported_area` to each surface's bounding box before the
  per-surface Clipper call: `intersection_clipped(to_polygons(s->expolygon), unsupported_area)` (ClipperUtils
  already has it; it clips the clip set with `clip_clipper_polygons_with_subject_bbox`, inflated by
  SCALED_EPSILON). The rest of that block works on `unsupported` and the surface, which are local already. Per
  surface cost O(local points) instead of O(layer points).
- **F2 (S5, the O(H^2) parts):**
  - `remove_if` filter: test each polygon of `area_to_be_bridge` against `internal_unsupported_area` clipped to that
    polygon's bounding box (`intersection_clipped`), and capture `internal_unsupported_area` by reference instead
    of by value.
  - collision check: skip an expanded surface whose bounding box does not overlap the bounding box of
    `tmp_expanded_area` before calling `intersection()` (disjoint boxes give an empty intersection anyway).
  - not proposed now (measured small): hoisting `expand(total_fill_area, …)`, windowing the AABB trees of
    `construct_anchored_polygon()` (C_boundary / A_trees ~1 s at 2300 candidates). Follow-up issue if wanted.
- **Equivalence:** bbox clipping removes only clip edges that cannot touch the subject; Clipper's output can still
  differ in start point/order. Gate: byte-identical G-code (3.0 before/after) on these 10 models plus the usual
  corpus; any difference is explained or the change is dropped.
- **Expected effect:** S1 from 218 s to a few seconds on holes_128_284 (to be measured); S5 collision part from
  3.6 s to ~0 at 2300 candidates.

### Exact file list

- `src/libslic3r/src/libslic3r/PrintObject.cpp`: `PrintObject::bridge_over_infill()` only:
  - the gather `tbb::parallel_for` lambda ("SECTION to gather and filter surfaces for expanding"): the first
    `intersection(…, unsupported_area)` per internal solid surface;
  - the per-candidate loop in the cluster `tbb::parallel_for`: the `remove_if` predicate on `area_to_be_bridge`
    and the "Check collision with other expanded surfaces" block.
  No other function; `support_walls_between_regions()` (E30 #276) is not touched.
- Tests: no new test for the speed (timing tests flake under load), and none in `test_bridges.cpp` (E17 S4 edits
  it). The evidence carries before/after timings and the byte-identical G-code comparison. If the reviewer wants a
  guard: a Catch2 check in `src/slic3r-biz-algorithms/test/` that `intersection_clipped()` gives the same area as
  `intersection()` for a small surface against a plate with many holes (pure ClipperUtils, no PrintObject).

### Optional confirmation run before coding

The per-layer counters (`scripts/boi970-timers.patch`) confirm finding 1 (internal solid count
