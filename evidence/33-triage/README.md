# E33 triage: geometry kernels (#278–#285)

This is triage evidence only: nothing here changes the slicer. Every published measurement comes from **generated** models
(`scripts/gen_models.py`) or from the code. No reporter geometry, project file or reporter result is included; where a
reporter's file was checked privately, the table only says whether it also reproduces.

- **3.0:** fork master 0f82746e90, built as `build/`, sliced with `build/src/slic3r-app-launcher/slic3r-app-launcher`.
  The kernel reproducers are three Catch2 tests in `slic3r-biz-algorithms` (a copy is in `scripts/ClipperUtilsTests.cpp`),
  built on top of that master. They are not part of any PR.
- **2.9.7:** built from the public tag `version_2.9.7` (CLI only: GUI, tests and STEP off; deps from its own `deps/`),
  sliced with `prusa-slicer --no-binary-gcode` and its bundled Prusa profiles.
- **Settings:** MK3S 0.4 (`0.20mm QUALITY @MK3 0.4`, Generic PLA), arc fitting off, skirts off. #280 uses a 0.8 nozzle with
  the honeycomb-panel settings listed as `HSW` in `scripts/run30.sh`. #281 with two extruders uses the MK3S MMU3 printer.
  Cases that 2.9.7 rejects as outside the MK3S bed (209.5 mm bins, the 240 mm tray at 45°, the panel at 30°) were rerun on
  2.9.7 with a 400 × 400 mm bed shape and nothing else changed (`scripts/cases297_bigbed.txt`).
- **Bounds:** every run goes through `scripts/bounded.py`, with a wall-clock timeout and an address-space cap of 24 GB
  (inside a 20 GB memory limit). It records elapsed time and peak RSS: `ru_maxrss` of the child, the same value as
  `/usr/bin/time -v`. Machine: 8 CPUs.

## Layout

- `scripts/gen_models.py` writes every model (`python3 -B scripts/gen_models.py models`, then
  `python3 -B scripts/gen_models.py models280 --sweep280`). `results/models_index.json` and `results/models280_index.json`
  list them, with triangle counts and expected heights. Needs numpy, trimesh and manifold3d.
- `scripts/cases*.txt` list the cases as name | model | printer set | timeout s | address-space GB | extra CLI options.
- `scripts/run30.sh` and `scripts/run297.sh` slice the cases. `scripts/build30.sh` and `scripts/build297.sh` build and run
  everything. The 2.9.7 build with CMake 4 needs `CMAKE_POLICY_VERSION_MINIMUM=3.5`, and it needs GLEW from the deps
  even with the GUI off.
- `scripts/gcode_layers.py` measures the extrusion length per role and layer (G2/G3 included).
- `scripts/shell_layers.py` lists, for the #280 panels, the layers of the straight wall part (z 1.1–4.7) that carry solid infill.
- `scripts/summarize.py` writes `results/metrics.csv` and `results/summary.md` (every case, both versions).
- `scripts/clip_bbox_port.py` is a line-by-line Python port of the #278 function, with a random sweep
  (`results/clip_bbox_port.txt`).
- `results/unit_tests.txt` holds the Catch2 output of the three reproducers (one full run and three dense-grid runs).
- `scripts/gui285.py` with `gui285_steps*.json` drives the 3.0 desktop app headless (Xvfb + the built-in `--test` server).

## Per item

| item | upstream | generated model, metric | 3.0 (master 0f82746e90) | 2.9.7 | verdict |
|---|---|---|---|---|---|
| #278 | `prusa3d/PrusaSlicer#13356` | the issue's polygon and box; Catch2: 20 000 random star polygons; Python port: 200 000 | **reproduces**: the issue's polygon gives a 1-point result; 132 / 20 000 random cases give 1 or 2 points (port: 1 222 + 8 / 200 000). Clipping never changes what lies inside the box (0 / 200 000 by non-zero sampling) | identical code | real, but no visible effect. Every caller passes the result to Clipper, which drops closed paths with fewer than 3 points |
| #279 | `prusa3d/PrusaSlicer#12474` | posts under a slotted plate 32/64/96 (+0.1°), log pile 32/64/96; Catch2 `diff_ex` of a dense touching grid | every case finishes: posts_96 23.1 s / 1.8 GB, rotated 37.8 s, log pile 96 40.2 s. Kernel: 0.015 / 0.27–0.31 / 2.6–2.9 s for 32/64/96 (901 / 3 845 / 8 837 expolygons); time ratio 96 : 64 = 8.1–9.6 for 2.25× the output | posts_96 17.5 s, log pile 96 30.8 s; identical bundled Clipper | **no hang reproduces** (the reporter's file finishes on both versions too). The kernel scales super-linearly: each split in `Clipper::FixupFirstLefts1/2/3` walks every OutRec with `Poly2ContainsPoly1`. Upstream `prusa3d/PrusaSlicer#15900` (open) addresses that |
| #280 | `prusa3d/PrusaSlicer#11607` | honeycomb panel, 10 variants (shifts, rotations, two-halves, Classic); 3 × 2 panel with walls 3.00–3.70 mm at 2 positions | no isolated solid-infill layers in any variant. Only the 3.70 mm wall shows 7 mm of solid infill on 3 straight layers | the same (3 mm on the same layers at 3.70 mm) | **not reproduced with generated panels. The reporter's file reproduces on 3.0 and on 2.9.7.** The cause is in Arachne perimeter generation and vertical-shell discovery, in files owned by another thread. See the triage notes |
| #281 | `prusa3d/PrusaSlicer#5840` | disc with 24 coarse 8-facet pins in 128-facet holes, 1 and 2 extruders | both slice: 30 layers, perimeters 56.98 / 56.95 m. The gaps are the model's facet gaps | identical lengths (56.98 m) | **model issue, by design**. The reporter's file slices identically on both versions |
| #282 | `prusa3d/PrusaSlicer#11199` | stepped block with T-junctions on the top face, with and without zero-area closing triangles | both variants: 60 layers to z 12.0, identical extrusion | the same | **not reproduced**: T-junctions in a closed mesh slice correctly |
| #283 | `prusa3d/PrusaSlicer#6159` | skyline of 182 touching closed boxes / boxes 1 µm apart / touching boxes with 40 facets removed | all three: 51 layers to z 10.2, perimeters 22.19–22.22 m | 22.19–22.56 m | **not reproduced**: open edges in this amount are repaired or tolerated |
| #284 | `prusa3d/PrusaSlicer#16299` | 5 × 5 bin, 209.5 mm, 20 mm tall, 12/24/48 slots per cell | peak RSS 2.97 / 4.63 / 7.20 GB, 19 / 36 / 68 s | 1.64 / 2.93 / 5.61 GB | **the reporter's file reproduces on both versions**: `std::bad_alloc` during G-code export, after normal memory use during slicing. The cause is in seam placement, in files owned by another thread |
| #285 | `prusa3d/PrusaSlicer#15857` | 240 × 110 × 30 tray, rotated 45° about X in the volume matrix (3MF) | 495 layers, max z 99.0 (expected 98.99) | the same | **CLI does not reproduce.** The headless GUI driver works, but the first-run wizard ("Choose your printer") blocked the canvas within the time box: **needs GUI repro** |

## #279 kernel detail

`results/unit_tests.txt`, test "Difference of a dense touching grid scales with the number of cells": the output grows by
2.25× from 64 × 64 to 96 × 96 cells. A near-linear kernel would take about 2.5× as long; master takes 8–9.6× as long on
every run. 2.9.7 bundles the same Clipper, so it scales the same way. The CLI cases with up to 9 120 posts still slice in
under 40 s, so the scaling alone does not explain a hang.

## Other observations

- 3.0 CLI runs peak at about 1.0 GB RSS even for trivial models; 2.9.7 peaks at about 0.3 GB. Small cases take 1.3–3× longer on 3.0.
- 3.0 accepts objects that 2.9.7 rejects as "outside of the print volume" on the same MK3S bed (209.5 mm bins, the
  rotated tray).
- On a headless Linux machine, every 3.0 CLI run logs D-Bus errors and fails to open the printer bed STL from the presets
  folder. Slicing is not affected.
