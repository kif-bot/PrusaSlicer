# #149 "Don't support bridges: bridges are not anchored with snug/grid support" (upstream `prusa3d/PrusaSlicer#15092`): triage on master d61f8241ca

**Verdict:** reproduced. The behaviour is **pre-existing**: master and 2.9.7 are identical to within 0.1 mm² of interface.

**What happens:** with snug support and `dont_support_bridges`, the 12 × 80 mm overhanging plate gets interface only in thin strips under its edge perimeters.
- **Only 9%** of the bridge layer has interface under it.
- **384 of the 392 bridge-line ends have nothing under their first 1.5 mm.**

**Root cause, in two parts:**
1. `remove_bridges_from_contacts()` removes every bridge surface from the contact area. It does not check that the bridge is anchored on the object.
2. The code meant to add support back along the bridge's unsupported edges has been **dead since 2.6**. `LayerRegion::m_unsupported_bridge_edges` is only filled inside a commented-out block.

## Reproduction

- **Binary.** Master launcher c15ffa8c86. In the engine and domain libraries, `git diff --stat c15ffa8c86 d61f8241ca` touches only `GCode.cpp` (filament end G-code), `SequentialArrange.*` and a tooltip. None of these affects geometry.
- **Project's own configuration.** It loads and slices:
  - Original Prusa MK3.5 0.4, a custom 0.20mm SPEED profile.
  - `support_material = 1`, `support_material_style = snug`, `dont_support_bridges = 1`, `support_material_buildplate_only = 1`.
  - Contact distance 0.25, 3 interface layers at 0.2 spacing, closing radius 2.
  - **`bridge_angle = 90`** (forced), Arachne, 2 perimeters.
  ```
  HOME=<fresh> slic3r-app-launcher --export-gcode --no-binary-gcode -o out.gcode i149-hot-wheels-launcher-snug-bridges.3mf
  HOME=<fresh> prusa-slicer-2.9.7 --export-gcode --binary-gcode=0 -o out.gcode i149-hot-wheels-launcher-snug-bridges.3mf
  ```
- **Variants on master:**
  - `--support-material-style grid`
  - `--bridge-angle 0` (automatic direction)
  - `--no-dont-support-bridges`
  - `--support-material-closing-radius 7`
- **Measurement** (`scripts/anchor149.py`, `scripts/perim149.py`; arcs split into chords):
  - Extrusions are buffered by half their `;WIDTH`.
  - The support-interface footprint of the support layers just below the bridge layer is intersected with:
    - the bridge layer's footprint;
    - the first 1.5 mm of every straight bridge-infill line, measured from each end;
    - the centreline of the overhang perimeters.

### Defect layer

- **Layer z 10.2 (bottom z 10.0).** A 12 × 80 mm plate (x 83–163.8, y 98.8–111.2) cantilevers from a wall at x ≈ 163–167. Below the plate there is only the wall.
- **Support layers under it:** interface at z 9.75 and z 9.95 (contact distance 0.25). There is no base support in that height range; it is build-plate-only support further down.
- **Layer contents:** bridge infill 2143 mm and overhang perimeters 341 mm. With `bridge_angle = 90`, the bridge lines run across the 12 mm width, along Y.

| build | interface under the bridge layer | first 1.5 mm of each bridge end resting on interface or object | ends with nothing under them | overhang-perimeter centreline over interface | filament / time |
|---|---|---|---|---|---|
| **master (own config: snug)** | **89.6 of 993.9 mm² = 9%** | **mean 1%** | **384 / 392** | 65% | 13.49 g / 33 m 35 s |
| 2.9.7 (own config) | 90.9 mm² = 9% | 1% | 384 / 392 | 65% | 13.47 g / 33 m 32 s |
| master, grid style | 368.4 mm² = 37% | 76% | 2 / 392 | 98% | 15.40 g / 37 m 30 s |
| master, `dont_support_bridges` off | 704.0 mm² = 71% | 72% | 2 / 392 | 72% | 14.87 g / 35 m 11 s |
| master, snug, closing radius 7 | 690.4 mm² = 69% | 71% | 2 / 392 | – | 14.56 g / 34 m 43 s |
| master, `bridge_angle = 0` | 9% | 22% | 22 / 52 | – | 13.48 g / 33 m 37 s |

In the last row the bridge lines run along X, 80 mm long, with only one end on the wall.

- **The interface that exists** is two strips about 1.7 mm wide along the long edges (y 98.1–99.8 and 110.2–111.9), plus a strip at the free end. Most of that strip lies under and outside the external perimeter. The bridge lines end 0.18 mm (median) outside those strips.
- This matches the report: the interface is under the perimeters, not under the start of the bridges.

**Pictures (before only):**
- `i149-z10.2-master.png`: the bridge layer over the interface. Green is the interface at z 9.75 and 9.95, blue lines are the bridge infill.
- `i149-z10.2-zoom-master.png`: the free end of the plate.

## Root cause

1. **The whole bridge surface is removed from the contacts.**
   - `remove_bridges_from_contacts()` is at `src/libslic3r/src/libslic3r/Support/SupportCommon.cpp:70-145`. It is called by snug and grid support (`Support/SupportMaterial.cpp:1308-1310`) and by tree/organic support (`Support/TreeSupport.cpp:297`).
   - At `SupportCommon.cpp:131-134` it adds every `stBottomBridge` fill surface with `bridge_angle >= 0` to `bridges`, then subtracts `bridges` from the contact polygons at `:138`.
   - Overhanging perimeters are treated as bridges only when they are straight **and both ends rest on `lower_layer.lslices`** (`:108-126`). The fill-surface branch has no such anchoring check.
   - Here the plate's bridge rests on nothing but its own overhang perimeters, which themselves need support. All the same, the bridge area is removed, and only the band under the perimeters stays in the contacts.

2. **The intended compensation is dead code.**
   - `SupportCommon.cpp:135-137` subtracts `offset(layerm.unsupported_bridge_edges(), 1.5 mm)` from `bridges`. That band along the bridge's unsupported edges is meant to stay supported ("only support the unsupported edges").
   - `LayerRegion::m_unsupported_bridge_edges` is only appended at `LayerRegion.cpp:812`, which is **inside the commented-out `BridgeDetector` block (`:802-818`)**. Since 2.6, bridge directions come from `detect_bridging_direction()` (`:785`), or from the forced `bridge_angle` (`:782-783`), and the unsupported edges are never computed.
   - So `unsupported_bridge_edges()` is always empty. This also holds in 2.9.7: `version_2.9.7:src/libslic3r/LayerRegion.cpp:782` is inside the comment as well.
   - The `unsupported_dist` that `detect_bridging_direction()` returns at `:785` is discarded.

3. **Why grid "works".**
   - Grid support snaps the contact polygons to the support grid cells (3 mm here) and fills holes: `SupportGridPattern::extract_support()`, smsGrid branch, `SupportMaterial.cpp:623-707`, called from `fill_contact_layer()` at `:1507-1557`.
   - The two edge strips therefore grow into the bridge area, as the reporter observed. It is accidental and generous: +1.9 g and +4 min here.
   - Snug only closes with `support_material_closing_radius` and smooths outward by one extrusion width (`SupportMaterial.cpp:726-735`). Nothing grows toward the bridge anchors.

The static hypothesis in the issue (support interface generation with `dont_support_bridges` and snug style) is right about where the problem shows. The owning code is `remove_bridges_from_contacts()` in `SupportCommon.cpp`, together with the lost unsupported-edge data in `LayerRegion`.

### 2.9.7 comparison

The same code is in `version_2.9.7`:
- `src/libslic3r/Support/SupportCommon.cpp:65` differs from master only in the config and API refactor (diffed).
- `LayerRegion.cpp:753-782` has the same commented-out `m_unsupported_bridge_edges` fill.
- The snug branch is at `SupportMaterial.cpp:724-737` and the call at `:1308`.
- The G-code metrics are identical (table above).

The report is from 2.9.4. Per the reporter, the anchoring regression family dates from 2.6.0. **Pre-existing, not a 3.0 regression.**

## Fix options

**A. Restore the unsupported-edge band in `remove_bridges_from_contacts()` (recommended).**
- **Change:** compute the unsupported edges locally instead of reading the dead member. For each `stBottomBridge` surface, take the part of its contour that does not lie on `lower_layer.lslices` grown by about half the nozzle: `diff_pl(to_polylines(surface.expolygon), expand(lower_layer.lslices, …))`. Subtract `offset(edges, SUPPORT_MATERIAL_MARGIN)` from `bridges`, as `:135-137` intends.
  - The bridge then keeps a 1.5 mm band of interface wherever its edge hangs in the air. That is where the bridge lines start on a plate like this one, and along the free sides.
  - A true bridge between two object walls changes only along its free sides. That band is the pre-2.6 behaviour.
- **Optional refinement:** restrict the band to edges roughly perpendicular to `surface.bridge_angle`, the anchoring edges, so that free sides parallel to the lines are not supported. This saves material, but it needs the angle convention handled carefully.
- **Cleanup:** remove the dead `m_unsupported_bridge_edges` / `unsupported_bridge_edges()`, or fill it in `LayerRegion` from the new computation. A single choke point is better: compute it in `SupportCommon` only.
- **Owning layer:** libslic3r support (`SupportCommon.cpp`). It fixes snug, grid and organic at once.
- **Size:** small. About 20–40 lines plus a Catch2 test of about 80 lines; 0.5–1 day including a corpus diff on support models.
- **Risks:**
  - More interface material on every `dont_support_bridges` print with bridges whose edges are over air. That is the intent, but it is a visible G-code change for grid users too.
  - The grid style already over-covers; with A it may cover slightly more.

**B. Treat a bridge that is not anchored on the object as no bridge.**
- Skip the surface in `:131-134` unless its grown contour touches `lower_layer.lslices` on at least two sides, mirroring the perimeter check at `:108-126`.
- For this model, the whole plate would then be supported, as with `dont_support_bridges` off: +1.4 g. Users who enabled `dont_support_bridges` expect less support, so this is a behaviour decision: **needs-human** if chosen.
- Small.

**C. Workaround for users today** (no code): `support_material_closing_radius` ≥ half the bridge width (7 mm here) gives 69% coverage and 71% held bridge starts, at +1.1 g. Otherwise turn `dont_support_bridges` off. Worth mentioning on the issue.

**Secondary observation (not this issue):** with `bridge_angle = 0` (automatic), `detect_bridging_direction()` picks the 80 mm long axis, anchored only at the wall. Its `unsupported_dist` result is discarded at `LayerRegion.cpp:785`. That belongs to bridge-direction work (E15/E16), not here.

**Recommendation:** fix A as the E16 item for #149 (small, no product decision needed). It restores the documented intent of the existing code ("only support the unsupported edges"), which has been lost since 2.6. Record B only as an alternative if the owner prefers full support of unanchored bridges.

## Test idea (tests/fff_print, Catch2; not built, no build slot)

**Mesh:**
- A 4 × 30 × 10 mm wall standing on the bed.
- A 40 × 12 × 2 mm plate at z 10–12, attached to the top of the wall on one side. It cantilevers 40 mm over the bed.

**Config:** `support_material = 1`, `support_material_style = snug`, `dont_support_bridges = 1`, `support_material_contact_distance = 0.2`, `bridge_angle = 90`, layer height 0.2.

**Assertions:**
- Slice and take the top-contact support layer under z 10.2 (from `PrintObject::support_layers()`, interface extrusions, or directly `SupportGeneratorLayer` polygons via the support generator).
- The interface must cover a band of at least about 1 mm inside the plate along both long edges: `intersection(interface, shrink(plate_outline, 0.5 mm) ∩ expand(plate_long_edges, 1.5 mm))` has an area ≥ 80% of the band.
- Fails on master: about 0%, because the strips lie under and outside the perimeters.
- A second `SECTION` with a real bridge between two walls checks that the middle of the bridge stays unsupported. This guards against option B creeping in.

**Lower-level alternative:** call `remove_bridges_from_contacts()` directly on a hand-built `Layer` / `LayerRegion` with one `stBottomBridge` surface. That needs the test fixtures to construct a `LayerRegion`, which is harder.
