# #284: bad_alloc in the seam placer at G-code export

Memory values are binary units (GiB = 2^30 bytes, MiB = 2^20 bytes); the address-space limit is 24 GiB.

Phase A (reproducer, cause, fix proposal) first; Phase B (the fix, measured) is [at the end](#phase-b-the-fix).

Generated models only. The reporter's file was not used. Builds:

- **3.0:** master 3eb457e631, Release. No seam placer file differs from master in the tested tree.
- **2.9.7:** the public tag, Release, with its own `PrusaResearch.ini`. Each 2.9.7 G-code header was checked for
  `printer_settings_id = Original Prusa i3 MK3S & MK3S+` (see `results/run3/headers.txt`).

Every run had a timeout, a 24 GiB address-space limit (`RLIMIT_AS`, `scripts/bounded.py`) and a 20 GiB memory cgroup.
RSS and VmSize of the process were sampled every second (`<label>.rss`: seconds, RSS MiB, VmSize MiB).
Settings: MK3S 0.4, 0.20 mm QUALITY, Generic PLA, no arc fitting, no skirt.

## Summary

- **Reproducer:** `models/bin_s24_h60.stl`, a 5x5 bin with 48 slot halves per cell, 60 mm high. It is one island
  with about 1,140 holes on every layer. Both runs use the same 24 GiB address-space limit:
  - 3.0 fails: `slicing failed: std::bad_alloc` during `SeamPlacer: init`, at 24.0 GiB VmSize and only 13.6 GiB RSS.
  - 2.9.7 finishes, at 16.9 GiB VmSize and 12.0 GiB RSS.
- **Root cause, pre-existing in 2.9.7 too:** the seam placer allocates memory that grows with the square of the number
  of holes in an island. `Geometry::Extrusion::Extrusion()` (`src/libslic3r/src/libslic3r/GCode/SeamGeometry.cpp:141`)
  copies a bounding box of the island contour and of every hole of the island into each external perimeter of that
  island (`island_boundary_bounding_boxes`, lines 153–158).
  - An island with H holes has about H+1 external perimeters, so one layer holds about (H+1)² boxes of 40 B.
    `get_perimeters()` (`SeamPlacer.cpp:30`) then holds all layers of an object at once
    (`Geometry::get_extrusions()`, `SeamGeometry.cpp:244`).
  - `project_to_geometry()` (`SeamGeometry.cpp:265`) also scans all H+1 boxes for every perimeter, so time is
    O(H²) per layer as well.
  - 2.9.7 has the same code (`src/libslic3r/GCode/SeamGeometry.cpp`, `Extrusion::Extrusion`).
- **Why 3.0 fails where 2.9.7 finishes: address space, not physical memory.** The 3.0 command line starts about 3x as
  many threads: 103 against 32. Each thread that allocates gets its own glibc malloc arena, and each arena reserves
  64 MiB heaps, which count against the address-space limit.
  - At 3 s, 3.0 holds 100 arena heaps (6.3 GiB of address space), against 29 (1.8 GiB) on 2.9.7.
  - The seam placer memory lands in those thread arenas in 3.0; on 2.9.7 it lands in the main heap.
  - After it is freed, 3.0 keeps it resident: RSS 10.7 GiB with 3.4 GiB in use, until a `malloc_trim()`. 2.9.7 returns
    it at once (RSS 8.4 → 2.5 GiB).
- **Fix proposal (not implemented):**
  1. Keep one bounding box list per island instead of per perimeter. This removes the quadratic term: about 9 GiB
     → about 10 MiB on the 40 mm bin, and an estimated 13 GiB less on the 60 mm bin.
  2. On the 3.0 side, reduce the threads that the command line starts for rendering, or cap the arenas.

  Details are below.

## Reproducer and scaling curve

Peak values over the whole run (`results/peaks.tsv`, from `scripts/peaks.py`). All runs use the same 24 GiB
address-space limit.

| model | what varies | 3.0 RSS | 3.0 VmSize | 2.9.7 RSS | 2.9.7 VmSize |
|---|---|---|---|---|---|
| cell_s24 x25 instances | one cell, 25 instances | 2.5 | 9.2 | 1.1 | 3.1 |
| bin_s6 (20 mm) | 12 slot halves per cell | 2.8 | 9.2 | 1.7 | 3.5 |
| bin_s12 (20 mm) | 24 slot halves per cell | 4.5 | 11.3 | 2.8 | 4.2 |
| bin_s24_h10 | 48 slot halves per cell (~1,100 holes), 50 layers | 4.4 | 11.1 | 2.9 | 4.3 |
| bin_s24 (20 mm) | 100 layers | 7.0 | 14.9 | 4.8 | 6.8 |
| bin_s24_h40 | 200 layers | 12.0 | 22.3 | 8.4 | 11.6 |
| **bin_s24_h60** | 300 layers | **13.6, bad_alloc** | **24.0 (limit)** | 12.0 | 16.9 |
| holes_16 (576 round holes, 16 segments) | vertex density | 5.6 | 12.4 | 3.8 | 4.7 |

Values are in GiB. 3.0 is from run4 and 2.9.7 from run3; the bin_s24_h60 row on 2.9.7 is from run3.

What drives it:
- **Holes per island:** quadratic in H.
- **Layers:** linear.
- **Perimeter count:** no effect, because only external perimeters are used. bin_s24 with 6 perimeters: 7.2 GiB
  against 6.9 GiB.
- **Seam position:** no effect. Aligned, rear, random and nearest are all 6.9 GiB RSS on bin_s24, so the visibility
  mesh is not the cause.
- **Instances:** no effect. 25 instances of one cell are one object, so the seam data exists once.
- **Vertex density:** holes_128 is only slow in "Bridge over infill" (6 minutes; a separate item, see the end), not
  in the seam placer.

Note on the bed: the 3.0 runs use the MK3S bed with `--center 125,105`. The 2.9.7 runs use a 400 mm square bed,
because the bins are 209.5 mm wide and 3.0 does not take the 2.9.7 `--bed-shape` form (run3, exit 104). The bed does
not enter the seam placer.

## Where the seam placer memory goes

`scripts/seam-instrumentation.patch` is a temporary patch, never committed. It logs RSS, malloc in-use
(`mallinfo2`) and element counts after each step of `Placer::init` and `get_perimeters()`. The lines are in
`results/phase-lines.txt`. Malloc in-use, in MiB, on 3.0:

| step | bin_s24 (100 layers) | bin_s24_h40 (200 layers) | holes_16 |
|---|---|---|---|
| init start | 1,929 | 3,089 | 1,879 |
| after `get_extrusions()` | **6,174 (+4,245)** | **12,051 (+8,962)** | 2,904 (+1,025) |
| after `get_layer_infos()` | 6,341 (+167) | 12,404 (+353) | 3,555 (+651) |
| after `project_to_geometry()` | 6,349 | 12,422 | 3,559 |
| after `create_perimeters()` | 6,486 (+137) | 12,712 (+290) | 3,654 (+95) |
| `get_perimeters()` returned | 2,066 | 3,379 | 1,974 |
| after `precalculate_seams()` | 2,181 | 3,622 | 2,031 |
| RSS before / after `malloc_trim(0)` | 6,505 / 2,486 | 10,808 / 3,732 | 4,922 / 2,727 |

Element counts on bin_s24_h40:
- 228,200 external perimeters (1,141 per layer, one island);
- 3.87 M perimeter points, which is only about 60 MiB of points;
- 2.29 M seam candidate points after `create_perimeters()`.

The `get_extrusions()` step matches the quadratic box copy: 1,141² boxes × 40 B × 200 layers ≈ 10.4 GiB, against
9.0 GiB measured. Some layers, at the bottom and the top, have fewer holes. On bin_s24 the estimate is
1,081² × 40 B × 100 ≈ 4.7 GiB, against 4.2 GiB measured.

2.9.7 shows the same jump at the same step: RSS 2.2 → 8.4 GiB inside `SeamPlacer: init` on bin_s24_h40, and back
to 2.5 GiB after it
(`results/run3/samples/297-bin_s24_h40.rss`). The defect is pre-existing.

## Address space: 3.0 against 2.9.7

| at 3 s (cell_s24 x25) | 3.0 | 2.9.7 |
|---|---|---|
| threads | 36 unnamed launcher + 32 `llvmpipe` + 31 `slic3r_tbb` + 1 disk (≈ 103) | 31 `slic3r_tbb` + 1 main |
| malloc arena heaps (64 MiB each) | 101 (6.3 GiB) | 30 (1.9 GiB) |
| VmSize | 7.9 GiB | 2.5 GiB |

The thread names and the map classification are in `results/run5/samples/*.threads.*` and
`results/maps/summary.txt` (`scripts/mapsnap.py`, `scripts/maps_summary.py`).
- `llvmpipe` is the Mesa software renderer. The 3.0 command line initializes the renderer (the log shows the OpenGL
  context), and on this machine the driver starts one thread per CPU (32).
- A real GPU driver starts other threads. The arena effect stays: every thread that allocates gets an arena, up to
  8 per CPU.
- The seam placer runs inside the 3.0 slicing worker (`BackgroundProcess`), so its memory goes into a thread arena.
  At the bin_s24 peak, 3.0 holds 179 arena heaps (11.2 GiB) and a 0.2 GiB main heap. 2.9.7 holds 27 arena heaps and a
  4.2 GiB main heap, which it gives back right after.

Diagnostics on 3.0. Peak VmSize / RSS, in GiB:

| run | bin_s24 | bin_s24_h60 (24 GiB limit) |
|---|---|---|
| default | 14.9 / 7.0, 57 s | **24.0 / 13.6, bad_alloc**, 81 s |
| `MALLOC_ARENA_MAX=1` | 8.3 / 5.9, 99 s | |
| `MALLOC_ARENA_MAX=2` | 9.2 / 6.3, 58 s | 21.0 / 15.7, finishes in 240 s |
| `MALLOC_ARENA_MAX=32` | | 23.4 / 16.8, finishes in 109 s |
| `taskset -c 0-3` (19 threads) | 9.4 / 5.8, 73 s | |
| `LP_NUM_THREADS=0` (no llvmpipe threads; 36 threads, 38 arenas at start) | | 23.1 / 16.8, finishes in 100 s |

- The thread count and the arena reservations explain why 3.0 fails first: 5–6 GiB more address space before slicing
  starts.
- Capping them alone only buys about 1 GiB of margin on the 60 mm bin, and a hard cap costs time (`MALLOC_ARENA_MAX=2`
  takes 3x longer).
- The quadratic seam term is what reaches the limit.

## Fix proposal (Phase B, not implemented)

1. **Main fix, both versions:** compute the island boundary boxes once per `LayerIsland` in
   `get_external_perimeters()`. Store them per layer next to the extrusions, and let `Extrusion` refer to them, with an
   index or a `std::span`, instead of holding a copy. Keep the closest-box lookup but make it sublinear, using an
   AABB tree or `LinesDistancer` over the island's boxes, or sort by the perimeter's bounding box first. This also
   removes the O(H²) time in `project_to_geometry()`.

   Expected savings, from the breakdown above:
   - `get_extrusions()` goes from +9.0 GiB to the perimeter polygons only (≈ 0.1 GiB) on bin_s24_h40. That is about
     13 GiB less on bin_s24_h60 (estimated).
   - Seam init then adds about 1 GiB in total on these models, for layer infos and candidates. The 60 mm bin should
     peak at about 12–13 GiB VmSize on 3.0, against 24 GiB now. It is at 10.7 GiB VmSize when the seam placer starts.

   Test: a unit test with an island of many holes, checking that the projected polygons are unchanged; the corpus
   G-code must stay byte-identical.
2. **Optional, cheaper, does not replace 1:**
   - Build and project the extrusions one layer at a time (`get_extrusions()` → `project_to_geometry()` per layer),
     so only one layer's extrusions are alive at once.
   - Call `malloc_trim(0)` after `Placer::init`. That gives back the 7 GiB that 3.0 keeps resident: RSS on
     bin_s24_h40 drops from 10.8 to 3.7 GiB.
3. **3.0 address space, separate follow-up:** do not create the render context, and with it the driver threads, for
   command-line slicing that renders no thumbnails. Or cap the malloc arenas at start (`mallopt(M_ARENA_MAX, …)`) at
   a measured value; 32 kept the time (109 s against 81 s). This needs its own measurement on a GPU driver.

## Other findings (not #284)

- holes_128 (576 round holes with 128 segments each) takes 6 minutes in "Bridge over infill"
  (`PrintObject.cpp`, from `Bridge over infill - Start` to `Directions and expanded surfaces computed`). The seam
  placer takes 17 s of it. Worth its own issue.

## Files

- `scripts/`:
  - `gen_models.py` (from `evidence/33-triage`) and `gen284.py`: the generated models.
  - `bounded.py`: limits and sampling. `mapsnap.py`: maps and thread names. `maps_summary.py`: map classification.
    `peaks.py`: the peak table.
  - `seam-instrumentation.patch`: the temporary logging.
  - `run1.sh` … `run5.sh`: the jobs. `BUILD` and `PS297` point to the 3.0 build and the 2.9.7 binary. The 2.9.7
    profile is `resources/profiles/PrusaResearch.ini` from the public 2.9.7 tag.
- `results/runN/`:
  - `runs.jsonl`: exit code, time, peak RSS by rusage, bad_alloc.
  - `samples/`: RSS/VmSize every second; for runs 3–5 also `.ts`, every 0.5 s with the thread count, and the thread
    names.
- Void runs:
  - run2's 2.9.7 part used a profile setup that did not load MK3S (the #943 mistake). It is replaced by run3, whose
    numbers agree within 10%.
  - run3's 3.0 part failed on `--bed-shape` and was rerun as run4.
- `results/phase-lines.txt`: the seam placer and export lines of the 3.0 logs, with the instrumented ones (`SEAM284`).
- `results/maps/summary.txt`: map classification at start and at peak.
- `models/`: `bin_s24_h60.stl` (the reproducer), `bin_s24.stl`, `cell_s24.stl`, `index.json`, and `sha256.txt` for all
  generated models. Run `python3 -B scripts/gen284.py <dir>` with trimesh and manifold3d to regenerate them.

## Phase B: the fix

Commit 126bc156e6 on master 3eb457e631: "SeamGeometry: Keep one list of boundary boxes per island".
- **Shared boxes:** `Geometry::IslandBoundary` holds the island boundary, the bounding boxes of its contour and holes,
  and a KD tree over their minimum corners. `get_external_perimeters()` makes one per island, and every external
  perimeter of the island holds a `std::shared_ptr` to it.
- **Lookup:** `IslandBoundary::pick_closest_bounding_box()` replaces the scan over all boxes in
  `project_to_geometry()`, with the same result:
  - `bounding_box_distance(a, b) >= |a.min - b.min|`, so the box with the nearest minimum corner gives an upper
    bound d.
  - Every box at most d away has its minimum corner within d of the query, plus a margin for rounding, and only those
    boxes are measured.
  - Equal distances go to the lowest index, as in the linear scan.
  - Islands with up to 16 boxes use the linear scan.
- **Proposal 2 not done:** proposal 2 (one layer at a time) is left out. After the fix the extrusions of all layers
  hold only their polygons, about 0.1 GiB on the 40 mm bin.

Build, tests and corpus (`scripts/phaseB.sh`, `results/phaseB/summary.txt`):
- `[SeamGeometry]`: 819 assertions in 8 test cases, including the two new ones. `[Seams]`: 51 test cases.
  ctest: 22/22, under Xvfb.
- New test "Island boundary picks the box the linear search picks": 651 boxes (the contour, a 20 x 20 grid of holes, 200 random holes, and 50 duplicate holes
  for equal distances), 3,303 query boxes. The pick must equal the linear search in index and distance, and some
  queries must have equally distant boxes.
- New test "External perimeters of an island share its boundary boxes": a sliced plate with 8 x 8 square holes. The
  test checks four things:
  - one `IslandBoundary` per island on every layer;
  - 65 perimeters sharing it;
  - one box per hole plus the contour;
  - the projection equals the one from the linear search.
- Seam corpus (`scripts/corpus.sh`): 45 G-codes from master and from the fix, all byte-identical
  (`results/phaseB/compare.md`, after dropping the generator line, the time and the UUIDs). The corpus covers:
  - the generated bin_s6, holes_16 and cell_s24 x9 on MK3S;
  - eight test models on CORE One (20mm_cube, A, cube_with_hole, cube_with_concave_hole, frog_legs, extruder_idler,
    overhang, V);
  - each with the seam aligned, rear, random and nearest;
  - plus the seam test project.

Memory and time, master against the fix. Both use the same 24 GiB address-space limit and 20 GiB cgroup, on MK3S
(`results/phaseB/runs.jsonl`, `samples/`, `phase-lines.txt`):

| model | master VmSize / RSS | fix VmSize / RSS | master / fix total time | master / fix seam init |
|---|---|---|---|---|
| bin_s6 | 8.8 / 2.7 | 8.8 / 2.4 | 8 / 8 s | 0.4 / 0.2 s |
| bin_s12 | 11.1 / 4.3 | 10.2 / 3.6 | 15 / 15 s | 1.1 / 0.5 s |
| bin_s24 | 14.5 / 6.8 | 10.5 / 4.1 | 22 / 20 s | 4.9 / 2.7 s |
| bin_s24, 40 mm | 21.7 / 11.9 | 13.4 / 6.1 | 45 / 40 s | 10.6 / 5.9 s |
| **bin_s24, 60 mm** | **23.8 / 13.4, bad_alloc** | **15.0 / 7.9, finishes** | 47 s (failed) / 61 s | - / 9.7 s |
| holes_16 | 12.5 / 5.6 | 11.6 / 5.0 | 26 / 24 s | 2.2 / 1.1 s |

Values are in GiB.

- The 60 mm bin finishes with 9 GiB of address space to spare. The rest of its 15.0 GiB is mostly the 3.0 baseline of
  malloc arenas for the extra threads, which is #971.
- The fix gave less than the Phase A estimate of 12–13 GiB, because that estimate did not include the baseline.

## Phase B, review round 1

The fix round is commit 6f11c30b42, on top of 126bc156e6. Its job is `scripts/round1.sh`, with the results in
`results/phaseB-r1/`. To rerun from the evidence alone, use `scripts/rerun.sh`: it needs only a master and a fix
launcher, the generated models (`scripts/gen284.py`, checked by `models/sha256.txt`) and the source tree's test
models. The earlier jobs moved one build tree between commits with patches that are not part of the evidence; that is
equivalent to building the two commits.

- **Code:**
  - The KD tree is built only for islands with more than 16 boxes. The limit is now
    `IslandBoundary::linear_search_limit`.
  - A null island is asserted, both where the extrusion is made and where it is used.
  - A comment states that the boundary is kept by reference while the boxes are computed once.
- **New test:** "Island boundary picks the box the linear search picks at the threshold" covers 15, 16, 17 and 18
  boxes. It includes boxes of zero width, zero height and zero size, and a query whose nearest minimum corner belongs
  to a much worse box.
- **Build:** incremental. `[SeamGeometry]`: 2,897 assertions in 9 test cases. `[Seams]`: 3,388 assertions in 52 test
  cases. ctest: 22/22.
- **Large bins:** these islands have more than 1,000 holes, so they use the KD tree. bin_s12, bin_s24 and bin_s24_h40
  were sliced with master 3eb457e631 and with the fix, with the seam aligned, nearest, rear and random, on MK3S, each
  run bounded (24 GiB address space, 20 GiB cgroup). All **12 of 12 G-codes are byte-identical** after dropping the
  generator line, the time and the UUIDs (`compare-large.md`). `sha256-normalized-*.txt` holds the hashes of the
  normalized G-codes; the G-code files themselves are not kept.
- **Heap in use, a machine-independent measure** (`heap-master.txt`, `heap-fix.txt`): malloc in-use (`mallinfo2`)
  around `get_extrusions()` on bin_s24_h40 (200 layers, 228,200 external perimeters). It comes from the temporary
  instrumentation (`scripts/seam-instrumentation.patch`), built once on master's `SeamGeometry`
  (`scripts/seamgeometry-to-master.patch`) and once on the fix, then reverted.

  | | before `get_extrusions()` | after | growth |
  |---|---|---|---|
  | master | 3,089 MiB | 12,051 MiB | **+8,962 MiB** |
  | fix | 3,089 MiB | 3,138 MiB | **+49 MiB** |

  The whole `get_perimeters()` step peaks at +9,623 MiB on master and at +710 MiB with the fix. Unlike peak RSS or
  VmSize, this does not depend on the CPU count or the allocator's arenas.
