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

# Fix: cut back the overhanging tails of open Arachne lines

**Commits** on `epic/16-arachne-overhang-tails`, based on master 0bdc35f710:
- `81104e2ca9` PerimeterGenerator: Cut back the overhanging tails of open Arachne lines
- `0ec0ec1259` PerimeterGenerator: Test that an open Arachne line does not end over a gap

This is fix option A of the triage above. Defect 3 (the seam at the edge of an overhang) is left to E39 #315.

## Change

- **`traverse_extrusions()`** (`PerimeterGenerator.cpp`) cuts back the overhanging tail at a free end of an open Arachne line.
  - What is left is one overhang extrusion width beyond the supported part. That is about what an extrusion holds over its anchor, as the overhangs of a sloped thin wall do.
  - "Supported" comes from the same lower slices as the overhang detection (#831): grown by half the nozzle, without the parts too thin to print.
- **Unchanged:**
  - an overhang between two supported parts: it is a bridge;
  - an open line with no supported part at all: it is kept whole;
  - closed loops;
  - the classic generator, which does not produce such lines.
- **Support.** The support is not in the lower slices, so the tails are kept with automatic support ("Everywhere") and when `support_material_enforce_layers` > 0, where the support may hold them.
  - The default, manual support ("EnforcersOnly"), cuts them back.
  - Painted enforcers are deliberately not considered: the perimeters would then depend on the painting.
  - The decision is `PerimeterGenerator::keeps_overhang_tails()`.
- **Invalidation.** `StepsInvalidation.cpp` recomputes the perimeters when a change of `support_material` or `support_material_enforce_layers` switches `keeps_overhang_tails()`.
  - Other support changes invalidate only the support, as before.

## Tests

`tests/fff_print/test_perimeters.cpp`:
- **Scenario** "An open Arachne line does not end in the air over a gap" `[Perimeters][Arachne]`.
  - **Mesh:** two posts 8 mm wide and 6 mm high, 10 mm apart, joined by a bar 0.4 mm thick. The bar is 1.3 mm wide over the left post and narrows to 0.7 mm at the right post.
  - **What Arachne does:** it prints the bar with a loop and a single middle wall. The wall starts on the left post and ends over the gap, where the bar gets too narrow.
  - **Assertions:**
    - with automatic support, the wall runs out over the gap (> 2 mm);
    - with the default manual support, the tail is < 0.6 mm;
    - the supported parts of the lines and the overhangs of the loops bridging the gap are unchanged.
  - **Guards:**
    - a bar 1.3 mm wide everywhere: its middle wall reaches both posts and still bridges the gap, identical with and without support;
    - the classic generator: identical with and without support.
- **Test case** "Switching the automatic support recomputes the perimeters only if it keeps the overhang tails" `[Perimeters][PrintApply]`. It walks through None, Everywhere, Everywhere + enforced layers, enforced layers only and EnforcersOnly, and checks whether `posPerimeters` was invalidated.

**Results** (`transcripts/`). The master runs used the master versions of the three changed sources, swapped into the same build:

| | master | fix |
|---|---|---|
| reproducer | **fails**: tail 4.29 mm after a 7.55 mm supported part (`repro-master.log`) | passes |
| invalidation test | **fails**: switching to and from Everywhere keeps `posPerimeters` (`repro2-master.log`) | passes |

Tags and full ctest at the fix:

| run | result |
|---|---|
| `[Perimeters]` | 20 cases, 546 assertions, pass |
| `[Bridging]` | 15 cases, pass |
| `[Seams]` | 45 cases, pass |
| `[SupportMaterial]` | 19 cases, pass |
| `[ExtrusionEntity]` | 6 cases, pass |
| `[PrintApply]` | 11 cases, pass |
| `ctest -j4` | 22/22 pass |

## Effect on the G-code

Slices with `slic3r-app-launcher --export-gcode --no-binary-gcode`, master against the fix, with a fresh HOME each (`scripts/run135.sh`). Measured with `scripts/post135.sh` (`transcripts/post135.txt`).

**i135, the reduced one-filament project (its own config: Arachne, manual support):**
- **Tails.** The three walls ending in the air on layer 17 (z 3.4):
  - master: 4.50 mm of overhang each, ending 1.44 mm from the layer below;
  - fix: 0.45 mm each, ending 0.75 mm from the layer below.
  - Their supported parts are unchanged.
- **Per role.** The only role that changes is Overhang perimeter: 185.7 → 173.6 mm (−12.1 mm, the three tails).
  - Filament: 1665.04 → 1664.42 mm (4.97 → 4.96 g).
  - Time: 26m 24s → 26m 23s.
- **Layers.** Only layer 17 changes. The other lines that differ are the M73 progress lines, the header (time, config ids) and the totals.
- **Pictures:**
  - `images/i135-layer17-18-zoom-master.png`: the long blue stubs stop in the white gap.
  - `images/i135-layer17-18-zoom-fix.png`: the short stubs at (48.5, 61.7) and (30.3, 54.1).
- **Guards**, identical G-code apart from the 6 header lines (timestamp, config ids):
  - i135 with `--perimeter-generator classic`;
  - i135 Arachne with `--support-material everywhere` (the tails are kept: 4.50 mm on both).

**Corpus, 8 Arachne models** (`--perimeter-generator arachne`; a 3MF with its own config, otherwise the XL set of the E15 corpus; manual support unless the project sets otherwise):
- **No change:** i141, i142, i143, i146, i150, i153 and i162 have identical G-code apart from the 6 header lines.
  - None of them has an open Arachne line ending over air with a supported part.
  - i153 has support in its own config.
- **i140** writes binary G-code from its own config, so the text comparison does not apply.
  - `scripts/bgcode_blocks.py` shows that only the file metadata and slicer metadata blocks differ, which hold the time and config ids; every G-code block is byte-identical (`transcripts/i140-blocks.txt`).
  - The note in the first run that i140 "produced no G-code" was this binary output.

## Needs a print test

The fix removes 4.5 mm of extrusion hanging in the air at three places in the reporter's project and leaves a 0.45 mm stub. Whether the strip prints better without the dangling wall, and whether the unextruded sliver it leaves (about 0.45 × 4 mm per strip) matters, is not measured.

## Scripts

- `run135.sh`: build, tests and slices on the build server.
- `post135.sh`, `tails135.py`, `roles.py`, `gcodeparse.py`, `runs135.py`: measurement.
- `plot135.py`: pictures; the extra argument names the build in the title.
- `bgcode_blocks.py`: block comparison of binary G-code.
- `reduce135.py`: the one-filament reduction from the triage.
