# #147: Top solid infill in mid-air at 0 % infill

Triage on master `01f85b6718`, project `i147-TPUDuckNoInfillBugSample` with its own configuration.

Layer 161 (z 16.2): 1.7 mm of `Top solid infill` in two short lines, 1.5 mm inside the inner perimeter. The layer below has only perimeters there (0 % infill), so the lines have nothing under them.

`sheets/layer-161.png` (the layer below in grey).

---

# Fix (PR on branch `epic/16-top-in-mid-air`)


Fixed on branch `epic/16-top-in-mid-air`, head `e808fd1885`, on master `d61f8241ca`:
- `ac5506ca75`: the test that reproduces the bug;
- `ba2c240cab`: the fix;
- `e808fd1885`: a guard test for the narrow tops that rest on perimeters.

An earlier version of the fix, `200d768445`, is compared below. It removed a top surface that rests on
perimeters, at z 16.7 of the duck.

## Triage

The project of the issue is the TPU duck attached to upstream `prusa3d/PrusaSlicer#13296`. It is not
included here because it is 2 MB; it is linked from the issue. It is sliced with its own settings:
- `fill_density = 0%`, `layer_height = 0.1`, `perimeters = 3`, Arachne;
- `top_solid_layers = 5` on the object;
- `ensure_vertical_shell_thickness` resolves to `enabled`;
- two printing regions.

The reported layer 161 is z 16.2. Master prints 1.68 mm of top solid infill there, 1.3 to 1.5 mm
away from anything printed on z 16.1 (`duck-z16.2.png`, left).

The spot is the lowest tip of a small cavity inside the duck, about 0.6 mm wide, which starts in the
void of the 0 % infill.

2.9.7 has the same code (read, not run):
- upstream `version_2.9.7` `src/libslic3r/PrintObject.cpp:1074`, `:1676` and `:1708`;
- `src/libslic3r/LayerRegion.cpp:478`, `:506` and `:539`.

So the bug is not a regression of 3.0. The upstream report was made on 2.8.0.

## Root cause

Line numbers are on `d61f8241ca`.

1. `PrintObject::detect_surfaces_type()` keeps a top sliver of 0.12 x 0.18 mm (0.016 mm²) on z 16.2
   under the tip of the cavity. Its opening only removes parts narrower than twice the external
   perimeter width / 10, that is 0.09 mm (`PrintObject.cpp:1135`, `:1144`).
2. `PrintObject::discover_vertical_shells()` projects this top down as shells. The duck has two
   regions and no interface shells, so it takes the branch over all regions (`PrintObject.cpp:1438`).
   The regularization opening with the radius 0.5 x 0.65 x the smallest perimeter or infill spacing
   (`PrintObject.cpp:1785`, `:1791`) removes those shells, because they are narrower than about
   0.29 mm. So the layers below get no solid infill at the spot. That is intended: shells this narrow
   cannot be printed. The area filter after it (`:1820`) removes nothing here.
3. `LayerRegion::process_external_surfaces()` then grows the sliver into the sparse infill:
   - by `expansion_min`, which is the perimeter spacing, 0.43 mm on every side
     (`LayerRegion.cpp:487`, `:510`, `:515`, `:569`);
   - it becomes a top surface of 1.0 x 1.0 mm (0.796 mm²);
   - at 0 % infill the sparse infill is void, and there is no shell below (step 2), so the top hangs
     in the air.
4. `Fill` prints it: 1.68 mm of `Top solid infill` on z 16.2.

The two steps disagree. `discover_vertical_shells()` decides that a top this narrow is too narrow to
carry. `process_external_surfaces()` makes it printable anyway.

Other steps play no role:
- `discover_horizontal_shells()` skips the region, because `ensure_vertical_shell_thickness` is not
  `disabled` (`PrintObject.cpp:3222`);
- `clip_fill_surfaces()` is commented out (`PrintObject.cpp:416`).

## Fix

`LayerRegion::process_external_surfaces()` moves a narrow top surface to the sparse zone before the
expansion when all of these hold:
- `ensure_vertical_shell_thickness` is not `disabled`;
- the top disappears under an opening with the radius `discover_vertical_shells()` uses;
- it does not touch the solid infill of its layer;
- it does not rest on what the layer below prints.

Such a top is filled like the sparse infill around it: not at all at 0 %, and with sparse lines where
they reach it at higher densities. A narrow top that borders the solid infill, or rests on the layer
below, grows as on master. When `ensure_vertical_shell_thickness` is `disabled`,
`discover_horizontal_shells()` adds the shells under the grown tops later, so nothing changes there.

"What the layer below prints" is its outline (`lslices`) minus the area inside its perimeters (the
`fill_expolygons()` of its regions), so it is the perimeters and the gap fill:
- it is opened by 0.1 perimeter width and grown by 0.6 of it, which drops the zero-width slivers
  where the infill of two regions meets and leaves half a perimeter width of tolerance for the steps
  between the layers;
- it is computed only when a candidate narrow top exists, which is rare.

The solid infill of the layer below is not used. `PrintObject::process_external_surfaces()` processes
the layers of a region in parallel, so the fill surfaces of the layer below are being changed at the
same time. Its perimeter area is fixed by then. The cost is that a narrow top over solid infill only,
with no perimeter under it and no solid infill of its own layer beside it, is filled as sparse.

## Tests

In `tests/fff_print/test_shells.cpp`, with 0 % infill, 2 perimeters, 0.2 mm layers and `partial`
vertical shells:
- **Reproducer** (`ac5506ca75`), "Top solid infill of a narrow cavity floor is not printed in
  mid-air":
  - a 20 mm cube with a 0.25 x 0.25 mm cavity from z 10.05;
  - it measures, per layer, the top solid infill that no extrusion of the layer below covers;
  - fails on master with 2.68 mm.
- **Guard** (`e808fd1885`), "Top solid infill of a narrow top resting on perimeters is printed":
  - a 20 mm block, then a one-layer ledge (z 10.0 to 10.2) sticking out by 0.6 mm, then a block
    0.3 mm narrower;
  - this leaves a narrow top on the edge of the ledge layer's infill, over the perimeters below;
  - the test wants more than 10 mm of top solid infill on z 10.2;
  - it passes on master and fails on `200d768445` with 0.

The duck's z 16.7 shape is a cavity floor on the cavity's own perimeters. It was not rebuilt in the
test; the guard is a simpler form of the same case.

## Results

| Check | master `d61f8241ca` | first version `200d768445` | fix `ba2c240cab` |
|---|---|---|---|
| reproducer | **fails**, 2.67696 (`reproducer-on-master.txt`) | passes | **passes** (`reproducer-on-head.txt`) |
| guard | passes (`guard-on-master.txt`) | **fails**, 0.0 (`guard-on-200d768445.txt`) | **passes** (`guard-on-head.txt`) |
| `[Shells],[Fill],[Perimeters],[Bridging],[SpeedLimits],[PrintObject],[Layers],[Multi]` | | | 67 test cases, 46964 assertions pass (`fff-print-tags-on-head.txt`) |
| ctest `-j4` | | | 22 of 22 suites pass (`ctest-on-head.txt`) |
| duck, top solid infill on z 16.2 | 1.679 mm | 0 | **0** |
| duck, top solid infill on z 16.7 | 2.447 mm | 0 | **2.447 mm** |

Transcripts:
- the `200d768445` column comes from a build of the head with the `LayerRegion.cpp` of `200d768445`,
  and the master column from one with the `LayerRegion.cpp` of `d61f8241ca`;
- the reproducer on `200d768445` passed in an earlier run of the same test.

## Effect on the G-code

Twelve models, master vs fix, at 0 % and 15 % infill, 24 slices each, all sliced without errors:
- the duck project;
- `tests/data`: `cube_with_hole`, `cube_with_concave_hole`, `sloping_hole`, `two_hollow_squares`,
  `extruder_idler`, `frog_legs`, `ipadstand`, `pyramid`, `A`;
- `models/cube_with_sliver.stl` and `models/roof_on_block.obj`.

The others use the `Prusa MK4 0.4` printer, `0.20mm SPEED @MK4 0.4` print and `Prusament PLA @MK4 0.4`
material profiles. Arc fitting is off, so the lengths can be summed.

The full tables are in `per-role-tables.txt` (`scripts/role_table.py`). The only change:

| model | role | master | fix | diff | layers |
|---|---|---|---|---|---|
| duck, 0 % | Top solid infill | 953.79 mm | 952.11 mm | -1.68 mm | z 16.2 only |
| duck, 15 % | Top solid infill | 954.50 mm | 952.82 mm | -1.68 mm | z 16.2 only |

This is the top solid infill in mid-air from the issue. All other roles of the duck, and every role of
the other 11 models, are identical. At 15 % the sliver that becomes sparse gets no sparse lines,
because it is too narrow, so the sparse infill does not change either.

## The z 16.7 finding

The first version `200d768445` checked only the solid infill of the same layer. In the duck, it also
removed 2.45 mm of top solid infill on z 16.7, about 1.5 mm from the reported spot (`duck-z16.7.png`,
middle):
- that top is a narrow floor of the cavity, and it rests on the cavity's perimeters of z 16.6, 0.04
  to 0.21 mm away;
- nothing covers it on z 16.8, so removing it left an unfilled step, 1 to 2 mm long and under
  0.5 mm wide, on a visible surface.

The fix keeps a narrow top that rests on the perimeters below, so z 16.7 is printed as on master
(`duck-z16.7.png`, right). The guard test covers that case.

## Not covered

The narrow tops that the area filter of `discover_vertical_shells()` removes, rather than its
opening, behave the same way (for example, the floor of a cone-shaped cavity with `partial` shells).
That is follow-up #839.

## Files

- `reproducer-on-master.txt`, `reproducer-on-head.txt`, `guard-on-master.txt`,
  `guard-on-200d768445.txt`, `guard-on-head.txt`, `fff-print-tags-on-head.txt`,
  `ctest-on-head.txt`: transcripts.
- `per-role-tables.txt`: extrusion length per role and model, master vs fix.
- `duck-z16.2.png`, `duck-z16.7.png`: the layer from the G-code with the layer below in grey, and the
  top solid infill in red.
- `scripts/confirm.sh`: the run (build, tests, slices); `scripts/role_table.py`,
  `scripts/role_diff_by_layer.py`, `scripts/render_duck.py`: the analysis of the G-code.
- `models/`: the two small extra models.
