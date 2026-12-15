# #347 Brim traces the whole sliced first layer, including unprintable tips (`prusa3d/PrusaSlicer#15069`)

Fix: branch `epic/44-brim-printed-footprint`, commit `7f5dbcf26d` (`Fix #15069: Brim: Follow the printed first layer, not the sliced shape`).
Base: `master` `40fb171eca`. Release builds of base and head from the same tree, which differ only in
`src/libslic3r/src/libslic3r/Brim.cpp` (base = master's file, head = the fix).

## Root cause and fix

`Brim.cpp` `get_print_object_bottom_layer_expolygons()` returned the raw first-layer slices. A tip thinner than
any extrusion is part of the slice, but nothing prints it, so the brim wrapped the whole geometric tip, up to
4.4 mm (reporter's project) beyond the last printed extrusion. The fix limits these slices to the area that
the layer-0 extrusions reach (perimeters, gap fills, fills; `polygons_covered_by_width()`), each grown by
1.5 x the diameter of the nozzle that prints it: the perimeter extruder for perimeters and gap fills, the solid
or sparse infill extruder for fills, as `ToolOrdering` assigns them. A slice that the grown area covers
completely is kept as it is (no geometry change at all), and if nothing is extruded on layer 0 the slices are used unchanged.

## Unit test (`tests/fff_print/test_skirt_brim.cpp`, "Brim follows the printed first layer, not the sliced shape")

Generated wedge 150 x 5 mm tapering to a sharp tip, brim 5 mm, separation 0.1 mm, nozzle 0.4 and 0.6 mm
(test config with automatic extrusion widths). Checks that no brim point is farther from the layer-0
extrusions than brim width + separation + 1.5 nozzle diameters (5.7 / 6.0 mm), and that the brim of a plain
20 mm cube is unchanged (8 polylines, 757.579 mm, the value of master).

- base: [tests/new-test-base.txt](tests/new-test-base.txt): wedge fails, farthest brim point 8.58 mm (0.4) and 9.76 mm (0.6); cube passes.
- head: [tests/new-test-head.txt](tests/new-test-head.txt): all assertions pass, farthest brim point 4.88 / 4.86 mm.
- `[SkirtBrim],[Skirt],[Brim]`: base: the new test case fails, all others pass ([skirtbrim-base](tests/skirtbrim-base.txt)); head: all pass ([skirtbrim-head](tests/skirtbrim-head.txt)).
- Full ctest on head: 22/22 suites passed ([tests/ctest-head-summary.txt](tests/ctest-head-summary.txt)).

## Reporter's project, base vs head

`Brim shenanigans.3mf` (public attachment of `prusa3d/PrusaSlicer#15069`, Prusa MINI, brim 5 mm outer only), sliced as is,
layer 0 near the tip (red: Skirt/Brim, blue: external perimeter):

| base | head |
|---|---|
| ![base](https://raw.githubusercontent.com/kif-bot/PrusaSlicer/evidence/evidence/347/png/base-r347-3mf.png) | ![head](https://raw.githubusercontent.com/kif-bot/PrusaSlicer/evidence/evidence/347/png/head-r347-3mf.png) |

Innermost brim loop: farthest point from the printed footprint 4.44 -> 0.75 mm, length farther than 1 mm 1.2 -> 0.0 mm, brim length 3232.5 -> 3158.9 mm.
Every other extrusion of the G-code is the same.

The same project with a 0.6 mm nozzle (copy made by [scripts/mk06.py](scripts/mk06.py): nozzle 0.6, all extrusion widths x 1.5; the 3.0 CLI installs only 0.4 mm printer profiles):

| base | head |
|---|---|
| ![base](https://raw.githubusercontent.com/kif-bot/PrusaSlicer/evidence/evidence/347/png/base-r347-n06.png) | ![head](https://raw.githubusercontent.com/kif-bot/PrusaSlicer/evidence/evidence/347/png/head-r347-n06.png) |

The wedge as STL on the MK4 with Classic perimeters, which stop much earlier at the tip (stand-off 14.99 -> 1.02 mm):

| base | head |
|---|---|
| ![base](https://raw.githubusercontent.com/kif-bot/PrusaSlicer/evidence/evidence/347/png/base-r347-mk4-classic.png) | ![head](https://raw.githubusercontent.com/kif-bot/PrusaSlicer/evidence/evidence/347/png/head-r347-mk4-classic.png) |

**Skirt.** The skirt follows the convex hull of the first layer including the brim. With a shorter brim at the tip, the
skirt moves with it: brim 5 mm + skirt at 3 mm, the skirt's extent at the tip moves from x 190.49 / y 168.69 to x 186.38 / y 164.70 (about 4.1 mm along each axis), nowhere else:

| base | head |
|---|---|
| ![base](https://raw.githubusercontent.com/kif-bot/PrusaSlicer/evidence/evidence/347/png/base-r347-mk4-skirt.png) | ![head](https://raw.githubusercontent.com/kif-bot/PrusaSlicer/evidence/evidence/347/png/head-r347-mk4-skirt.png) |

## Margin factor

The margin must cover the corners of the slice that the rounded bead does not reach, otherwise ordinary corners
lose a little brim; anything above that only moves the brim away from a printed tip. Study build: the same code
with the factor read from the environment (not committed), on master `a7e6d37293`; factor 1000 never clips and gave
G-code identical to the base build on all 17 cases of the first comparison set. The head build (factor 1.5, compiled in) reproduces the
1.5 column exactly.

### Tip stand-off by factor

Innermost brim path: farthest point from the printed footprint / its length farther than 1 mm; brim length (mm).

| factor | reporter 0.4 mm | brim mm | reporter 0.6 mm | brim mm | own 40 mm wedge 0.4 mm | brim mm |
|---|---|---|---|---|---|---|
| base | 4.44 / 1.2 | 3232.5 | 6.12 / 1.6 | 2271.2 | 1.92 / 1.4 | 1042.6 |
| 0.5 | 0.49 / 0.0 | 3151.0 | 0.80 / 0.0 | 2194.2 | 0.63 / 0.0 | 1018.6 |
| 0.75 | 0.49 / 0.0 | 3153.0 | 0.80 / 0.0 | 2196.3 | 0.72 / 0.0 | 1021.0 |
| 1.0 | 0.55 / 0.0 | 3155.0 | 0.88 / 0.0 | 2198.3 | 0.81 / 0.0 | 1022.7 |
| 1.25 | 0.65 / 0.0 | 3156.9 | 1.03 / 0.3 | 2200.4 | 0.91 / 0.0 | 1024.5 |
| 1.5 | 0.75 / 0.0 | 3158.9 | 1.18 / 1.0 | 2202.5 | 1.00 / 0.0 | 1026.3 |
| 2.0 | 0.95 / 0.0 | 3162.8 | 1.48 / 1.4 | 2206.6 | 1.21 / 0.8 | 1029.8 |

### Corners: brim unchanged against base?

Isosceles triangle prisms with the given apex angle (the other two corners are (180 - apex) / 2).

| case | 0.5 | 0.75 | 1.0 | 1.25 | 1.5 |
|---|---|---|---|---|---|
| tri20 | changed (-14.1 mm brim) | changed (-11.6 mm brim) | changed (-10.0 mm brim) | changed (-8.3 mm brim) | changed (-6.6 mm brim) |
| tri30 | changed (-6.7 mm brim) | changed (-4.5 mm brim) | changed (-2.9 mm brim) | changed (-1.6 mm brim) | same |
| tri45 | changed (-3.0 mm brim) | changed (-0.8 mm brim) | same | same | same |
| tri60 | changed (-4.6 mm brim) | changed (-1.6 mm brim) | changed (-0.6 mm brim) | same | same |
| tri90 | changed (-2.4 mm brim) | same | same | same | same |
| tri20-classic | changed (-13.7 mm brim) | changed (-11.3 mm brim) | changed (-9.6 mm brim) | changed (-7.9 mm brim) | changed (-6.2 mm brim) |
| tri30-classic | changed (-6.1 mm brim) | changed (-4.1 mm brim) | changed (-2.4 mm brim) | changed (-1.1 mm brim) | same |
| tri45-classic | changed (-2.9 mm brim) | changed (-0.8 mm brim) | same | same | same |
| tri60-classic | changed (-4.6 mm brim) | changed (-1.6 mm brim) | changed (-0.6 mm brim) | same | same |
| tri90-classic | changed (-2.3 mm brim) | same | same | same | same |
| tri20-n06 | - | changed (-13.2 mm brim) | changed (-11.5 mm brim) | changed (-9.7 mm brim) | changed (-8.0 mm brim) |
| tri30-n06 | - | changed (-5.6 mm brim) | changed (-3.7 mm brim) | changed (-2.3 mm brim) | changed (-0.9 mm brim) |
| tri45-n06 | - | changed (-1.4 mm brim) | same | same | same |
| tri60-n06 | - | changed (-2.3 mm brim) | changed (-1.3 mm brim) | same | same |
| tri90-n06 | - | changed (-3.1 mm brim) | changed (-1.5 mm brim) | changed (-0.5 mm brim) | same |

Choice: **1.5**. It is the smallest factor at which every corner of 45 degrees or more keeps its brim at both nozzle sizes
(1.0 changes the 60 degree triangle, 1.25 the 45 degree corners at 0.6 mm), and at 0.4 mm even 30 degree corners stay unchanged.
The price is 0.25 nozzle diameters of stand-off per 0.25 of factor at a tip: 0.75 mm instead of 0.65 mm (1.25) on the reporter's project.
Tips of 20 degrees and less (and 30 degrees at 0.6 mm) are not printed to the end and change, which is the intended behaviour.

Nozzle per region: the margin of an extrusion uses the nozzle of the extruder that prints it, so a region printed
with a larger nozzle gets a larger margin around exactly the extrusions that nozzle lays down. The perimeter extruder
prints the outline of a region on the first layer (external perimeter and gap fill), so it decides the margin at tips.

Corner models: [scripts/gencorners.py](scripts/gencorners.py) (0.4 mm, MK4), `mk06.py --triangle N` (0.6 mm).

## Comparison set (CLI, base `40fb171eca` vs head `7f5dbcf26d`)

Profiles `Prusa MK4 0.4`, `0.20mm SPEED @MK4 0.4`, `Prusament PLA @MK4 0.4` unless the case is a project; text G-code.
Command lines: [scripts/run-corpus.sh](scripts/run-corpus.sh). Generated models: [scripts/genmodels.py](scripts/genmodels.py),
[scripts/gencorners.py](scripts/gencorners.py). `duplo`, `oo`: public attachments of `prusa3d/PrusaSlicer#13559`, copied
with [scripts/prep3mf.py](scripts/prep3mf.py) `--mk4` (printer replaced by the MK4, print settings untouched).
Metrics: [scripts/a347b.py](scripts/a347b.py) with [scripts/gana.py](scripts/gana.py) (G2/G3 arcs are sampled into points).
"identical" = all non-comment lines and `;TYPE:` lines of the G-code are equal. For every changed case,
[scripts/nonbrim_equal.py](scripts/nonbrim_equal.py) confirms that all non-Skirt/Brim extrusions are equal.
The printed footprint is the union of all non-brim layer-0 extrusions buffered by 0.2 mm, so at 0.6 mm (0.75 mm first-layer lines)
the absolute stand-offs read about 0.18 mm high; base and head are measured the same way.

| case | model | G-code toolpaths | Skirt/Brim mm base -> head | innermost brim stand-off mm base -> head | its length > 1 mm from print, mm | Skirt/Brim extents head (base) |
|---|---|---|---|---|---|---|
| cube-brim | 10 mm cube, brim 5 | identical | 533.8 | 0.49 | 0.0 | x 115.76..134.24 y 95.77..114.24 |
| cube-brim-classic | same, Classic perimeters | identical | 533.8 | 0.49 | 0.0 | x 115.76..134.24 y 95.77..114.24 |
| cube-brim-skirt | cube, brim 5 + skirt | identical | 708.1 | 0.49 | 0.0 | x 112.41..137.59 y 92.41..117.59 |
| cube-nobrim-skirt | cube, no brim, skirt | identical | 110.4 | 2.66 | 53.8 | x 117.31..132.69 y 97.31..112.69 |
| cube-x3 | 3 instances, brim + skirt | identical | 1522.3 | 0.49 | 0.0 | x 104.87..145.13 y 84.87..125.13 |
| tt-inner | tube in tube, inner+outer brim 3 | identical | 1189.9 | 0.40 | 0.0 | x 107.59..142.41 y 87.59..122.41 |
| tt-inner-classic | same, Classic | identical | 1189.9 | 0.40 | 0.0 | x 107.59..142.41 y 87.59..122.41 |
| tt-inner-x2 | same, 2 instances | identical | 2379.7 | 0.40 | 0.0 | x 89.67..160.34 y 87.59..122.41 |
| mush-support | mushroom with support, brim + skirt | identical | 436.0 | 0.49 | 0.0 | x 105.79..144.21 y 85.79..124.21 |
| duplo-n3 | #348 reporter project (duplo), 3 instances | identical | 6520.4 | 0.66 | 0.0 | x 73.11..156.88 y 62.48..167.50 |
| oo-n2 | #348 reporter project (oo), 2 instances | identical | 2847.8 | 0.31 | 0.0 | x 65.10..164.73 y 91.30..138.84 |
| duplo-n1-classic | duplo, Classic | identical | 2177.3 | 0.66 | 0.0 | x 73.11..110.89 y 62.48..115.07 |
| tri90 | triangle prism, apex 90 deg (45 deg corners) | identical | 1166.0 | 0.67 | 0.0 | x 110.85..140.67 y 79.44..130.55 |
| tri90-classic | same, Classic | identical | 1166.0 | 0.66 | 0.0 | x 110.85..140.67 y 79.44..130.55 |
| tri60 | triangle prism, 60 deg corners | identical | 1029.6 | 0.64 | 0.0 | x 109.45..143.73 y 85.89..124.11 |
| tri60-classic | same, Classic | identical | 1029.6 | 0.64 | 0.0 | x 109.45..143.73 y 85.89..124.11 |
| tri45 | apex 45 deg | identical | 965.6 | 0.67 | 0.0 | x 109.24..145.52 y 89.37..120.64 |
| tri45-classic | same, Classic | identical | 965.6 | 0.66 | 0.0 | x 109.24..145.52 y 89.37..120.64 |
| tri90-n06 | same, 0.6 mm nozzle | identical | 824.7 | 1.11 | 1.2 | x 75.29..114.60 y 75.29..114.60 |
| tri60-n06 | same, 0.6 mm nozzle | identical | 731.5 | 1.15 | 1.4 | x 73.31..111.24 y 73.30..111.07 |
| tri45-n06 | same, 0.6 mm nozzle | identical | 684.5 | 1.10 | 0.6 | x 72.31..109.02 y 72.30..109.01 |
| tri30 | apex 30 deg | identical | 892.0 | 0.98 | 0.0 | x 106.22..143.73 y 93.06..116.95 |
| tri30-classic | same, Classic | identical | 892.0 | 0.93 | 0.0 | x 106.22..143.73 y 93.06..116.95 |
| tri30-n06 | same, 0.6 mm nozzle | **changed** (Skirt/Brim only) | 632.9 -> 632.0 | 1.60 -> 1.54 | 1.8 -> 1.7 | x 71.78..106.71 y 71.78..106.71 (x 71.73..106.71 y 71.72..106.71) |
| tri20 | apex 20 deg | **changed** (Skirt/Brim only) | 841.0 -> 834.4 | 1.38 -> 1.01 | 0.9 -> 0.0 | x 106.37..144.01 y 95.58..114.41 (x 105.99..144.01 y 95.58..114.42) |
| tri20-classic | same, Classic | **changed** (Skirt/Brim only) | 841.0 -> 834.7 | 1.36 -> 1.01 | 0.9 -> 0.0 | x 106.35..144.01 y 95.58..114.41 (x 105.99..144.01 y 95.58..114.42) |
| tri20-n06 | same, 0.6 mm nozzle | **changed** (Skirt/Brim only) | 597.1 -> 589.1 | 2.22 -> 1.55 | 2.5 -> 1.7 | x 71.89..105.05 y 71.88..105.05 (x 71.48..105.05 y 71.49..105.05) |
| r347-3mf | #347 reporter project (MINI 0.4) | **changed** (Skirt/Brim only) | 3232.5 -> 3158.9 | 4.44 -> 0.75 | 1.2 -> 0.0 | x 31.96..148.92 y 28.42..141.95 (x 31.96..151.59 y 28.42..144.51) |
| r347-n06 | same project, 0.6 mm nozzle copy | **changed** (Skirt/Brim only) | 2271.2 -> 2202.5 | 6.12 -> 1.18 | 1.6 -> 1.0 | x 31.70..148.31 y 28.16..141.37 (x 31.70..151.84 y 28.16..144.79) |
| r347-mk4 | #347 wedge STL, MK4 | **changed** (Skirt/Brim only) | 3233.5 -> 3166.3 | 4.11 -> 0.75 | 1.0 -> 0.0 | x 65.25..182.48 y 46.97..160.76 (x 65.25..184.89 y 46.97..163.11) |
| r347-mk4-classic | same, Classic | **changed** (Skirt/Brim only) | 3233.5 -> 2957.2 | 14.99 -> 1.02 | 1.0 -> 0.6 | x 65.25..174.96 y 46.97..153.50 (x 65.25..184.89 y 46.97..163.11) |
| r347-mk4-skirt | same, brim 5 + skirt 3 mm | **changed** (Skirt/Brim only) | 3598.4 -> 3521.9 | 4.11 -> 0.75 | 1.0 -> 0.0 | x 61.33..186.38 y 43.09..164.70 (x 61.33..190.49 y 43.09..168.69) |
| w347 | own 40 mm wedge, MK4 | **changed** (Skirt/Brim only) | 1042.6 -> 1026.3 | 1.92 -> 1.00 | 1.4 -> 0.0 | x 101.78..149.23 y 95.78..114.22 (x 100.80..149.23 y 95.78..114.22) |


All 23 ordinary cases (cube, cube with brim and skirt, no brim, 3 instances, support, tube-in-tube with inner brim, the
two #348 reporter projects, Arachne and Classic, corners of 45 degrees and more at both nozzles, 30 degrees at 0.4 mm) are identical.
The changed cases are the sharp tips: the reporter's wedge (all variants), the own wedge, the 20 degree triangle and the 30 degree triangle at 0.6 mm.

## Not verified

No print on real hardware (label `needs-print-test`): that the shortened brim at an unprinted tip holds the part at least as well.
