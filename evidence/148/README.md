# #148 "Perimeters are not supported by infill bridging if they are differing extruders" (upstream `prusa3d/PrusaSlicer#14136`): triage on master d61f8241ca

**Verdict:** reproduced. The behaviour is **pre-existing**: 2.9.7 has the same geometry and the same unsupported spans. It is not a 3.0 regression.

**What happens:**
- A volume with another perimeter extruder starts inside the body of a second volume.
- The two volumes are not merged for perimeter generation, so both get their own walls at the boundary between them: the new part, and the lower region around the hole it leaves.
- Neither region sees a top or bottom surface there, so nothing solid, bridged or densified is put underneath.
- About 90% of the new walls are printed over the gaps of 15% supportcubic infill, which is at its sparsest there.

**Workaround:** the existing option `interface_shells` already removes the defect completely. It costs +4% filament and +5% print time on this board.

## Reproduction

- **Binary.** Master launcher c15ffa8c86. In the engine and domain libraries, `git diff --stat c15ffa8c86 d61f8241ca` touches only `GCode.cpp` (filament end G-code), `SequentialArrange.*` and a tooltip in `ConfigDefsFDM.cpp`. None of these affects geometry.
- **Project's own configuration.** It loads and slices on master:
  - Original Prusa MK4S MMU3 0.4, 0.20mm SPEED, 5 filaments.
  - `fill_pattern = supportcubic` at 15%, Arachne, 2 perimeters, `interface_shells = 0`, `wipe_tower = 1`.
  - 96 instances on **6 beds**, giving `out_bed1.gcode` … `out_bed6.gcode`.
  ```
  HOME=<fresh> slic3r-app-launcher --export-gcode --no-binary-gcode -o out.gcode i148-metikoro….3mf
  ```
- **The corpus note "i148 fails with the XL profile".** Not reproduced with the project's own configuration; it slices fine. The likely reason is the same filament-slot check as #135: 5 filaments on a profile with fewer slots. This was not run against the XL profile here.
- **2.9.7 needs a reduced project.** 2.9.7 **crashes on the full 6-bed project**: exit 139 after "gcode path conflicts found between WipeTower and mk2501-m-board". This is a 2.9.7-only problem, not followed up. For a like-for-like comparison I made a copy that keeps only object 1, the board on bed 1 (`scripts/only_object.py SRC DST 1`). Master's bed-1 G-code of the full project and of the board-only copy are identical in every per-role length checked.
- **Measurement** (`scripts/support148.py`):
  - The G-code is parsed with G2/G3 arcs split into chords.
  - The extrusions of layer N−1 (all tools, wipe tower excluded) are buffered by half their `;WIDTH`.
  - For each extrusion of tool T on layer N, I measure the length lying outside that footprint ("over air") and the longest contiguous unsupported stretch of each run.

### The board (bed 1), defect layers named in the report

Tool numbers below are G-code tools: T1 = extruder 2 (frame body), T2 = extruder 3 (label, danger marks, player lines), T4 = extruder 5.

| layer | build | tool / role | length mm | over air | longest unsupported run |
|---|---|---|---|---|---|
| z 1.4 (first layer of the extruder-3 crosses) | master | T2 ext. perimeter | 366.7 | **90%** | |
| | | T2 perimeter | 343.0 | **90%** | |
| | | T2 all | | | **21.4 mm** (mean 4.8) |
| | | T1 perimeters, all (the over-air part is the walls around the cross holes) | 3301.6 | 21% (712 mm) | 20.0 mm |
| | 2.9.7 | T2 ext. perimeter / perimeter | 366.7 / 343.0 | 90% / 90% | 18.6 mm |
| | master `--interface-shells` | T2 ext. perimeter / perimeter | 366.7 / 343.0 | **0%** (on T1 top solid) | 0 |
| | | T1 perimeters | | 0–1% | |
| z 10.8 (extruder-3 dots and extruder-5 ring start) | master | T2 ext. perimeter / perimeter | 21.6 / 13.9 | 92% / 82% | 7.2 mm |
| | | T4 ext. perimeter / perimeter | 7.2 / 4.7 | 75% / 64% | 2.0 mm |
| | 2.9.7 | T2 | 21.7 / 13.9 | 92% / 83% | 7.2 mm |
| | master `--interface-shells` | T2 | | 0% | 0 |

What lies below at z 1.2:
- Only T1 sparse infill: supportcubic, cells about 11 mm.
- T1 perimeters elsewhere.
- No solid infill under the crosses. Top solid infill exists only elsewhere: 757 mm.
- No bridge infill anywhere on z 1.4. The next-layer T1 bridge infill at z 1.6 (724 mm) is for T1's own top surfaces.

**Cost of the workaround** (board only, master):

| | filament | print time |
|---|---|---|
| without interface shells | 115.21 g | 4 h 41 m |
| with `interface_shells = 1` | 119.79 g (+4.0%) | 4 h 56 m (+5.4%) |

**Side observation (not this bug):** 2.9.7 prints the frame's sparse infill on layers z 1.4 and z 10.8 with T2. Master prints it with T1. This is the wiping and infill-extruder behaviour changed by E21 (#195/#196), not geometry.

**Pictures (before only):**
- `i148-z1.4-master.png`: one cross zoomed, and the whole cross array.
- `i148-z10.8-master.png`.
- In both, light blue is the layer below at true width. Grey is extruder 2 and red is extruder 3. The walls of both extruders run across the 11 mm triangles of the sparse infill.

## Root cause

1. **The volumes are not merged for perimeters.**
   - `has_compatible_layer_regions()` (`src/libslic3r/src/libslic3r/Layer.cpp:683-718`) returns false when `perimeter_extruder` differs, among other settings.
   - `Layer::make_perimeters()` (`Layer.cpp:729-860`) then generates perimeters per region.
   - So walls appear at the boundary between the regions, inside the body. This is why the report says it happens "when they are differing extruders". The same happens with any setting that is not merged, for example different perimeter counts or speeds.

2. **No top or bottom surface is detected at the boundary.**
   - `PrintObject::detect_surfaces_type()` (`src/libslic3r/src/libslic3r/PrintObject.cpp:1057-1300`) compares each region with the **whole** neighbouring layer when `interface_shells` is off. Top is `diff(region slices, upper_layer->lslices)` at `:1141-1143`. Bottom is `diff(region slices, lower_layer->lslices)` at `:1166-1172`.
   - So the new region gets no bottom (something is below it) and the lower region gets no top (something is above it).
   - Only with `interface_shells` are per-region surfaces used (`:1141`, `:1206-1217`).
   - `discover_vertical_shells()` then also works over all regions (`top_bottom_surfaces_all_regions`, `:1438`).

3. **Nothing downstream gives the boundary any support.**
   - `bridge_over_infill()` (`PrintObject.cpp:1898-2100`) only converts existing `stInternalSolid` surfaces lying over sparse infill. There is none here, because the new region's first layer is `stInternal`.
   - The supportcubic and adaptive octree is densified only under those same bridge-over-infill candidates: `surfaces_w_bottom_z` → `prepare_adaptive_infill_data()` at `:2095-2102` and `:874-930`.
   - So under the walls the infill stays at its coarsest cell size.
   - Perimeter overhang detection uses `lower_slices` of all regions (`PerimeterGenerator.cpp:1092`). The walls are therefore not even marked as overhangs (0 mm `Overhang perimeter` on z 1.4): no bridge flow, no overhang speed or fan.

**Compared with a single-region object:** the reporter's "a top surface would get bridge infill first" case works, because a real top surface becomes `stTop`. Its first solid layer over sparse infill is then turned into an internal bridge by `bridge_over_infill()`, and supportcubic densifies under it. A region boundary is invisible to all three steps.

The static hypothesis on the issue ("LayerRegion.cpp, PrintObjectSlice.cpp multi-material region handling") is partly off. The decision is in `PrintObject::detect_surfaces_type()` together with the separate per-region perimeters in `Layer::make_perimeters()`.

### 2.9.7 comparison

- `version_2.9.7:src/libslic3r/PrintObject.cpp` has the same logic. `detect_surfaces_type()` is at `:1024`, with the top/bottom diffs against `lslices` at `:1082` and `:1108`. `top_bottom_surfaces_all_regions` is at `:1332`, `bridge_over_infill()` at `:1789` and the adaptive octree feed at `:1993`.
- The G-code geometry is the same (table above).
- The upstream report is from 2.9.x, and a commenter reproduced it on 3.0-alpha11.

**Pre-existing, not a regression.**

## Fix options

**A. Automatic "interface top" under foreign walls** (closest to the report; owning layer libslic3r `PrintObject`).
- In `detect_surfaces_type()`, with `interface_shells` off, additionally mark as `stTop` the part of a region's layer that is covered on the next layer by a region whose perimeters are generated separately (`!has_compatible_layer_regions`).
  - The mark could cover only a band under the foreign region's walls (its footprint shrunk by the wall width, then subtracted), or the whole footprint.
- Downstream then does the rest: `discover_vertical_shells` makes solid layers, `bridge_over_infill` bridges the first of them over the sparse infill, and supportcubic densifies.
- It needs a limit on the number of solid layers. `top_solid_layers` (5 here) costs about what `interface_shells` does. One bridge layer plus one solid layer would be cheaper.
- **Size:** medium. About 60–120 lines in `PrintObject.cpp`, plus a helper exposing the compatibility predicate from `Layer.cpp`, plus Catch2 tests. A corpus diff is needed, because every multi-material object with stacked parts changes.
- **Risks:**
  - More material and time.
  - Interaction with `interface_shells` semantics.
  - Solid layers become visible through translucent filaments.
  - Wipe-into-infill volumes shrink.

**B. Make `interface_shells` cheaper or the default for stacked multi-extruder parts.**
- A product decision: there is no code risk, but it is a behaviour and default change.

**C. Densify only the sparse infill under foreign walls.**
- Feed the bottom footprint of a non-mergeable region to `prepare_adaptive_infill_data()` as an "overhang" surface.
- **Small** (about 30 lines), but it only helps `supportcubic` and `adaptivecubic`. Other patterns keep the 11 mm-class gaps (gyroid, grid 15%: about 5–6 mm). On its own it does not fix the general case.

**D. Classify such walls as overhangs.**
- Use the lower layer's solid and perimeter footprint instead of `lslices` in `PerimeterGenerator` overhang detection, so the walls get bridge flow and speed.
- **Small–medium.** It only mitigates the problem, and it changes overhang classification for all prints.

**Recommendation:** label **needs-human**. Every real fix trades material and time for the support of internal multi-extruder walls, and the owner should choose:
- (1) document or point to `interface_shells` and close as by-design;
- (2) option A with a minimal interface (one bridge layer plus one solid layer under foreign walls only, behind the existing `interface_shells` option turned into an enum, or a new one);
- (3) option A with the full `top_solid_layers`.

My suggestion is (2). It is medium effort (about 2–3 days including tests and a corpus diff), with option C as a cheap complement for supportcubic.

## Test idea (tests/fff_print, Catch2; not built, no build slot)

**Setup:**
- A model with two volumes. Volume 1 is a 30 × 30 × 6 mm box on extruder 1. Volume 2 is a 10 × 10 × 3 mm box on extruder 2, placed inside it at z 3–6, so it starts inside the body.
- `fill_pattern = rectilinear` at 15% (or supportcubic), 2 perimeters, `interface_shells = 0`, layer height 0.2.

**Assertions:**
- Slice it and take the first layer of volume 2 (z 3.2) and the layer below it.
- Build the footprint of every extrusion of the lower layer (`ExtrusionEntity::polygons_covered_by_width`).
- Assert that the perimeters of region 2 lie at least about 80% on that footprint.
- Fails on master (expected about 10–15% supported). Passes with `interface_shells = 1`, which makes a useful control `SECTION`.

**A cheaper surface-level variant:** after `detect_surfaces_type`, assert that the region-1 layer at z 3.0 has `stTop` or `stInternalSolid` under the region-2 footprint.



## Fix: one bridge layer plus one solid layer under walls between perimeter extruders

**Commits** (on master a2288ed27b):
- `ae43bba377` PrintObject: Give the walls between extruders a solid base where they start over sparse infill
- `fc1631b1ec` Tests: Check the interface under the walls between extruders

**What changes:**
- A new step, `PrintObject::support_walls_between_regions()`, runs in `prepare_infill()` before `bridge_over_infill()`.
- **Where it acts:** a layer slice whose walls belong to two different `perimeter_extruder`s, side by side (`LayerIsland`s of different regions).
- **What it adds:** the parts of those walls that lie over sparse infill of the layer below get solid infill in the two layers under them.
- **What `bridge_over_infill()` then does:** it bridges the lower of the two layers over the sparse infill and densifies adaptive infill under it.
- **Left as on master:**
  - regions with the same perimeter extruder (modifiers changing only the perimeter count or width);
  - 0 % and 100 % infill;
  - `interface_shells`;
  - spiral vase;
  - walls that move by less than one extrusion width from the wall below (vertical and steep boundaries).

All files of this section are under `fix/`:
- `transcripts/`: the outputs quoted below;
- `scripts/`: `run148.sh` (the job of the first round), `run148r1.sh` (the job of the review round: tests on the fix and on master, full ctest), `recompute148.py` (the table below), `post148.sh` (walls over air, with the triage scripts in `scripts/`), `gen_mmu.py` (synthetic models);
- `models/`: the three synthetic multi-material projects;
- `images/`: the two pictures below.

### Tests (Release build, `tests/fff_print/fff_print_tests`)

"Master" is the fix head with only `PrintObject.cpp` taken from master bed1d7bd2c. The test file is the fix's.

| test | master | fix |
|---|---|---|
| Walls of a part starting inside another region get a bridge and a solid layer under them (reproducer) | **fails**: 0 % solid under the walls at L-1, 0 % bridge at L-2 | **passes**: 99.9 % solid at L-1, 100 % bridge at L-2, nothing at L-3, under the middle of the part or away from it |
| A part with the perimeter extruder of the box gets no interface | passes | passes |
| A part with its own perimeter extruder from the bed to the top gets no interface | passes | passes |
| With interface shells the walls between regions get no extra interface | passes | passes |
| A part resting on the top of the box gets no interface | passes | passes |
| A single material object gets no interface (no walls without modifiers; nothing solid under the walls of a part with another perimeter count) | passes | passes |
| A modifier with another perimeter count gets no interface | passes | passes |

The guards pass with and without the interface: they show what it leaves alone.

Fix head:
- [Multi] passes (28 test cases, 2973 assertions) and [Shells] passes (17 test cases). With master's `PrintObject.cpp`, [Multi] has exactly one failing test case, the reproducer (2 failed assertions).
- The full `ctest --test-dir build -j4` reports **100 % tests passed, 0 tests failed out of 22**.

Transcripts: `transcripts/multi-{master,fix}.txt`, `tags-fix.txt`, `ctest-fix.txt`; `reproducer-{master,fix}.txt` are the reproducer alone with its measured areas (`-s`), from the first round against master a2288ed27b (the test and the step are unchanged since).

The slices and the walls-over-air measurements below are from the first round (fix on master a2288ed27b). This round changed only tests and a comment in the step, so they still hold.

### Slices: master against the fix, filament and time

- **How the slices were made:** the command-line launcher of each build, a fresh profile directory per slice, and `--export-gcode --no-binary-gcode`.
- **Profiles:** each 3MF with its own configuration. STL/OBJ models, and i135 (18 filaments, which 3.0 refuses), with `Prusa MK4 0.4` / `0.20mm SPEED @MK4 0.4` / `Prusament PLA @MK4 0.4`.
- **Synthetic models:** `mmu-*` are generated by `scripts/gen_mmu.py` with the print configuration of the i148 project (MK4S MMU3, supportcubic 15 %). Each is a 40 × 40 × 20 mm box on extruder 2 with:
  - `mmu-funnel`: a cone on extruder 3 widening from r 2 to r 15 mm between z 4 and z 8 (0.65 mm a layer), then straight up;
  - `mmu-sphere`: a 24 mm ball on extruder 3;
  - `mmu-columns`: two vertical cylinders on extruders 3 and 4 from the bed to the top.
- **How the numbers are computed:** by `scripts/recompute148.py`.
  - **Filament:** the sum of the per-extruder grams of `; filament used [g]`, over all beds.
  - **Time:** the normal-mode estimate.
  - **Identity:** the whole G-code, ignoring only the lines that change on every run: the generator line (timestamp), the metadata `"time"`, and the random `"config_id"`, `"id"` and material ids.
  - The summary printed by the job itself counted those lines as differences and did not sum multi-extruder grams, so it is not quoted.

| case | filament | time | G-code |
|---|---|---|---|
| **i148, all 6 beds** | 663.71 → 685.61 g (**+3.30 %**) | 28.85 → 29.91 h (+3.70 %) | changed |
| bed 1, board | 113.73 → 115.86 g (+1.87 %) | 278 → 285 min (+2.30 %) | changed |
| bed 2 | 107.99 → 107.99 g | 221 → 221 min | identical |
| bed 3 | 75.96 → 77.17 g (+1.59 %) | 311 → 316 min (+1.58 %) | changed |
| bed 4, track pieces | 113.72 → 119.55 g (+5.13 %) | 278 → 294 min (+5.88 %) | changed |
| bed 5, track pieces | 138.28 → 145.28 g (+5.06 %) | 360 → 381 min (+5.74 %) | changed |
| bed 6, track pieces | 114.03 → 119.76 g (+5.02 %) | 282 → 298 min (+5.56 %) | changed |
| i148 with `--interface-shells` | 719.60 → 719.60 g | 31.87 → 31.87 h | identical on all beds |
| mmu-funnel | 25.48 → 25.95 g (+1.84 %) | 97 → 99 min (+1.65 %) | changed |
| mmu-sphere | 28.06 → 28.06 g | 116 → 116 min | identical |
| mmu-columns | 42.86 → 42.86 g | 203 → 203 min | identical |
| i135, i147, i149, seam_test_object, frog_legs, extruder_idler | unchanged | unchanged | identical |

Full list: `transcripts/slices.txt`.

**What the expensive parts are:**
- The track pieces on beds 4–6 are stone bodies (extruder 2) with inlaid lines (extruder 5) that start inside the body. This is the defect of this issue, and on master 81–86 % of the walls of those lines are printed over air.
- The ball of `mmu-sphere` reaches the bed, and near its poles its boundary moves by less than the threshold, so it stays identical. Of the synthetic models, only `mmu-funnel` exercises a sloped boundary.

**Compared with the existing workaround, `interface_shells = 1`** (also master; the fix does not change it):

| i148 bed | fix | `interface_shells` |
|---|---|---|
| 1 (board) | +1.87 % filament, +2.30 % time | +4.10 %, +5.60 % |
| 3 | +1.59 %, +1.58 % | +5.57 %, +8.24 % |
| 4 / 5 / 6 | +5.13 / +5.06 / +5.02 %, +5.9 / +5.7 / +5.6 % | +13.38 / +12.92 / +12.20 %, +15.6 / +16.0 / +13.9 % |
| all beds | **+3.30 %**, +3.70 % | +8.42 %, +10.47 % |

### Walls over air

`scripts/post148.sh` uses the triage measurement (`scripts/support148.py`):
- G2/G3 arcs are split into chords.
- The extrusions of the layer below, wipe tower excluded, are buffered by half their width.
- For each wall of the tool on the layer, the share of its length outside that footprint is reported, together with the longest unsupported run.

Tools are G-code tools: T1 is extruder 2, T2 is extruder 3, T4 is extruder 5.

| case, layer | walls | master | fix |
|---|---|---|---|
| i148 bed 1, z 1.4 | T2 external perimeter / perimeter | 90 % / 90 % | **1 % / 4 %** |
| | T1 walls (around the crosses) | 21 % / 22 % | 1 % / 1 % |
| | longest unsupported run, T2 | 21.4 mm | 10.6 mm (sparse infill inside the cross, not a wall) |
| i148 bed 1, z 10.8 | T2 external perimeter / perimeter | 92 % / 82 % | **0 % / 0 %** |
| | T4 external perimeter / perimeter | 75 % / 64 % | **0 % / 0 %** |
| i148 bed 4, z 8.2 (inlay start) | T4 external perimeter / perimeter | 81 % / 86 %, runs up to 12.4 mm | **0 % / 0 %**, runs up to 2.2 mm |
| | T1 external perimeter / perimeter | 47 % / 49 % | 0 % / 0 % |
| mmu-funnel, z 4.2 (funnel start) | T2 external perimeter / perimeter | 100 % / 100 %, 13.1 mm | **4 % / 6 %**, 0.37 mm |
| mmu-funnel, z 5.0–8.2 (slope) | T2 walls | 0 % | 0 % |
| mmu-funnel, z 4.2–7.0 (slope) | T1 external perimeter (box around the funnel) | 9 % / 13 % / 20 % / 19 % | **0 % / 0 % / 0 % / 2 %** |
| | T1 perimeter | 11 % / 16 % / 22 % / 30 % | **0 % / 1 % / 1 % / 1 %** |
| mmu-funnel, z 8.2 (slope ends) | T1 external perimeter / perimeter | 0 % / 31 % | 0 % / 31 % (unchanged, no wall starts there) |

On the slope of `mmu-funnel`, the walls of the funnel already rest on the walls below on master. The walls of the box around it do not: they move out by 0.65 mm a layer, over the sparse infill of the box, and 11–30 % of the inner perimeter is over air on master. The fix puts the interface under them (0–2 % over air). That is most of the +1.84 % of this model. At z 8.2, where the funnel stops widening, nothing changes.

Full output: `transcripts/walls-over-air.txt`.

`images/i148-bed1-z1.4-master-vs-fix.png`: one cross of the board at z 1.4, master left, fix right. Grey is extruder 2, red extruder 3; light blue is the layer below at true width. With the fix, the layer below has solid infill under both sets of walls.

![i148 bed 1 z 1.4](fix/images/i148-bed1-z1.4-master-vs-fix.png)

`images/i148-bed4-z8.2-master-vs-fix.png`: a track piece at z 8.2, where its extruder-5 inlay (orange) starts, master left, fix right.

![i148 bed 4 z 8.2](fix/images/i148-bed4-z8.2-master-vs-fix.png)

Needs a print test: the interface changes what is printed under these walls (a bridge layer over sparse infill), which only a print can confirm.
