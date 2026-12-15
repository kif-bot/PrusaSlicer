# #175 reporter project, round 2: no shear (master's clipping) against head

The project stays private; only counts and lengths are given. Both builds come from the same tree (see `../README.md`),
sliced from the command line with the settings stored in the project, which already select Arachne:

- **A:** `--perimeter-generator arachne --arc-fitting disabled --no-binary-gcode -g -o <out> <project>`
- **B:** `--arc-fitting disabled --no-binary-gcode -g -o <out> <project>`

A and B give the same G-code apart from the volatile lines, so one table covers both. Fold-backs come from `foldback.py` in
`../scripts/`. Extrusion and travel per layer come from `../scripts/segdiff.py` (extruding moves only, mm of filament).

- **A, no shear:** 11 fold-backs on 11 layers, longest 9.01 mm; 0 runs with only short spurs adding up to more than 1 mm (up to 0.00 mm)
- **A, head:** 0 fold-backs on 0 layers, longest 0.00 mm; 0 runs with only short spurs adding up to more than 1 mm (up to 0.00 mm)
- **B, no shear:** 11 fold-backs on 11 layers, longest 9.01 mm; 0 runs with only short spurs adding up to more than 1 mm (up to 0.00 mm)
- **B, head:** 0 fold-backs on 0 layers, longest 0.00 mm; 0 runs with only short spurs adding up to more than 1 mm (up to 0.00 mm)
- **Filament used:** 928.08 mm with no shear, 924.48 mm on head.
- **Layers:** 167 on both sides. Layers with any change outside the volatile lines and the `M73` progress lines: 24.

| layer z (mm) | what changes | fold-back, no shear (mm) | fold-back, head (mm) | extruded, no shear | extruded, head | travel head − no shear (mm) |
|---|---|---|---|---|---|---|
| 3.0 | the fold-back is gone | 8.59 | 0.00 | 6.73315 | 6.41353 | -3.73 |
| 6.0 | open lines in the other direction, same segments | 0.00 | 0.00 | 6.24981 | 6.24981 | +12.28 |
| 6.6 | open lines in the other direction, same segments | 0.00 | 0.00 | 6.20554 | 6.20554 | +12.28 |
| 7.0 | open lines in the other direction, same segments | 0.00 | 0.00 | 6.16793 | 6.16794 | +12.28 |
| 10.2 | the fold-back is gone | 8.62 | 0.00 | 6.31783 | 5.99371 | -3.70 |
| 10.6 | the fold-back is gone | 8.62 | 0.00 | 6.30318 | 5.97745 | -3.70 |
| 11.0 | the fold-back is gone | 8.63 | 0.00 | 6.27641 | 5.95098 | -3.69 |
| 11.4 | the fold-back is gone | 8.63 | 0.00 | 6.23805 | 5.91294 | -3.69 |
| 12.0 | the fold-back is gone | 8.64 | 0.00 | 6.18745 | 5.86147 | -3.68 |
| 12.4 | the fold-back is gone | 8.64 | 0.00 | 6.15988 | 5.83360 | -3.68 |
| 13.0 | the fold-back is gone | 8.65 | 0.00 | 6.11588 | 5.78992 | -3.67 |
| 20.2 | open lines in the other direction, same segments | 0.00 | 0.00 | 5.19087 | 5.19087 | +12.31 |
| 21.6 | open lines in the other direction, same segments | 0.00 | 0.00 | 5.03829 | 5.03830 | +12.32 |
| 22.6 | the fold-back is gone | 8.84 | 0.00 | 5.25908 | 4.92526 | -3.47 |
| 25.8 | the fold-back is gone | 8.98 | 0.00 | 4.89695 | 4.56287 | -3.34 |
| 26.0 | one fan command (`M106`) moves here from z 26.2 | 0.00 | 0.00 | 4.53339 | 4.53339 | +0.00 |
| 26.2 | the fold-back is gone | 9.01 | 0.00 | 4.84670 | 4.50614 | -3.31 |
| 27.0 | open lines in the other direction, same segments | 0.00 | 0.00 | 4.41143 | 4.41141 | +12.34 |
| 27.4 | open lines in the other direction, same segments | 0.00 | 0.00 | 4.34809 | 4.34809 | +12.34 |
| 30.6 | open lines in the other direction, same segments | 0.00 | 0.00 | 3.87393 | 3.87393 | +12.36 |
| 31.0 | open lines in the other direction, same segments | 0.00 | 0.00 | 3.81909 | 3.81909 | +12.40 |
| 31.2 | open lines in the other direction, same segments | 0.00 | 0.00 | 3.78481 | 3.78481 | +12.40 |
| 31.6 | open lines in the other direction, same segments | 0.00 | 0.00 | 3.71845 | 3.71845 | +12.39 |
| 33.4 | last layer: the filament statistics after it | 0.00 | 0.00 | 3.40541 | 3.40541 | +0.00 |

**The r1 count.** The r1 evidence (master `40fb171eca`, option set A) and this run (master `d6006372b0` with the
shear off, options A and B) both give 11 fold-backs on base. The r1 reviewer counted 9 with the settings stored in
the project, missing z 11.0 and 12.0. Their base was the r1 head with its repair switched off at run time; here it is
a build that clips exactly as master does. Here, z 11.0 and 12.0 fold back by 8.63 and 8.64 mm with option set B
too.
