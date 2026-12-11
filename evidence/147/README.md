# #147: Top solid infill in mid-air at 0 % infill

Triage on master `01f85b6718`, project `i147-TPUDuckNoInfillBugSample` with its own configuration.

Layer 161 (z 16.2): 1.7 mm of `Top solid infill` in two short lines, 1.5 mm inside the inner perimeter. The layer below has only perimeters there (0 % infill), so the lines have nothing under them.

`sheets/layer-161.png` (the layer below in grey).

---

# Fix (PR #849)


Fixed on branch `epic/16-top-in-mid-air`, head `c7b1fb2c91`, on master `2cd8a2f970` (PR #849, round 2, rebased onto
master after #771, #831 and #840 merged):
- `2e1549a02f`: the test that reproduces the bug;
- `892ebebb31`: the fix;
- `c7b1fb2c91`: the guards, for narrow tops that rest on the layer below.

Two earlier versions are compared below:
- **round 1, `e808fd1885`:** counted only the perimeters and gap fill of the layer below as support;
- **the first version, `200d768445`:** looked only at the solid infill of the narrow top's own layer.

## Triage

The project of the issue is the TPU duck attached to upstream `prusa3d/PrusaSlicer#13296`. It is not
included here because it is 2 MB; it is linked from the issue. It is sliced with its own settings:
- `fill_density = 0%`, `layer_height = 0.1`, `perimeters = 3`, Arachne;
- `top_solid_layers = 5` on the object;
- `ensure_vertical_shell_thickness` resolves to `enabled`;
- two printing regions.

It is also sliced with `partial` shells. The reported layer 161 is z 16.2. Master prints 1.68 mm of top
solid infill there, 1.3 to 1.5 mm away from anything printed on z 16.1 (`duck-z16.2.png`, left). The
spot is the lowest tip of a small cavity inside the duck, about 0.6 mm wide, which starts in the void of
the 0 % infill.

2.9.7 has the same code (read, not run):
- upstream `version_2.9.7` `src/libslic3r/PrintObject.cpp:1074`, `:1676` and `:1708`;
- `src/libslic3r/LayerRegion.cpp:478`, `:506` and `:539`.

So the bug is not a regression of 3.0. The upstream report was made on 2.8.0.

## Root cause

Line numbers are on `2cd8a2f970`.

1. `PrintObject::detect_surfaces_type()` keeps a top sliver of 0.12 x 0.18 mm (0.016 mm²) on z 16.2
   under the tip of the cavity. Its opening only removes parts narrower than twice the external
   perimeter width / 10, that is 0.09 mm (`PrintObject.cpp:1183`, `:1192`).
2. `PrintObject::discover_vertical_shells()` projects this top down as shells, grown by 0.05 x spacing
   (`PrintObject.cpp:1489`). The duck has two regions and no interface shells, so it takes the branch
   over all regions (`:1486`). The regularization opening, with the radius 0.5 x 0.65 x the solid
   infill spacing + 5 % (`:1833`, `:1839`), removes the duck's shell candidates of z 15.6 to 16.2:
   - they are narrower than about 0.28 mm;
   - the area filter after the opening (`:1868`) had nothing left to remove there;
   - that is intended: shells this narrow cannot be printed.

   The reproducer's 0.25 mm square cavity goes the other way. Its grown projection (about 0.29 mm)
   passes the opening, and the area filter removes it as too small. Either way, the layers below get no
   solid infill under the top.
3. `LayerRegion::process_external_surfaces()` then grows the sliver into the sparse infill:
   - by `expansion_min`, which is the perimeter spacing, 0.43 mm on every side
     (`LayerRegion.cpp:487`, `:510`, `:515`, `:569`);
   - it becomes a top surface of 1.0 x 1.0 mm (0.796 mm²);
   - at 0 % infill the sparse infill is void, and there is no shell below, so the top hangs in the air.
4. `Fill` prints it: 1.68 mm of `Top solid infill` on z 16.2.

The two steps disagree. `discover_vertical_shells()` gives a top this small no shells, and
`process_external_surfaces()` makes it printable anyway.

Other steps play no role:
- `discover_horizontal_shells()` skips the region, because `ensure_vertical_shell_thickness` is not
  `disabled` (`PrintObject.cpp:3270`);
- `clip_fill_surfaces()` is commented out (`PrintObject.cpp:417`).

## Fix

`LayerRegion::process_external_surfaces()` moves a narrow top surface to the sparse zone before the
expansion when all of these hold:
- `ensure_vertical_shell_thickness` is not `disabled`;
- the top disappears under the opening radius of `discover_vertical_shells()`, now shared through
  `LayerRegion::narrow_vertical_shell_radius()`;
- it does not touch the solid infill of its layer;
- it does not rest on what the layer below prints.

Such a top is filled like the sparse infill around it: not at all at 0 %, and with sparse lines where
they reach it at higher densities. A narrow top that borders solid infill, or rests on the layer below,
grows as on master. When `ensure_vertical_shell_thickness` is `disabled`,
`discover_horizontal_shells()` adds shells under the grown tops later, so nothing changes there.

"What the layer below prints" is the union of two parts:
- **perimeters and gap fill:** the outline of the layer below (`lslices`) minus the area inside its
  perimeters (the `fill_expolygons()` of its regions);
- **solid infill:** its solid fill surfaces (everything but `stInternal`), as they were before
  `process_external_surfaces()` started.

The union is opened by 0.1 perimeter width and grown by 0.6 of it. That drops the zero-width slivers
where two regions meet and leaves half a perimeter width of tolerance for the steps between the layers.

`PrintObject::process_external_surfaces()` processes the layers of a region in parallel, so the fill
surfaces of the layer below change at the same time. Before that loop, as it already does for
`surfaces_covered`, it now copies the solid fill surfaces of each layer that lies under a top surface
in a region that ensures vertical shells. The copy is a polygon copy only. The boolean operations run
only when a narrow-top candidate exists.

The fix does not depend on which filter removed the shells. It asks whether the narrow top rests on
anything printed. For example, the reviewer's case of a narrow cavity over the bottom shell of a larger
cavity is kept, because its floor rests on that shell.

## Tests

In `tests/fff_print/test_shells.cpp`, with 0 % infill, 2 perimeters, 0.2 mm layers and `partial`
vertical shells.

**Reproducer** (`2e1549a02f`), "Top solid infill of a narrow cavity floor is not printed in mid-air":
- a 20 mm cube with a 0.25 x 0.25 mm cavity from z 10.05, whose shells the area filter removes;
- it measures, per layer, the top solid infill that no extrusion of the layer below covers;
- fails on master with 2.68 mm.

**Guards** (`c7b1fb2c91`), "Top solid infill of a narrow top resting on the layer below is printed":
- **on perimeters:**
  - a 20 mm block, a one-layer ledge sticking out by 0.6 mm, then a block 0.3 mm narrower;
  - this leaves a narrow top over the perimeters of the layer below;
  - more than 10 mm of top solid infill on z 10.2 is required;
  - fails on the first version `200d768445` with 0.
- **on solid infill:**
  - a slot cavity 0.25 mm wide and 8 mm long, long enough to keep its shells;
  - more than 10 mm of top solid infill on its floor, z 10.0, is required;
  - fails on round 1 `e808fd1885` with 0.
- both pass on master.

## Results

| Check | master `2cd8a2f970` | round 1 `e808fd1885` | fix `892ebebb31` |
|---|---|---|---|
| reproducer | **fails**, 2.67696 (`reproducer-on-master.txt`) | passes | **passes** (`reproducer-on-head.txt`) |
| guards | pass (`guards-on-master.txt`) | **slot case fails**, 0.0 (`guards-on-round-1.txt`) | **pass** (`guards-on-head.txt`) |
| `[Shells],[Fill],[Perimeters],[Bridging],[SpeedLimits],[PrintObject],[Layers],[Multi]` | | | 71 test cases, 47989 assertions pass (`fff-print-tags-on-head.txt`) |
| ctest `-j4` | | | 22 of 22 suites pass (`ctest-on-head.txt`) |
| duck, top solid infill on z 16.2 | 1.679 mm | 0 | **0** |
| duck, top solid infill on z 16.7 | 2.447 mm | 2.447 mm | **2.447 mm** |
| duck with `partial`, top solid infill on z 16.2 | 1.679 mm | 0 | **0** |
| duck with `partial`, top solid infill on z 24.0 | 0.512 mm | 0 | **0.512 mm** |

Where the numbers come from:
- **master column:** a build of the head with the three changed files of master (`LayerRegion.cpp`,
  `LayerRegion.hpp`, `PrintObject.cpp`);
- **round-1 guards:** a build of the head with the `LayerRegion.cpp` of `e808fd1885` and master's
  `LayerRegion.hpp` and `PrintObject.cpp`;
- **the other round-1 cells:** from the round-1 runs; the duck with `partial` on z 24.0 is from the
  review.
- **`200d768445`:** it removed the z 16.7 top too (0 mm), as described below.

## Effect on the G-code

Master vs fix at 0 % and 15 % infill, 26 slices each, all sliced without errors:
- the duck project, with its own settings and with `--ensure-vertical-shell-thickness partial`;
- `tests/data`: `cube_with_hole`, `cube_with_concave_hole`, `sloping_hole`, `two_hollow_squares`,
  `extruder_idler`, `frog_legs`, `ipadstand`, `pyramid`, `A`;
- `models/cube_with_sliver.stl` and `models/roof_on_block.obj`.

The `tests/data` and extra models use the `Prusa MK4 0.4` printer, `0.20mm SPEED @MK4 0.4` print and
`Prusament PLA @MK4 0.4` material profiles. Arc fitting is off, so the lengths can be summed. The full
tables are in `per-role-tables.txt` (`scripts/role_table.py`). The only changes:

| slice | role | master | fix | diff | layers |
|---|---|---|---|---|---|
| duck, 0 % | Top solid infill | 953.79 mm | 952.11 mm | -1.68 mm | z 16.2 only |
| duck, 15 % | Top solid infill | 954.50 mm | 952.82 mm | -1.68 mm | z 16.2 only |
| duck `partial`, 0 % | Top solid infill | 843.62 mm | 841.94 mm | -1.68 mm | z 16.2 only |
| duck `partial`, 15 % | Top solid infill | 844.32 mm | 842.64 mm | -1.68 mm | z 16.2 only |

This is the top solid infill in mid-air from the issue. Every other role and layer of the duck, and
every role of the other 11 models, is identical. That includes the closing radius of
`process_external_surfaces()`, which now uses the shared helper. At 15 % the sliver that becomes
sparse gets no sparse lines, because it is too narrow.

## The z 16.7 and z 24.0 findings

Both earlier versions removed a top that was supported.
- **z 16.7, the first version `200d768445`** (`duck-z16.7.png`, middle):
  - it checked only the solid infill of the same layer, and removed 2.45 mm of top solid infill;
  - that top is a narrow floor of the cavity, resting on the cavity's perimeters of z 16.6;
  - removing it left an unfilled step on a visible surface;
  - round 1 added the perimeters and gap fill of the layer below.
- **z 24.0, round 1 `e808fd1885`, with `partial` shells** (found in the review of round 1):
  - it removed a 0.51 mm segment resting on the solid infill of z 23.9;
  - a closed slot 0.25 to 0.27 mm wide also lost its whole floor of about 25 mm;
  - this round adds the solid infill of the layer below.

The fix prints both as master does (`duck-z16.7.png`, right; `duck-partial-z24.0.png`). The guards
cover both cases.

## Scope, and what is not covered

The fix covers narrow tops: those that disappear under the opening of `discover_vertical_shells()`,
about 0.28 mm wide with the flows of the tests.

With `partial` shells at 0 % infill, the floor of a wider closed cavity still prints top solid infill
in mid-air, as on master:
- the review measured box cavities 0.30 to 1.0 mm across;
- the area filter of `discover_vertical_shells()` drops their shells, while their floor is too wide to
  count as narrow;
- this is follow-up #839.

With `enabled` shells, the solid added next to a cavity usually reaches its floor, so box cavities are
not affected. The duck's z 16.2 sliver is an exception, because it is a thin sliver beside the cavity.

## Files

- `reproducer-on-master.txt`, `reproducer-on-head.txt`, `guards-on-master.txt`,
  `guards-on-round-1.txt`, `guards-on-head.txt`, `fff-print-tags-on-head.txt`, `ctest-on-head.txt`:
  transcripts.
- `per-role-tables.txt`: extrusion length per role and slice, master vs fix.
- `duck-z16.2.png`, `duck-z16.7.png`, `duck-partial-z24.0.png`: the layer from the G-code with the
  layer below in grey, and the top solid infill in red.
- `scripts/confirm.sh`: the run (build, tests, slices); `scripts/role_table.py`,
  `scripts/role_diff_by_layer.py`, `scripts/render_duck.py`: the analysis of the G-code.
- `models/`: the two small extra models.
