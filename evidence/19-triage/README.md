# E19 triage: Arachne perimeter artefacts (#174–#183)

This is triage evidence only: nothing here changes the slicer. Every measurement comes from G-code of **generated** models.
No third-party or reporter geometry is included.

- **3.0:** master 6a2dc1b268, built as `build/`, and sliced with `build/src/slic3r-app-launcher/slic3r-app-launcher`. Master has moved since then, but the later commits do not touch the Arachne sources or `PerimeterGenerator.cpp`.
- **2.9.7:** built from the public tag `version_2.9.7`, and sliced with `prusa-slicer --no-binary-gcode` and its bundled Prusa profiles.
- **Settings:** MK3S 0.4 nozzle, `0.20mm QUALITY @MK3 0.4`, Generic PLA, arc fitting disabled, `gcode_resolution` 0.0125. The exceptions are listed per case in `scripts/cases.txt`.

## Layout

- `scripts/gen_models.py` writes every model as an STL, plus a `.json` with its ideal cross-section (WKT).
- `scripts/cases.txt` lists the cases as name | model | print profile | filament | extra CLI options.
- `scripts/run30.sh` slices every case with 3.0, both Arachne and Classic. `scripts/run297.sh` does the same with 2.9.7.
- `scripts/gcode_metrics.py` measures the G-code layer by layer:
  - The G-code is parsed with G2/G3 split into chords, into runs separated by travels.
  - Each bead is painted as a capsule whose width comes from E, on a 0.02 mm raster.
  - **gap:** uncovered area inside the ideal outline, shrunk by the bead's rounded-edge allowance.
  - **overlap:** perimeter and gap-fill area covered twice.
  - **tiny runs:** extrusion runs shorter than 1 mm, and whether they are printed before a perimeter they touch.
  - **fold-backs:** consecutive segments with cos < −0.98.
  - **in-air length:** extrusion over no bead of the previous layer.
- `scripts/path_fidelity.py` reports moves per layer, width changes, and the deviation of the external perimeter from the ideal offset.
- `scripts/summarize.py`, `collect.py`, `table.py`, `plots.py` and `enclosed_gaps.py` aggregate the measurements and draw the figures.
- `scripts/e19_experiment.patch` and `scripts/runxexp.sh` are a throw-away patch with environment overrides for the experiments. It was never committed.
- `results/metrics.csv` holds every case × generator × version × measured layer.
- `results/experiment.json` holds the override experiment.
- `results/experiments.md` holds the sensitivity runs and the side findings.
- `png/` holds the figures, and `excerpts/` holds short G-code excerpts.

To reproduce, starting from the repository root:

```
python3 -B evidence/19-triage/scripts/gen_models.py e19/models
cp -r evidence/19-triage/scripts e19/ && cd e19
./scripts/run30.sh ../build/src/slic3r-app-launcher/slic3r-app-launcher
python3 -B scripts/summarize.py out30 models res30.json
```

## Per item (3.0 vs 2.9.7, Arachne vs Classic)

| item | upstream | generated model, metric | 3.0 Arachne | 3.0 Classic | 2.9.7 | verdict |
|---|---|---|---|---|---|---|
| #174 | `prusa3d/PrusaSlicer#3025` | ring R15 with a "7 perimeter" wall of 2.89248 mm, z=2.4 | 7 beads, gap 0, overlap 0 | 75 + 39 runs, 98 runs < 1 mm, gap 5.36 mm² | identical | Classic only. At 2.90 / 2.91 mm, Classic prints a second loop on top (34 mm² overlap). The square frame gives 44 mm². |
| #175 | `prusa3d/PrusaSlicer#14742` | walls 0.5–2.5 mm (0°, 0.5°, 5°, 45°), tubes, tapered fin, half wedges, fins on a 70° wall, 2 hook sweeps of 41 fins | no fold-back; overlap only at small corners (≤ 0.3 mm², ≤ 1 mm long) | Classic gap fill folds back 9.4 mm in the hook fins | same as 3.0 | not reproduced with generated models |
| #176 | `prusa3d/PrusaSlicer#8528` | nested square frames, walls 3–6 mm, 0.8 nozzle, 4 perimeters, 100% infill, z=2.8 | gap 5.52 mm², largest 0.267 mm² at the inner corners | 3.96 mm², largest 0.049 mm² | identical | reproduces. `--wall-transition-angle 30` brings the largest hole down to 0.046 mm². |
| #177 | `prusa3d/PrusaSlicer#13214` | necks plate (0.10 mm layers) / bulge box / triangle lattice | 14 / 4 / 4 "Perimeter" runs of 0.1–0.35 mm per layer, printed before the perimeter they touch | runs < 1 mm are gap fill, printed after the perimeters | 5 / 4 / 4 | reproduces (2.9.7 too) |
| #178 | `prusa3d/PrusaSlicer#14064` | 150 mm bar, arc side R = 1875 mm | deviation 0.0231 mm, chords up to 17.25 mm | 0.0064 mm, chords 8.25 mm | identical | reproduces: `removeColinearEdges` drops vertices by angle only |
| #179 | `prusa3d/PrusaSlicer#12183` | necks / lattice / wedge, solid infill | gap 14.19 / 29.35 / 3.06 mm² | 14.51 / 43.30 / 4.27 mm² | Arachne 13.40 / 32.45 / 3.09 mm²; Classic 10.43 / 19.56 / 3.05 mm² | Arachne no worse than Classic |
| #180 | `prusa3d/PrusaSlicer#12299` | post with a round arm rising along an arc | overhang perimeter 116.1 mm, external perimeter in air 0 | 117.4 mm, 7.5 mm | identical | no Arachne-specific in-air perimeter |
| #181 | `prusa3d/PrusaSlicer#11914` | MINI, cylinder D20, seam | loop closure 0.06 mm | 0.06 mm | identical | not reproduced |
| #182 | `prusa3d/PrusaSlicer#8937` | cylinder D40 (2048 facets) / gear, `gcode_resolution` 0.0125 | dev 0.0147 mm, 129 ext moves / gear 580 ext moves | 0.0065 mm, 129 / 425 | identical | reproduces at a fine resolution. It is identical from 0.0625 mm up. |
| #183 | `prusa3d/PrusaSlicer#10134` | triangle lattice at `gcode_resolution` 0.0125 / 0.0625 / 0.125 | 2801 / 2715 / 2506 perimeter moves per layer, 1478 width changes | 682 / 562 / 559 | identical | reproduces |

## Root causes found (details in `results/experiments.md`)

### #182: hardcoded Arachne simplification

`Arachne/WallToolPaths.hpp` hardcodes these limits, whatever `gcode_resolution` is set to:
- `meshfix_maximum_resolution = 0.5 mm`
- `meshfix_maximum_deviation = 0.025 mm`
- `meshfix_maximum_extrusion_area_deviation = 2.0`

Both the input outline (`WallToolPaths::generate`) and the output lines (`simplifyToolPaths` → `ExtrusionLine::simplify`) use them. With 0.1 / 0.0125 mm instead, the cylinder reaches Classic's 0.0065 mm.

### #183: a new path at every width change

`extrusion_paths_append` (`Arachne/utils/ExtrusionLine.cpp`) calls `PerimeterGenerator::thick_polyline_to_multi_path` with `merge_tolerance = SCALED_EPSILON`. So every width change above 100 nm starts a new `ExtrusionPath`.

The G-code simplification and arc fitting run per path, so they cannot merge across those boundaries. Classic gap fill uses 0.05 mm here.

With 0.05 mm, the lattice has half the width changes (1478 → 722) and 7% fewer moves (2801 → 2604). The remainder comes from genuine width variation and the 0.8 mm skeleton discretisation.

### #178: angle-only collinear test

`removeColinearEdges(prepared_outline, 0.005)` in `WallToolPaths::generate` removes vertices while the turn angle is below 0.005 rad, with no distance limit. The kept chords reach 0.005–0.01·R, so the error grows with the radius: 0.023 mm at R = 1875 mm, whatever `gcode_resolution` is.

This is shown by elimination, since the meshfix overrides change nothing here, and by the pattern: every other Classic vertex is dropped, at a turn of 0.0044 rad.

### #177: short stubs kept and printed first

`WallToolPaths::removeSmallLines` drops an odd open line only if it is shorter than half the smallest width along it. So lines of 0.1–0.35 mm, up to 0.66 mm wide, survive.

`PerimeterOrder` gives open lines area 0, so they sort as innermost and are printed before the loop they touch. Excerpt: `excerpts/i177_necks_arachne_z0.3_stub.gcode`.

### #176: no centre bead at inner corners

With `wall_transition_angle` 10°, the odd centre bead at an inner corner ends in a small closed loop, which leaves triangles on both sides. Arachne has no gap fill to cover them. A 30° transition angle removes them.

## Side findings (not Arachne)

- **Classic double loops (#174):** Classic prints a second loop over a wall that fits exactly an odd number of perimeters, in 2.9.7 and 3.0 alike.
- **Classic gap fill in 3.0:** 3.0 Classic prints no gap fill in 1.00–1.35 mm walls at 100% infill, where 2.9.7 prints one line per wall. See `results/experiments.md`.
- **Classic fold-back:** Classic gap fill folds back 9.4 mm in thin fins (the hook models).
- **Unit slip in `ExtrusionLine::simplify`:** it compares a squared length (nm²) with `scaled(0.025)`, so the "always delete segments below 5 µm" branch acts below 0.16 µm. This is harmless, but it is wrong.
