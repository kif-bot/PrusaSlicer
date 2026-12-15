# #276: the area of a virtual extruder stays a region with its own walls on every layer

Part of #276 (owner decision A: the painted ColorMix area stays a region of its own on every layer, whichever physical
tool the virtual extruder resolves to there). Branch `epic/32-276-virtual-region-every-layer` on master
`40fb171eca`, three commits:

- `cb585cb0bf` Tests: The area of a virtual extruder is a region with walls on every layer
- `3efedcc66f` VirtualExtruder: Keep the area of a virtual extruder a region of its own on every layer
- `c9a91be297` PrintObject: Support the walls of the area of a virtual extruder where they start over sparse infill

These are `1abac1b25c`, `9e8a4db00a`, `e63e191228` (the trees job 6 built, as the logs name them) with the bodies of
the commit messages added before the push; the trees are the same.

The same commits were first on master `3eb457e631` (`c8039d3e26`, `4022a20ab6`, `b6aee65fae`; jobs 2-4), then on
`13bca4a641` (`478c114a2f`, `b57350a14e`, `4cdeece55d`; job 5). The rebases changed no line of the three commits.
Job 6 is the build of the branch on `40fb171eca` (master first, then the three commits); below, "head" without a
commit id is the third commit, and the numbers of the earlier sections come from jobs 2-4 unless a job is named.

Review round 2 (fuzzy skin, the tests of commit 3 and of more painting, region growth): `r2/README.md`.

The triage is in `evidence/32` (README section #276, `scripts/mkve.py`, `scripts/air.py`).

## What happened on master

A virtual extruder (here a 50/50 blend of tools 1 and 2) resolves to one physical tool per layer. For painting
with it, the MM segmentation moved the painted area into the slot of the resolved tool; for a part or modifier of
it, `remap_virtual_region_slices_to_physical()` moved its slices into the painted region of the resolved tool. On
the layers that resolve to tool 2 the area is a region of tool 2 with its own walls. On the layers that resolve to
tool 1, the tool of the box, the area is a region with the same perimeter extruder and perimeter settings as the
box, and `Layer::make_perimeters()` merges the two before making walls: no walls along the boundary. The walls of
the tool 2 layers start on the sparse infill of the layer below on every second layer.

Since #148 (`e019c95a18`, merged on 2026-12-14, after the triage on `53f5702a5a`),
`PrintObject::support_walls_between_regions()` turns the sparse infill under walls between different perimeter
extruders into solid infill (and bridges its lowest layer). On the virtual cases it does so under every tool 2
layer: the 6.9 m (XL) / 8.7 m (INDX) of unsupported extrusion of the triage are gone on current master, but master
prints about twice the solid infill of physical paint instead (below).

## The change

- `PrintApply.cpp` `generate_print_object_regions()`: for every virtual extruder used by the painting, and for the
  part or modifier of a virtual extruder, each volume region gets a `PaintedRegion` per physical tool the virtual
  extruder can resolve to, marked with the virtual extruder (`PaintedRegion::virtual_extruder_id`, new in
  `Print.hpp`; the `PrintRegion` carries it as `source_virtual_extruder_id()`, so it never coincides with the
  region of the box even when the configuration is the same). Painted regions of physical tools are unchanged.
- `PrintObjectSlice.cpp` `apply_mm_segmentation()`: the area of a virtual extruder goes to the marked region of
  the tool it resolves to on the layer (`Feature/VirtualExtruder` `resolve_painted_virtual_extruders()`, which
  replaces `remap_virtual_extruders_to_physical()`; the per-layer and auto-gradient resolution is unchanged).
- `VirtualExtruder.cpp` `remap_virtual_region_slices_to_physical()`: a part or modifier of a virtual extruder goes
  to the marked regions.
- `Layer.cpp` `Layer::make_perimeters()`: regions of different `source_virtual_extruder_id()` never share walls.
- `PrintObject.cpp` `support_walls_between_regions()`: walls of the area of a virtual extruder are supported like
  walls between different perimeter extruders (it also prints with the tool of the box on some layers).
- `StepsInvalidation.cpp`: a change of the mark of a painted region invalidates as a change of its extruder.

Prints without a virtual extruder are not changed (corpus below: byte-identical).

The builds and logs name the same trees under earlier commit ids (only the commit messages were reworded): fix
`706a071f73` / `10dbc45fb8` (job 2, older test file) = `4022a20ab6`, head `59750f62d3` = `b6aee65fae`.

## Behaviour change (expected)

On the layers where the virtual extruder resolves to the tool of the surrounding region, the area now has its own
walls (tool 1 walls between the area and the box) where master merged it with the box. That is the extra wall
loop of decision A; it costs print time on those layers. On the 40 mm box painted on +X (XL), external perimeter
20.9 m and perimeter 20.1 m on master, 26.1 m and 24.9 m with the change, the same as with physical paint of tool
2 (26.1 m, 24.9 m). The G-code header lists the extrusion widths of two more regions.

Layer z 1.0 of that box, a layer where the virtual extruder resolves to tool 1, the tool of the box
(`results/time/xl-side-z1.0.png`, `scripts/plot_layer.py`, from the G-code of job 6; walls by tool, infill grey):
master has no walls along the area, the change has a loop of tool 1 walls around it, like physical paint (where the
inner walls are of tool 2).

![layer z 1.0](results/time/xl-side-z1.0.png)

### Print time (`results/time/time.md`, `scripts/timetable.sh`, `scripts/gpaths.py`)

One 40 mm box per model, G-code of job 6. The slicer estimate is the "normal mode" line of the G-code header; the
wall time is the extruded length over the programmed feedrate (`gpaths.py times`, wall types only: its split of the
infill by type is not reliable on the INDX, whose tool change sequence the parser does not follow).

| model | slicer estimate master | fix | physical tool 2 (fix) | wall time master → fix |
|---|---|---|---|---|
| xl-side-ve | 41m 25s | 39m 19s | 39m 16s | T0 External perimeter 100→131 s (+31 s); T0 Perimeter 98→126 s (+28 s) |
| indx-side-ve | 42m 3s | 40m 19s | 40m 18s | T0 External perimeter 151→177 s (+26 s); T0 Perimeter 67→86 s (+19 s) |
| xl-both-ve | 41m 36s | 39m 35s | 39m 48s | T0 External perimeter 100→131 s (+31 s); T0 Perimeter 97→126 s (+29 s) |
| indx-both-ve | 42m 16s | 40m 37s | 40m 51s | T0 External perimeter 107→133 s (+27 s); T0 Perimeter 67→86 s (+20 s) |
| xl-mod-ve | 40m 11s | 39m 42s | 39m 48s | T0 External perimeter 91→116 s (+24 s); T0 Perimeter 89→113 s (+23 s) |
| indx-mod-ve | 41m 4s | 40m 48s | 41m 1s | T0 External perimeter 78→99 s (+21 s); T0 Perimeter 61→77 s (+16 s) |
| xl-top-ve | 28m 49s | 28m 49s | 29m 51s |  |
| indx-top-ve | 19m 1s | 19m 1s | 20m 34s |  |

The extra loop costs 37-60 s of walls per object. The total estimate still goes down against master, since the solid
infill that #148 puts under the walls of every second layer on master is gone. For the six models painted on a side
(side, both, modifier) it is within 15 s of physical paint (1-14 s). The top-painted models do not change against
master; they are 62 s (XL) and 93 s (INDX) faster than physical paint, as on master.

## Tests (`results/tests`)

| | master `3eb457e631` + tests | fix `4022a20ab6` | head `b6aee65fae` |
|---|---|---|---|
| "The area painted with a virtual extruder is a region with walls on every layer" | **fails** | passes | passes |
| "The modifier of a virtual extruder is a region with walls on every layer" | **fails** | passes | passes |
| `[VirtualExtruder]` | 0 of 2 test cases (job 3) | 216 assertions, 2 test cases | 216 assertions |
| `[Multi]` | | 3760 assertions, 32 test cases | 3760 assertions, 32 test cases |
| full ctest (Xvfb, software GL) | | 21/22 (job 3, see below) | **22/22** (job 4) |

On the rebased trees (`results/tests/job5`, `results/tests/job6`):

| | job 5, head `4cdeece55d` on `13bca4a641` | job 6, head `e63e191228` on `40fb171eca` |
|---|---|---|
| `[VirtualExtruder]` | 216 assertions, 2 test cases | 216 assertions, 2 test cases |
| `[Multi]` | 3760 assertions, 32 test cases | 3760 assertions, 32 test cases |
| full ctest (Xvfb, software GL) | 22/22 | **22/22** |

- The painted test slices a 20x20x4 mm box (2 tools) painted on +X with tool 2 first and takes the layers where
  the area 1 mm inside the side is a region of its own (the segmentation gives the two bottom and three top layers
  the color of the box, physical paint too). Painted with the virtual extruder 3 = 50 % tool 1 + 50 % tool 2, on
  those layers the area must be a region other than the box, with walls, of the tool the virtual extruder resolves
  to, and some of them must resolve to tool 1. On master the area of the tool 1 layers has no walls of its own.
- The modifier test: a 3 mm modifier of extruder 3 on the side of the box; the same on every layer.
- Job 2 ran an earlier version of the tests (every layer of the painted box, and a control "an area painted with the
  tool of the box is no region of its own"); the control failed on master as well, so it was dropped (painting with
  the tool of the box makes a region which shares the walls of the box, the byte-identical corpus covers it).
- Job 3 ctest: `slic3r-shared-tests` failed once on a timing limit of the preset persistence ("The last store of
  the printer configurations waits longer for another instance", 5.34 s against 5 s, loaded build host); it passed
  in jobs 2 and 4. Not related.
- Job 3 rebuilt the fix after the test on master; the launcher was byte-identical to the one of job 2.

## Corpus (`results/corpus`, `scripts/corpus.sh`, `scripts/compare.py`)

27 slices with the master launcher and the fixed launchers, all `rc=0`. The comparison drops the lines that differ
between two runs of one binary (`; generated by`, `"time":`, the UUID `"id"`/`"config_id"`).

- Byte-identical (19): the 3.0 projects painted with physical tool 2 (XL 2T and INDX 8T: top, side, both), the
  modifier of physical tool 2 (XL, INDX), `two_tools.3mf` XL with and without the wipe tower, `five_tools.3mf`
  INDX, `ranges_2.3mf` INDX, a sequential two-tool print XL, single material `20mm_cube`/`A`/`cube_with_hole`/
  `frog_legs` CORE One, `20mm_cube` MK4, a 40 mm box XL.
- Changed (8): every case with a virtual extruder. The top-painted ones (`*-top-ve`) only in the 16 header lines of
  the two extra regions (the painted top is a few layers which all keep the tool of their area).
- `b6aee65fae` against `4022a20ab6`: only `xl-side-ve` and `indx-side-ve` change (the walls at z 19.0, below).
- Job 5 (`4cdeece55d`): 27 of 27 identical to `b6aee65fae`; the 19 above identical to master `3eb457e631`.
- Job 6, master `40fb171eca` against head `e63e191228` (`compare-master-head-job6.md`): the same 19 byte-identical,
  the same 8 changed. Between the masters `3eb457e631` and `40fb171eca` only `xl-seq_two_tools` changes (4 lines of
  top solid infill, `compare-master-jobs4-6.md`), the same on the head (`compare-head-jobs5-6.md`).

The virtual projects are the triage's (`evidence/32` `scripts/mkve.py`: id 3 on the XL 2T, 9 on the INDX 8T). The
modifier projects (`models/*-mod-*.3mf`, `scripts/mkmod.py`) replace the painting by an 8 mm modifier on the +X
side with extruder 3/9 or physical 2.

## Unsupported extrusion (`results/air`, `scripts/air.py`, `scripts/air_inside.py`)

Unsupported, not a bridge, inside the object (mm):

| model | master | fix `4022a20ab6` | head `b6aee65fae` | physical tool 2 |
|---|---|---|---|---|
| side | 1519 | 1268 | **1183** | 163 |
| both | 1552 | 1258 | 1258 | 198 |
| modifier | 125 | 191 | 191 | 190 |
| top | 126 | 126 | 126 | 185 |
| unpainted box | 126 | 126 | 126 | |

XL and INDX give the same numbers inside the object. `air.py` counts on the INDX 8T, besides, extrusion at X0
(its parser does not follow that printer's tool change sequence): outside every object, 1.7 m on the physical paint
of master and fix alike, and in the virtual G-code of the change, which has the tool changes of every layer (3041
mm "all" against 1268 mm inside on `indx-side-ve`). `air_inside.py` drops the points with X or Y below 50 mm.

Extrusion length (XL, mm):

| model | type | master | head | physical tool 2 |
|---|---|---|---|---|
| side | solid infill | 38872 | 18430 | 18430 |
| side | external perimeter | 20890 | 26094 | 26094 |
| side | bridge infill | 3426 | 3497 | 3497 |
| both | solid infill | 39059 | 18194 | 18538 |
| modifier | solid infill | 32877 | 18399 | 18409 |
| modifier | external perimeter | 19563 | 23392 | 23392 |

So the solid infill which #148 adds under every second layer on master is gone; the walls and the solid infill are
those of physical paint. On master, the modifier case has few unsupported extrusions (125 mm) because of this solid
infill; the change has the physical numbers (191 against 190 mm).

`b6aee65fae`: at z 19.0 the top shell changes the shape of the area and new walls start there. With physical paint
#148 supports them (bridge at z 18.6, solid infill at z 18.8). The layer resolves to tool 1, so with
`4022a20ab6` alone the walls were between two regions of tool 1 and #148 left them over the sparse infill (91 mm of
walls over air). With the third commit z 19.0 is as with physical paint.

## Slicing time and peak memory (`results/perf/runs.txt`)

Measured on commit 2 (`4022a20ab6`) against master `3eb457e631`, before commit 3; region growth on the head:
`r2/README.md`. INDX 8T, 10 runs each, master and head interleaved (median wall s, median and max of the peak resident set MB):

| model | master | fix `4022a20ab6` |
|---|---|---|
| side, virtual | 2.1 s, 1020 (1046) MB | 2.0 s, 1014 (1017) MB |
| both, virtual | 2.3 s, 1021 (1026) MB | 2.2 s, 1014 (1019) MB |
| modifier, virtual | 2.3 s, 1015 (1020) MB | 2.1 s, 1012 (1015) MB |
| side, physical | 2.0 s, 1012 (1019) MB | 2.0 s, 1013 (1019) MB |

The first run of master took 30 s (cold start). The start of the application takes about 1 GB and most of the time
on these small models: the extra regions do not show up.

## What remains (not part of this change)

- Infill pieces next to the area, about 1.0 m on the side model (11-12 mm per layer; master has them as well, 14-18
  mm per layer; physical paint has none): short diagonal pieces (1-5 mm) of the sparse infill of the box near the
  area, x 141-156 mm. Assumed, not proven: on the tool 1 layers the area and the box have the same infill parameters
  and are filled as one group (`Fill.cpp`), so the infill connections differ from the tool 2 layers. Keeping the
  mark apart in the grouping of the fill would be the change to try.
- The "both" model (side and top painted): about 200 mm at z 19.0, where the painted top meets the painted side.
  Not examined.

Follow-up text:

> #276 remainder: with the area of a virtual extruder a region of its own on every layer (PR for #276), a box
> painted on a side with a 50/50 virtual extruder still has about 1.0 m of unsupported sparse infill, 11-12 mm per
> layer in short pieces next to the area (physical paint: none; master: 14-18 mm per layer). Probably the fill
> grouping: on the layers where the virtual extruder resolves to the tool of the box, the area and the box share
> infill parameters and are filled together. Also the box painted on the side and the top: about 200 mm of walls
> over air at the layer where the top meets the side. Evidence: `evidence/276`.

## Not done

- A print test (the change is checked on G-code only).
- Gradient virtual extruders, ratios other than 50/50, more than one virtual extruder in one object.
- The reporter's project.

## Scripts

`job2.sh` to `job6.sh` (incremental builds of one build tree "build" from patches; job 1 stopped on a
compile error in the first version of the tests), `corpus.sh`, `compare.py`, `air.py` (from `evidence/32`),
`air_inside.py`, `gpaths.py`, `plot_layer.py`, `timetable.sh`, `mkmod.py`, `mkve.py` (from `evidence/32`), `memrun.py`, `profargs.py`. The query files of the
profile arguments are those of `evidence/32`.
