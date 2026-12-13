# E32: misc multi-material / wipe tower fixes (#274 #275 #276 #277), triage

Master `53f5702a5a` (Release build of the 3.0 command line), PrusaSlicer 2.9.6 (Flathub) as the reference. Only
generated models and the bundled profiles; no reporter files. The G-code itself is not kept (no file over 1 MB);
the tables come from it.

| Issue | Master | 2.9.6 | Measured on master | Root cause | Fix size |
|---|---|---|---|---|---|
| #274 wipe tower over the print's max volumetric speed | **reproduces** | same code (static; slices crash, see below) | `max_volumetric_speed` 8 with the filament MVS 0: the XL 2T purge reaches 16.0 mm³/s and the tower walls 15.5–16.7; on the MK4S MMU3 the purge reaches 40.2 mm³/s (median 20.9). The objects stay at 8.0. With the filament MVS 8 the tower is capped (8.0, the walls 8.2–8.6) | `WipeTower.cpp` `WipeTower::set_extruder()` l.769: only `filament_max_volumetric_speed` sets `max_e_speed`. Also `WipeTowerWriter::extrude_explicit()` l.182 caps only when F changes (the 8.2–8.6 overshoot) | S |
| #275 blobs on the wipe tower | the mitigations of 3.0 are in; no blob model in G-code | has none of them | per print, 147 (XL 2T) and 103 (MK4S MMU3) travels outside the tower blocks cross the tower footprint, all with less than 1 mm clearance above its top (minimum 0.57–0.59 mm) | design: travels over the tower use the normal lift; nothing flattens or avoids a blob | M–L, needs a print test |
| #276 ColorMix: no support under painted areas | **reproduces** (mechanism) | no ColorMix | box painted on +X with a 50/50 virtual extruder: the painted region is a region of its own only on the layers that resolve to tool 2. On the tool 1 layers it is merged into the box, so its interface walls (about 91 mm per layer here) stand on the sparse infill of the layer below. Unsupported, non-bridge extrusion: 6.9 m (XL) / 8.7 m (INDX) against 0.2 m / 2.0 m with physical paint | `Feature/VirtualExtruder/VirtualExtruder.cpp` `remap_virtual_region_slices_to_physical()` moves the slices into the resolved tool's region per layer | M |
| #277 memory surge, 6–8 tools + wipe tower + height ranges | **reproduces**, intermittent | same code (static) | INDX 8T, `--wipe-tower`, ten 2 mm ranges: 3 of 56 runs with the tower surge (6 tools 2/13, 7 tools 1/31). The resident set goes from about 1 GB to 53 GB in about 30 s (cgroup peak, OOM kill), or creeps for 37 s and then jumps. 0 of 29 runs without the tower; normal runs finish in 3–7 s at 1.04–1.08 GB | `GCode/ConflictChecker.cpp` `line_rasterization()` (l.156): the voxel walk can miss the voxel it ends in and then never ends. Its only guard, `res.size() >= 100000` → `assert(0)`, is a no-op in Release. Stack: every worker in `find_inter_of_lines()` → `vector::_M_realloc_append` | S (+ why the input varies) |

## Method

- `scripts/gen_models.py`, `scripts/gen_3mf.py`: a 20 mm cube and 40 × 40 × 20 mm boxes, and 3MF projects in the
  2.9 layout that both versions read:
  - `two_tools.3mf`: one part per tool, a tool change on every layer;
  - `ranges_<n>.3mf`: ten 2 mm height ranges on tools 1..n;
  - `painted_<where>_<state>.3mf`: the top, the +X face or both painted with an extruder.
- 3.0 command line with bundled profiles: XL 2T, MK4S MMU3 (5 filament slots), CORE One INDX 8T HF.
  - `scripts/profargs.py` picks the profiles from `--query-print-tool-filament-profiles`.
  - The INDX 8T bundle has the wipe tower off (purge station), so the #277 runs give `--wipe-tower`.
- `scripts/memrun.py`: samples the resident set of the slicer every 0.2 s. It kills a run above a limit and can take
  the thread stacks first (`eu-stack`).
- The scripts run in this order:
  - `scripts/run2.sh`: #274, #276 first attempt, #277 without the tower;
  - `scripts/run3.sh`: how a virtual extruder reaches the command line;
  - `scripts/run4.sh`: #276 with 3.0 projects, and #277;
  - `scripts/run5.sh`, `scripts/run6.sh`: #277 repeated, killed above 4 GB and 2.5 GB, with stacks.
- Analysis scripts:
  - `scripts/flow.py`: volumetric flow per type, tool and wipe tower section;
  - `scripts/xtower.py`: travels over the tower;
  - `scripts/air.py`: extrusion length with no extrusion of the layer below under it;
  - `scripts/regions.py`: per layer, tool and type extents.

## #274 (`results/274/flow.md`)

`two_tools.3mf`, four cases on the XL 2T and the MK4S MMU3:
- `default`: the profiles;
- `print8`: `--max-volumetric-speed 8 --filament-max-volumetric-speed 0`;
- `fil8`: the reverse;
- `both8`: both set to 8.

| case | objects (infill) | tower purge (`TOOLCHANGE WIPE`), max | tower walls / sparse, max |
|---|---|---|---|
| XL 2T print8 | 8.00 | **16.00** | **15.94 / 16.73** |
| XL 2T fil8 | 8.00 | 8.00 | 8.20 / 8.61 |
| MK4S MMU3 print8 | 8.00 | **40.18** (median 20.93) | **15.54** |
| MK4S MMU3 fil8 | 8.00 | 8.00 | 8.00 |

- The print limit caps the objects (`cap_speed()` in `GCode.cpp` uses both caps) but not the tower.
- Ramming, cooling and loading (`TOOLCHANGE UNLOAD`/`LOAD`, 40–70 mm³/s computed) are not capped in any case. They
  are explicit moves that push the filament back and forth: the computed flow is not a deposition rate.
- `fil8` overshoots by up to 8 % on the XL tower walls. The cap is recomputed only when F changes, so a later move
  at the same F with more extrusion per mm is not capped.

## #275 (`results/275/xtower.md`)

Travels whose segment crosses the tower's bounding box, outside the tower blocks, with the nozzle Z minus the
tower top so far. With the default profiles:

| print | travels over the tower | clearance < 0.6 mm | < 1 mm | min |
|---|---|---|---|---|
| XL 2T, two_tools | 147 | 2 | 147 | 0.59 mm |
| MK4S MMU3, two_tools | 103 | 2 | 103 | 0.57 mm |

The report describes blobs several layers tall, so any of these travels can hit one.

The 3.0 mitigations (`d133b6ea6c` and related commits) reduce blob formation:
- `wipe_tower_max_purge_speed`;
- the de-retraction spread over the purge line;
- no travel back over the purge line;
- the retraction and z-hop inside the tower.

E02 (#477, `a63079c12b`, `aa5e032286`) lifts after a tool change above the top of the print. Nothing avoids the
tower or flattens a blob. Whether blobs still form is a hardware question.

## #276 (`results/276/`)

The 3.0 projects come from `--export-3mf` of `painted_<where>_2.3mf` (physical tool 2). `scripts/mkve.py` adds a
virtual extruder (50 % tool 1 + 50 % tool 2, id 3 on the XL 2T, 9 on the INDX 8T) and repaints the facets with
it. They are sliced as projects.

The command line cannot do this directly (side finding, not filed):
- `--load` of a configuration with `virtual_extruders` keeps them;
- with profile arguments as well, they are dropped;
- `--load` with a 2.x 3MF is refused ("names no printer model").

`regions-side.md`, +X face painted, layers 1.0–1.6:
- physical paint: every layer has the box (T0) and the painted region (T1, x 140–160) with its own walls;
- virtual extruder: the layers that resolve to tool 2 have that split;
- the layers that resolve to tool 1 print the whole box as one region (external perimeter 158 mm instead of 174,
  no walls at x 140).

So the interface walls exist only on every second layer, and stand on the sparse infill of the layer below.
`air.md` (the length of extrusions with nothing of the layer below under them, bridges excluded):

| model | XL physical | XL virtual | INDX physical | INDX virtual | unpainted |
|---|---|---|---|---|---|
| top | 558 mm | 125 mm | 709 mm | 232 mm | 125 / 126 mm |
| side | 229 mm | **6939 mm** | 1967 mm | **8712 mm** | |
| both | 450 mm | **6973 mm** | 2186 mm | **8743 mm** | |

The virtual side cases have 91 mm of perimeter and 35–70 mm of infill edge over nothing on each split layer. The
physical cases have them only at the top of the painted region (z 19.0). The INDX physical cases also have
145 mm of solid infill over nothing at z 0.40. It is not in the unpainted INDX slice and was not examined.

This matches the report: painted ColorMix areas print in the air on lower layers, where real and single extruders
do not. The reporter's goldfish project was not used.

## #277 (`results/277/`)

`memory.md` (runs 3–6; the runs of the INDX bundle without `--wipe-tower` count as "off"):

| tools | wipe tower | runs | surges |
|---|---|---|---|
| 2 | off / on | 6 / 12 | 0 / 0 |
| 6 | off / on | 9 / 13 | 0 / **2** |
| 7 | off / on | 7 / 31 | 0 / **1** |
| 8 | off | 7 | 0 |

The three surges:
- run 4 (7 tools, the first job, no memory limit): a cgroup peak of 53 GB about 30 s after the start, then 10 OOM kills;
- run 5, `surge-run5-r6-wt-1.samples.txt`: a creep from 1.0 to 1.8 GB over 37 s, then 4.6 GB within 0.7 s;
- run 6, `surge-run6-r6-wt-7.samples.txt`: from 1.0 to 2.8 GB at 4.8 s.

`surge-run6-r6-wt-7.stacks.txt`: the main thread waits for the slicing. Every TBB worker is in
`find_inter_of_lines_in_diff_objs(objects, wipe tower data)` → `find_inter_of_lines()` →
`std::vector<std::pair<long,long>>::_M_realloc_append` → `operator new` → `mmap`.

That vector is the voxel list of `line_rasterization()`:
- The walk stops only when the current voxel equals the last one.
- At a near-tie of `tMaxX`/`tMaxY` it can step past the end voxel diagonally. Then neither the "same column" nor
  the "same row" exit applies, and it walks on forever.

The intermittency means the lines compared differ from run to run; why was not found. The 8-tool case with the
tower did not get to run (the jobs ended at the OOM kills).

## Overlap

- **#274:** `WipeTower.cpp` only. E02 (#477) and #15473 (`6baccfe051`) changed the writer's travel feed rate,
  not the volumetric cap.
- **#275:** travels at the tower, the same code as E02 #472/#477 (`[ToolChangeMotion]` tests,
  `test_tool_change_motion.cpp`) and `WipeTowerIntegration.cpp` (`a63079c12b`).
- **#276:**
  - `VirtualExtruder.cpp`, called from `PrintObjectSlice.cpp:961`;
  - no overlap with `MultiMaterialSegmentation.cpp` (paint is segmented the same way for both);
  - ToolOrdering (E21 #194) only consumes the remapped regions.
- **#277:** `ConflictChecker.cpp`, last changed by E06.3 (#543, `bdad372876`, `9ea6259a16`: the post-processed
  check). The `line_rasterization()` walk is unchanged since the import and is used by both the object check and
  the post-processed G-code check.

## Not checked

- Prints on hardware (#275 blobs, #274 extruder skipping, #276 visible defects).
- The reporter's projects (#274 zip, #276 goldfish, #277 gist package); generated models only.
- 2.9.6 G-code for any wipe tower case: its command line crashes (`results/2.9.6.md`).
- #277:
  - the line that never ends, and why the compared lines vary between runs;
  - Windows (the report's 0xC0000409);
  - 8 tools with the tower.
- #276: gradient virtual extruders, other ratios, the top-surface case beyond the table.
