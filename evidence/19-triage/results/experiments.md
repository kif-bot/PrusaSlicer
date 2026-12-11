# E19 triage: experiments and extra measurements

All numbers come from G-code of the generated models (see `../scripts/gen_models.py`, `../scripts/cases*.txt`).
3.0 = master 6a2dc1b268, 2.9.7 = tag `version_2.9.7`. MK3S 0.4, `0.20mm QUALITY`, arc fitting disabled,
`gcode_resolution` 0.0125 unless stated.

## #176: Arachne holes at the inner corners of 3–6 mm walls (0.8 nozzle, 4 perimeters, 100% infill), z=2.8

| variant (3.0 Arachne) | gap mm² (blobs, largest) | perimeter overlap mm² |
|---|---|---|
| defaults (`wall_transition_angle` 10°) | 5.52 (100, 0.267) | 22.6 |
| `--wall-transition-angle 30` | **2.46 (92, 0.046)** | 15.6 |
| `--wall-transition-length 200%` | 5.28 (104, 0.250) | 21.7 |
| `--wall-distribution-count 3` | 5.53 (100, 0.258) | 19.2 |
| Classic, defaults | 3.96 (148, 0.049) | 359 (double loops, the #174 mechanism) |

The 0.27 mm² holes sit at the inner corners of the frames (`png/i176_corner_arachne.png`). There, the odd centre bead ends in a small
closed loop and leaves a triangle on each side. 2.9.7 gives the same numbers. A 30° transition angle removes them
(largest hole 0.046 mm², like Classic).
Enclosed pockets (0.01–1 mm², surrounded by beads), z=0.4 / 1.6: Arachne 64 / 72 pockets, 5.20 / 5.07 mm²,
largest 0.312 / 0.267. Classic 104 / 120, 2.98 / 3.51 mm², largest 0.037 / 0.049.

## #182 / #183 / #178: patched 3.0 build with environment overrides (`../scripts/e19_experiment.patch`, `../scripts/runxexp.sh`)

- `merge` = `E19_MERGE=0.05`: `extrusion_paths_append` merges widths within 0.05 mm into one path, as Classic gap fill does.
- `res` = `E19_RES=0.1 E19_DEV=0.0125`: Arachne input/output simplification at the G-code resolution scale, instead of the fixed 0.5 / 0.025 mm.
- `both` = both overrides.

Per layer averages (z 0.5–2.85), Arachne:

| case | variant | perimeter moves | ext moves | width changes | deviation max / p99 mm |
|---|---|---|---|---|---|
| cylinder D40 | base | 258 | 129 | 0.3 | 0.0147 / 0.0128 |
| cylinder D40 | res | 258 | 129 | 2.3 | **0.0065 / 0.0063** (Classic 0.0065) |
| gear | base | 918 | 580 | 68 | 0.0308 / 0.0279 |
| gear | res | 1170 | 726 | 139 | 0.0281 / 0.0170 |
| triangle lattice | base | 2801 | 1029 | 1478 | 0.091 / 0.0231 |
| triangle lattice | merge | **2604** | 997 | **722** | 0.091 / 0.0231 |
| triangle lattice | res | 3358 | 1221 | 1971 | 0.091 / 0.024 |
| triangle lattice | both | 3016 | 1188 | 862 | 0.091 / 0.024 |
| bulge box | base | 554 | 308 | 372 | 0.0853 / 0.0758 |
| bulge box | merge | 538 | 292 | 173 | 0.0853 / 0.0758 |
| long arc bar | all four | 42.3 | 27.5 | 0 | 0.0222 / 0.022 (unchanged) |

Classic, same models: cylinder 258 moves, dev 0.0065. Gear 670 / 425 ext moves. Lattice 682. Bulge box 321.
Full numbers: `experiment.json`.

## #178: the long arc (150 mm bar, arc side R = 1875 mm), z=2.0, external perimeter on the arc, |x| < 70 mm

| gcode_resolution | Arachne vertices / longest chord / max deviation | Classic |
|---|---|---|
| 0.00625 | 22 / 17.25 mm / 0.0231 mm (3.7× res) | 30 / 8.25 mm / 0.0064 mm |
| 0.0125 | 22 / 17.25 mm / 0.0231 mm (1.85× res) | 30 / 8.25 mm / 0.0064 mm |
| 0.025 | 14 / 17.55 mm / 0.0237 mm | 14 / 17.55 mm / 0.0237 mm |

The Arachne error does not follow `gcode_resolution`, and the meshfix overrides above do not change it. Arachne keeps
every other vertex of the Classic loop (`png/i178_arc_deviation.png`). A Classic chord of 8.25 mm turns by
8.25/1875 = 0.0044 rad, which is below the fixed 0.005 rad of `removeColinearEdges(prepared_outline, 0.005)` in
`WallToolPaths::generate()`. After a vertex is removed, the 16.5 mm chord turns by 0.0088 rad and stays. The error of that
angle-only test grows with the radius (chords up to 0.01·R). The layers of the prism are identical, so there is no
layer-to-layer wobble; the error is the same chord sag on every layer.

## #175: thin 0° fins (no reproduction with generated models)

- Walls 0.5–2.5 mm (0°, 0.5°, 5°, 45°), tubes, a tapered fin (loft 2.4 → 0.6 mm), half wedges, fins off a 70° wall,
  and two "hook" sweeps (a curved wall turning into a 10 mm fin at 0°, fin width 1.100–1.300 mm in 0.005 mm steps, wall 1.5 / 1.65 mm).
- Arachne: no fold-back (a bead running back over itself) in any of them.
- Classic gap fill folds back 9.4 mm inside the hook fins (18–19 of 20 layers).

## Classic in 3.0 vs 2.9.7 (not Arachne; reported as a side finding)

On the walls plate (41 walls, 0.50–2.50 mm, 100% rectilinear infill, z=2.0), 3.0 Classic prints no gap fill in the
walls of 1.00–1.35 mm, where 2.9.7 prints one 13.3 mm gap-fill line per wall.
Totals: gap fill 7 runs / 99 mm in 3.0 vs 14 runs / 192 mm in 2.9.7. Uncovered area 29.6 mm² (largest 4.8) vs 6.7 mm² (largest 0.13).
The geometry-related settings in the G-code headers are identical.

| wall mm | 3.0 gap fill / infill mm | 2.9.7 gap fill / infill mm |
|---|---|---|
| 1.00 | 0 / 0 | 0 / 6.0 |
| 1.05 | 0 / 18.1 | 13.3 / 16.8 |
| 1.10 | 0 / 16.5 | 13.3 / 18.7 |
| 1.15 | 0 / 10.1 | 13.3 / 14.0 |
| 1.20 | 0 / 11.7 | 13.3 / 15.6 |
| 1.25 | 0 / 13.2 | 13.3 / 17.1 |
| 1.30 | 0 / 14.8 | 13.3 / 18.7 |
| 1.35 | 0 / 16.4 | 13.3 / 14.3 |
| 1.40 | 0 / 12.4 | 0 / 22.3 |
| 1.45 | 0 / 17.6 | 0 / 24.4 |

## #177: short Arachne stubs, 3.0 vs 2.9.7

Short "Perimeter" runs (< 1 mm) printed before a perimeter they touch, per layer:

| model | 3.0 | 2.9.7 |
|---|---|---|
| necks plate, z=0.3 | 14 | 5 |
| necks plate, z=1.5 | 13 | 9 |
| bulge box, first layer | 4 | 4 |
| triangle lattice, z=2.0 | 4 | 4 |

The Arachne sources are a mechanical port of 2.9.7. The extra stubs on the necks plate are not explained yet.
Example: `../excerpts/i177_necks_arachne_z0.3_stub.gcode` (a 0.21 mm out-and-back dot, then a 0.33 mm stub).
