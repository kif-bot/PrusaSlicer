# #135 "Bridge algorithm fails" (upstream `prusa3d/PrusaSlicer#14504`): triage on master d61f8241ca

**Verdict:** reproduced. The behaviour is **pre-existing**: 2.9.7 produces the same per-role lengths on layers 17 and 18 to 0.3 mm. It is not a 3.0 regression.

The report has three parts:
- The report calls it a bridge-detection failure, but it is not one. The four strips over the gaps are too narrow to get any infill. They are printed entirely as overhang perimeters, and those perimeters already run across the gap.
- **Defect 1 (real).** In 3 of the 4 gaps, an Arachne inner wall ends **in mid-air**. It is a 4.8 mm open overhang line that stops 1.44 mm short of the far anchor.
- **Defect 2 (minor).** Loops and open lines start 0.02–0.15 mm from the edge of the support, exactly where the overhang begins. This is the reporter's "start point exactly at the bridge start".

## Reproduction

- **Binary.** Master launcher at c15ffa8c86. In the engine and domain libraries, `git diff --stat c15ffa8c86 d61f8241ca` touches only `GCode.cpp` (filament end G-code, #196), `SequentialArrange.*` and `ConfigDefsFDM.cpp`. None of these affects slicing geometry. The binary already contains the E16 #141 commits f9db9bb5e5 and 1cf74815d0. Those only act with `extra_perimeters_on_overhangs`, which is off in this project.
- **The project's own configuration is refused on 3.0.**
  > The configuration of the printer preset "MMU" lists 18 filaments. PrusaSlicer 3.0 loads it as Prusa MK3S & MK3S+ 0.6, which has 1 filament slot, so it cannot be loaded.

  This is the 3.0 filament-slot check, working as designed. The printer is a custom MK3S-based printer with 18 filaments and a 0.6 nozzle. The object uses extruder 3 only.
  - The corpus note "i135 fails with the XL profile" has the same cause: 18 filaments do not fit the printer's slots.
- **Reduced project.** I made a copy with every 18-value vector option reduced to the value of extruder 3 (97 options), `wipe_tower = 0`, `single_extruder_multi_material = 0`, and the object extruder set to 1. Script: `scripts/reduce135.py`. All print settings are unchanged (0.6 nozzle, 0.45 perimeter width, Arachne, 2 perimeters, `overhangs = 1`, aligned seam).
- **Commands:**
  ```
  HOME=<fresh> slic3r-app-launcher --export-gcode --no-binary-gcode -o out.gcode i135-1f.3mf
  HOME=<fresh> prusa-slicer-2.9.7 --export-gcode --binary-gcode=0 -o out.gcode i135-1f.3mf
  HOME=<fresh> prusa-slicer-2.9.7 --export-gcode --binary-gcode=0 -o out.gcode i135-Bridges_fail.3mf
  ```
  The last command uses the original 18-filament project, which 2.9.7 loads.
- **Measurement.** G-code is parsed with G2/G3 arcs split into 0.2 mm chords (arc fitting is on in the profile). The lower layer is the mesh section at the mid-height of the layer below (`scripts/runs135.py`).

### Geometry

- The object is a ring of four sectors (inner R 16, outer R 22.3) separated by four radial gaps.
- At z 3.4 (layer 17) each gap is roofed, except for a rectangular hole of about 6.5 × 3.4 mm.
- So each gap gets two tangential strips, each **about 1.6 mm wide and 6.2–6.7 mm long**. Each strip is anchored on both short ends by the sector faces, so it is a true bridge.
- Total overhang area on layer 17 is 75.8 mm² in 8 strips of about 9.5 mm² each.
- At layer 18 the hole shrinks to a square. The two new strips per gap are 3.4 mm long and get bridge infill there.

### Per-role extrusion length (mm)

| layer | build | Ext. perim. | Perimeter | Overhang perim. | Bridge infill | Solid | Top solid | Sparse |
|---|---|---|---|---|---|---|---|---|
| 17 (z 3.4) | master Arachne | 234.2 | 241.0 | **138.8** | **0** | 53.6 | – | 175.3 |
| 17 | 2.9.7 (1 filament) | 234.2 | 241.0 | 138.8 | 0 | 53.4 | – | 175.0 |
| 17 | 2.9.7 (original 18 filaments, T2) | 234.2 | 241.0 | 138.8 | 0 | 53.4 | – | 175.0 |
| 17 | master **classic** | 235.9 | 248.9 | 180.4 | 0 | 50.9 | – | 169.2 |
| 18 (z 3.6) | master Arachne | 279.5 | 262.2 | 44.8 | 81.2 | – | 69.7 | 173.7 |
| 18 | 2.9.7 (1 filament) | 279.5 | 262.2 | 44.8 | 81.0 | – | 69.8 | 173.5 |

### Measured defects on layer 17 (master, Arachne)

**Dangling inner walls.** Three open Arachne inner walls each:
- start on the sector face, 0.02 mm inside the support edge;
- run 4.80 mm as `Overhang perimeter`;
- **end in mid-air, 1.44 mm from the nearest support**.

| start (mm) | end (mm) |
|---|---|
| (61.03, 41.71) | (59.25, 37.23) |
| (48.15, 61.74) | (52.62, 59.96) |
| (30.57, 54.64) | (28.59, 50.25) |

These are the blue stubs circled in the reporter's third screenshot.

**Loop starts.** All other overhang-carrying loops and lines start on support, but close to its edge:
- the four hole loops, 0.15 mm from the edge;
- the two ring loops, 0.03 mm and 0.22 mm from the edge.

Total unsupported extrusion on the layer is 154 mm.

**Comparisons:**
- **2.9.7:** identical; the same three dangling lines with the same coordinates.
- **Master with `--perimeter-generator classic`:** no line ends in air. The only "in air" end is the 0.06 mm seam closure of a ring loop.

**Pictures (before only):**
- `i135-layer17-master.png`: the whole layer 17 with layer 16 in grey.
- `i135-layer17-18-zoom-master.png`: two gaps on layers 17 and 18. The grey fill is the model section of the layer below and the dashed line is this layer's outline. The blue stubs that stop inside the white gap are defect 1.

## Root cause

**1. No bridge infill on layer 17. This is by design, not a BridgeDetector bug.**
- Each strip is 1.6 mm wide. Two Arachne walls of 0.45 mm on each side (the ring wall and the hole wall) leave no infill area. `BridgeDetector` / `Fill` therefore never see these regions.
- The strips are printed by the perimeters of the ring and of the hole, classified as overhang in `traverse_extrusions()` at `src/libslic3r/src/libslic3r/PerimeterGenerator.cpp:425-563`. The clip against `lower_slices_polygons_cache` (lower slices grown by half the nozzle) is at `PerimeterGenerator.cpp:476-484`, and the cache itself at `:1092`.
- These perimeters run along the strip, from one sector face to the other, which is the bridging direction anyway.
- Layer 18 does get bridge infill (81 mm) in the right direction.
- The E15 hypothesis (BridgeDetector, bridge direction) does not apply.

**2. Arachne odd wall ending over air (the real defect).**
- The strips taper. The hole is not concentric with the arc, so the strip width varies along the span by a few tenths of a millimetre.
- Arachne (`Arachne/WallToolPaths.cpp:520-560`, `SkeletalTrapezoidation`, `min_bead_width = 85%`, `wall_transition_length = 100%`) ends the single middle bead where the width drops below the threshold for one more bead.
- That transition is computed purely from the 2D width. It knows nothing about the layer below, so the end of the bead can fall in mid-air.
- `traverse_extrusions()` then only labels the tail `Overhang perimeter`. For open lines it picks the non-overhang end as the start (`PerimeterGenerator.cpp:490-523`), which is why each stub starts on the sector face and finishes in the air.
- Nothing in the perimeter generator trims or anchors an overhang tail whose free end is unsupported. The classic generator does not produce such lines; it uses closed loops plus gap fill.

**3. Start at the edge of the overhang (minor).**
- The seam placer deliberately inserts a `common` candidate point at each overhang boundary: `project_overhang()` at `src/libslic3r/src/libslic3r/GCode/SeamPerimeters.cpp:115-153`.
- With aligned seams, that point is as good as any other non-overhang point, so it can win. The loop then starts right at the edge, with almost no anchor length before the bridge.
- For the open Arachne lines (defect 2), the start is the line's own endpoint on the sector face (above).

### 2.9.7 comparison

The same code is in `version_2.9.7`:
- `traverse_extrusions()` is at `src/libslic3r/PerimeterGenerator.cpp:422-560`. It differs from master only by the config-access refactor.
- `project_overhang()` is at `src/libslic3r/GCode/SeamPerimeters.cpp:109`.
- The G-code output is identical (table above).

The report itself is from 2.9.2. **Pre-existing, not a regression.**

## Fix options

**A. Trim unanchored overhang tails of open Arachne lines (recommended for defect 1).**
- **Where:** in `traverse_extrusions()` (PerimeterGenerator.cpp, after the clip at `:476-484`), for `!extrusion.is_closed`. When a terminal `ExtrusionPath` is an overhang, its free endpoint is outside `lower_slices_polygons_cache`, and it is longer than about one overhang-flow width, cut it back to the last supported point (or drop it).
- **Keep:** overhang segments between two supported paths, which are true bridges.
- **Owning layer:** libslic3r perimeter generation.
- **Size:** about 30–50 lines plus a Catch2 test of about 80 lines; small to medium.
- **Risks:**
  - It leaves an unextruded sliver (here about 0.7 × 4.8 mm) in an overhanging roof. Arachne does not hand that area to infill.
  - It changes G-code for any open Arachne line ending over air, for example thin fins growing outward. Thin-wall overhangs that legitimately end in air, such as a thin cantilever fin, would lose their tip.
  - So it needs a length or ratio limit, such as trimming only when the tail is a pure cantilever whose far end lies within the island over air. Gate it on `overhangs`.

**B. Extend the tail to the far anchor.**
- Prolong the odd wall along the medial axis until it reaches support.
- Closer to the user's expectation, but it needs medial-axis geometry outside Arachne. **Medium–large; not recommended now.**

**C. Treat narrow, two-side-anchored overhang strips as bridges.**
- Reduce the perimeters there so the strip is bridge-infilled, as layer 18 is.
- This is a behaviour change of the perimeter/infill split. It interacts with the E16 #141 work: `generate_extra_perimeters_over_overhangs()` at `PerimeterGenerator.cpp:796-…` has a similar anchoring analysis.
- **Large; needs-human** (product decision on how sub-2-perimeter-wide bridges should print).

**D. Defect 3 (seam at the overhang edge).**
- In `project_overhang()` (SeamPerimeters.cpp:115-153), place the `common` point one extrusion width back from the overhang start into the supported part, instead of at the boundary.
- **Small** (about 10–20 lines), but it changes seam positions on every model with overhangs, so it needs a corpus diff.
- Optional; low value compared with A.

**Workaround for users:** the classic perimeter generator gives no dangling lines (180 mm overhang perimeters, all anchored at both ends).

**Recommendation:**
- Fix A as the E16 item for #135, with D optional.
- Label **needs-human** only if the owner wants C, that is real bridge infill instead of perimeters in strips narrower than the perimeters.
- The issue's static hypothesis (BridgeDetector, bridge direction) should be corrected in the issue: it is perimeter generation, Arachne.

## Test idea (tests/fff_print, Catch2, not built: no build slot)

**Mesh:**
- Two 10 × 10 × 3 mm blocks, 6 mm apart (gap along X).
- At z 3.0–3.4, a 26 × 10 × 0.4 mm slab on top, with a rectangular hole over the gap.
- The hole is slightly rotated (for example 2°), so that the two strips over the gap taper from about 1.4 to 1.8 mm.

**Config:** 0.6 nozzle, `perimeter_generator = arachne`, `perimeters = 2`, `overhangs = 1`, layer height 0.2, perimeter width 0.45.

**Assertions:**
- Slice, then take the layer at z 3.2 (the first slab layer).
- For every `ExtrusionMultiPath` (open line) in `layer->regions()[0]->perimeters()`, each end point must lie within `lower_slices` grown by the nozzle radius.
- In other words, no open line may end over air.

**Expected result:** fails on master (Arachne). It passes with classic, which is a useful control in the same test.

A G-code-level variant is also possible: parse with `GCodeReader` and check that no `Overhang perimeter` run ends farther than 0.5 mm from the lower layer.


# Fix (round 3): cut back the flanked overhanging tails of open Arachne lines

**Commits** on `epic/16-arachne-overhang-tails`, based on master bed1d7bd2c:
- `63b5c0295d` PerimeterGenerator: Cut back the overhanging tails of open Arachne lines
- `679b70b228` PerimeterGenerator: Test that an open Arachne line does not end over a gap

This is fix option A of the triage above, restricted to tails flanked by held lines after the first two reviews. Defect 3 (the seam at the edge of an overhang) is covered by E39 #315 (#884, merged).

## Change

- **`traverse_extrusions()`** (`PerimeterGenerator.cpp`) cuts back the overhanging tail at a free end of an open Arachne line.
  - What is left is one overhang extrusion width beyond the supported part.
  - "Supported" comes from the same lower slices as the overhang detection (#831).
- **Only a flanked tail is cut back.**
  - **Why:** the layer above sees the model below it, not what was printed, so it takes the cut part of a tail as supported.
    - Between two lines, it bridges the narrow slit the cut leaves.
    - Over a lone thin fin, it would print the whole tail over nothing and without the overhang settings: the cut would only move the cantilever up a layer.
  - **The flank test** (`is_flanked()`):
    - The tail, from the supported part to the free end, is sampled at every perimeter spacing of its length.
    - A sample is flanked when another line of the same island passes within **2 × perimeter spacing** of it, centre to centre, on both its left and its right, in a direction at most **60°** off its normal.
    - The tail is flanked when at least **¾ of its samples** are.
    - **Only a held line counts:** a closed loop, or an open line where its nearest point lies on the lower slices. Another tail hanging in the air does not hold the cut part of this one: the fins of a comb at 0.8 mm keep their tails.
  - **Reasoning for the thresholds:**
    - Two spacings take in the next bead and one a bead's width further.
    - The angle keeps a line that is only ahead of or behind a sample, such as a loop turning around the tip, from counting.
    - The ¾ share allows for the tip running a little past the lines beside it.
  - **Cost:** the other lines are the Arachne extrusions of the island, filtered by bounding box. The lower slices are clipped to the same box. The test only runs for a free tail longer than one overhang width.
  - **Fuzzy skin:** the samples are taken on the line after the fuzzy skin, the one that was clipped into the tail. Its noise can only turn a side away from the normal, which keeps the tail.
- **Unchanged:**
  - a lone single-bead fin, the fins of a comb, or a single bead along an edge, which keep their tails as on master;
  - an overhang between two supported parts, which is a bridge;
  - a line with no supported part, which is kept whole. The defect is fixed only for lines that start on the layer below.
  - closed loops and the classic generator.
- **Support:**
  - The tails are kept in every layer with automatic support, and below `support_material_enforce_layers` otherwise (counted above the raft, as the support does). The function is `PerimeterGenerator::layers_keeping_overhang_tails()`.
  - Under manual support, the default, painted enforcers are ignored, so that the perimeters do not depend on the painting.
- **Invalidation.** `StepsInvalidation.cpp` recomputes the perimeters when a change of `support_material` or `support_material_enforce_layers` changes that number of layers.
  - Switching to or from automatic support therefore recomputes the perimeters of every object.

## Tests

`tests/fff_print/test_perimeters.cpp`. The scenario "An open Arachne line does not end in the air over a gap" measures the first layer of a bar on posts at z 6. Each case compares automatic support, which keeps the tails as master does, with the default manual support. The master runs used the master versions of the three changed sources, swapped into the same build.

| case | master | fix |
|---|---|---|
| bar 1.3 mm over the left post, narrowing to 0.7 mm over the gap | **fails**: tail 4.29 mm | passes: < 0.6 mm, supported parts and bridging loops unchanged |
| the same, support enforced in 5 / 40 layers | **fails**: 4.29 mm above 5 layers | passes: cut above 5, kept in 40 |
| the same on a raft of 3 layers, enforced in 30 / 31 layers (the bar starts at object layer 30) | **fails**: not cut above 30 | passes: cut above 30, kept in 31 |
| bar 1.5 mm on a middle post, narrowing to 0.7 mm towards both free ends | **fails**: 3.26 and 3.23 mm | passes: both < 0.6 mm, the line continuous |
| bar 1.3 mm whose middle wall reaches both posts | passes | passes: still bridges the gap |
| middle wall only over the gap, no supported part | passes | passes: kept whole |
| lone fin 0.5 mm wide, 2 mm high, protruding 3 mm | passes | passes: tail kept as on master |
| comb of three such fins at a pitch of 0.8 mm, joined on the block | passes | passes: tails kept as on master |
| such a fin beside a wall 3 mm wide, 0.3 mm apart, joined on the block | passes | passes: tail kept as on master (flanked on one side only) |
| classic | passes | passes: the same with and without support |
| invalidation test, seven transitions of the support mode and enforced layers | **fails** 4 of 8 assertions | passes |

On master the scenario fails 5 of its 86 assertions, all of them "tail cut back" checks.

Transcripts: `transcripts/repro-{master,fix}.log` and `transcripts/repro2-{master,fix}.log`.

**Layer of the scenario.** The scenario measures object layer 30, the first bar layer with or without a raft (z 6.2 without one).

**Width of the middle-post bar.** It was 1.3 mm in the first build of round 2. Over a length of 8 mm, Arachne printed that width with two widened beads of 0.67 mm and no middle bead, so there was no open line on either build, and the case failed on its precondition. 1.3 mm is at the boundary between two and three beads; the two-post bar happens to get three. At 1.5 mm the middle bead is there, and the flank test was not changed.

**Tags and ctest at the fix:**

| run | result |
|---|---|
| `[Perimeters]` | 20 cases, 612 assertions, pass |
| `[Bridging]` | 15 cases, pass |
| `[Seams]` | 49 cases, pass |
| `[SupportMaterial]` | 19 cases, pass |
| `[ExtrusionEntity]` | 6 cases, pass |
| `[PrintApply]` | 11 cases, pass |
| `ctest -j4` | 22/22 pass |

## Effect on the G-code

**Method:**
- Slices with `slic3r-app-launcher --export-gcode --no-binary-gcode`, master against the fix, with a fresh HOME each (`scripts/run135.sh`).
- The comparison ignores the `generated by` line, the `"time"` lines and every UUID (the config and material ids differ between any two slices).
- Measured with `scripts/post135.sh` (`transcripts/summary.txt`, `transcripts/post135.txt`).

**i135, the reduced one-filament project** (its own config: Arachne, manual support):
- The three walls ending in the air on layer 17 (z 3.4):
  - master: 4.50 mm of overhang each, ending 1.44 mm from the layer below;
  - fix: 0.45 mm each, ending 0.75 mm from the layer below.
- They are flanked by the loops bridging the strips.
- Overhang perimeter goes from 185.6 to 173.5 mm (−12.1 mm). No other role changes.
- Only layer 17 changes; the other differing lines are the M73 progress and the totals. Filament is 4.97 → 4.96 g, and time 26m 20s → 26m 19s.
- Diff: `excerpts/i135-arachne-z3.4.diff`.
- Pictures:
  - `images/i135-layer17-18-zoom-master.png`: the long blue stubs stop in the white gap;
  - `images/i135-layer17-18-zoom-fix.png`: the short stubs.

**Probes that change** (STL from `scripts/gen135.py`, the XL set of the E15 corpus, `--perimeter-generator arachne`):

| probe | tails master → fix | Overhang perimeter master → fix |
|---|---|---|
| `p-narrowing-bar` (the scenario's bar) | 4.29 → 0.45 mm | 23.5 → 19.7 mm |
| `p-middle-post-bar` (1.5 mm, free tails at both ends) | 3.26 and 3.23 → 0.45 and 0.45 mm | 41.6 → 36.1 mm |

Diffs: `excerpts/p-narrowing-bar-z6.2.diff` and `excerpts/p-middle-post-bar-z6.2.diff`.

**Identical**, after the filter:
- **i135** with `--perimeter-generator classic`, and i135 Arachne with `--support-material everywhere` (tails kept: 4.50 mm on both).
- **Lone fins** 0.5 mm wide protruding 1, 2, 3 and 5 mm: their tails of 0.55, 1.55, 2.55 and 4.55 mm are kept. `excerpts/p-fin-3mm-z6.2.gcode` is the first fin layer, the same on both builds.
- **Combs** of 3 and 5 such fins at a pitch of 0.8 mm, joined by a root on the block (`p-comb-3`, `p-comb-5`): all fins keep their tails of 2.55 mm. `excerpts/p-comb-3-z6.2.gcode` is the first fin layer, the same on both builds.
- **A fin beside a wall 3 mm wide**, 0.3 mm apart, joined by a root (`p-fin-beside-wall`): the fin keeps its tail of 2.55 mm.
- **Thin walls** 0.5 mm wide leaning 1.0 and 2.0 mm per layer: tails of up to 0.55 and 1.55 mm per layer are kept, as they are lone beads.
- **A middle wall lying only over a gap** (`p-wall-over-gap-only`).
- **The corpus:**
  - i141, i142, i143, i146, i150 and i162 with the XL set;
  - i147, i149 and i153 with their own configs.
- **i140** writes binary G-code from its own config.
  - `scripts/bgcode_blocks.py` shows that only the file metadata and slicer metadata blocks differ.
  - Both are the same with the time and the random ids taken out, and every G-code block is byte-identical (`transcripts/i140-blocks.txt`).

## Needs a print test

The fix removes 4.5 mm of extrusion hanging in the air at three places in the reporter's project and leaves a 0.45 mm stub. It leaves an unextruded sliver of about 0.45 × 4 mm in each strip, which the next layer bridges between the loops beside it. Whether that prints better than the dangling wall is not measured.

## Scripts

- `run135.sh`: build, tests and slices of master against the fix on the build server. `B` is the build dir, named `build`.
- `gen135.py`: the probes as STL (`python3 -B`, with trimesh).
- `post135.sh`, `tails135.py`, `roles.py`, `gcodeparse.py`, `runs135.py`: measurement.
- `bgcode_blocks.py`: block comparison of binary G-code.
- `plot135.py`: the pictures.
- `reduce135.py`: the one-filament reduction from the triage.
