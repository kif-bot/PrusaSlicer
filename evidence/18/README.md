# E18 triage: modifiers and paint split regions (#166–#173)

Every issue was sliced with its own project file (attached to the upstream report; not copied here)
by the master CLI (b1872db96b with #742/#743, which only make slicing deterministic) and by the 2.9.7
CLI (`--no-binary-gcode`). `scripts/slice.sh` and `scripts/slice1.sh` run the slices. #170 has no project;
`scripts/mk170.py` builds test projects from the #167 project. Pictures are drawn from the G-code
with `scripts/render.py` (extrusions coloured by role).

**Master and 2.9.7 give the same result for every issue.** None of them is a 3.0 regression.

## Group A: a modifier splits the perimeters (#166, #167)

A modifier or paint creates a separate print region. `Layer::make_perimeters` generates the
perimeters of regions together only if `has_compatible_layer_regions` holds. That needs the same
perimeter extruder, perimeter count, perimeter width, perimeter and external perimeter speeds and
gap fill speed. Otherwise each region gets its own closed loops, including an external perimeter
along the modifier border inside the object.
- **#166** (speed-only modifier): `png/i166-{master,297}.png`, z 2.02. The object is cut along the
  modifier border: two closed perimeter sets meet inside the object. 146 perimeter paths on both.
- **#167** (modifier with 3 perimeters instead of 2): `png/i167-{master,297}.png`, z 10.2. Two
  rectangles with their own external and inner perimeters, meeting at the modifier border. Same path
  counts on both.

This has been the 2.x design since modifiers exist; changing it is a product decision (NEEDS-HUMAN).

## #168: no sparse infill in a thin column for 5 layers

Reproduced: on the column of the #168 project, layers z 39.89–40.89 have no sparse infill, then
z 41.14–41.89 have a ring of solid infill, then the modifier's gyroid starts at 42.14
(`i168-layers.txt`; `png/i168-master-39.6.png` is the last layer with infill, `png/i168-master-41.4.png`
a layer of the solid ring). 2.9.7 is identical.

The gap is **not caused by the modifier**:
- with the modifier settings removed, the same column has no sparse infill at z 24.39–25.39 and
  39.89–40.89, on master and on 2.9.7 (`i168-layers.txt`, "without the modifier settings");
- with the base pattern grid instead of adaptive cubic (modifier unchanged) every layer has infill.

The column is about 9 mm wide inside the perimeters. 15% adaptive cubic far from the surfaces uses
its largest cubes, whose lines can miss a 9 mm section for several layers. The solid ring comes from
the modifier's 4 perimeters: it lies under the extra perimeters of the modifier region and
disappears without the perimeter override (variant `noper`) and stays with the perimeter override alone (variant `onlyper`). 2.9.7 does the same.

## #169: the modifier's fill angle also turns the solid layers

`fill_angle` is a single setting for sparse and solid infill (also in 2.9.7, "Default base angle for
infill orientation"). With the modifier's 90° the solid and top layers run at 90°/0°; without it at
45°/135° (`i169-angles.txt`). Identical on 2.9.7. This works as designed; a separate solid infill angle
would be a new setting (NEEDS-HUMAN).

## #170: a height range's layer height is ignored with a variable layer height profile

`i170-layer-heights.txt`, a box with a 0.1 mm profile and a height range 5–10 mm with
`layer_height` 0.3:
- profile and range: 0.10 mm everywhere, the range is ignored;
- range only: 0.30 mm from 5.2 to 10.0;
- profile only: 0.10 mm.
Identical on 2.9.7. The profile, when present, replaces the layer heights from the ranges.
Which should win is a product decision (NEEDS-HUMAN).

## #171 and #172: adaptive cubic density of a modifier or range spreads over the object

One root cause. `adaptive_fill_line_spacing` (`Fill/FillAdaptive.cpp`) builds one octree per object
from the **average** density (and width) of all regions with adaptive cubic, and one for support
cubic. Every adaptive region of the object uses it. A denser modifier or range thus makes the whole
object denser and itself sparser than set.
- **#171**: `png/i171-{master,297}-z60.png`, z 60, below the height ranges. Objects 3 (denser
  adaptive cubic range, at x 65 y 89) and 6 (adaptive cubic modifier at 65%, at x 125 y 33) have
  denser infill than the other objects, in layers that neither the range nor the modifier covers.
- **#172**: `png/i172-{master,297}.png`, z 18. In `box-adaptive-cubic-to-adaptive-cubic` (bottom
  left, x 152 y 184) the 5% base part has the same infill as the 60% modifier part. It is much denser
  than the 5% adaptive base of `box-adaptive-cubic-to-grid` (top right, x 222 y 309), whose modifier is
  not adaptive and so does not count in the average. `box-support-cubic-to-support-cubic` (bottom
  right) behaves like the adaptive pair.
Identical on 2.9.7. #172 is a duplicate of #171.

## #173: painted fuzzy skin on unpainted perimeters

`png/i173-{master,297}-z71.png` (`scripts/fuzzplot.py`): the perimeters of z 71 with the painted
facets crossing that layer (green). On the long walls only the painted parts are fuzzy. The small
islands (the window frames, about 3 × 2.5 mm) are fuzzy on all sides, including the sides facing
inwards, which are not painted. Identical on 2.9.7. `scripts/fuzzpaint.py` measures this over the
whole print. The fuzzy region is computed by `fuzzy_skin_segmentation_by_painting` (the
multi-material segmentation, limited to one external perimeter width); the islands end up fully
inside it.
