# #79 - Toolhead crash on an XL with multiple tools

Investigated in epic #2 (E02). Not closed: the PR fixes the most plausible cause (#472), a print on the hardware is needed to confirm it.

## Environment
- before: `master` at 415eddc52e (3.0.0-alpha15), Linux x86_64, Release build
- after: branch `epic/2-toolchange-motion-safety` at 0e4eab25df (PR for epic #2)
- Input: the project attached to the upstream report, sliced with `prusa-slicer --export-gcode` (the launcher binary of each build). The project and the full G-code are not copied here.
- The standalone G-code viewer is not available in 3.0.0-alpha15 (the application says so on start), the plots are drawn from the G-code text by a script.

## What was checked
- The G-code state checker of the `[ToolChangeMotion]` tests applied to the G-code of the project: no extrusion at an unknown Z, no XY move at a retraction feed rate (no wipe tower in this project, `travel_speed_z` 12).
- The travels after the tool changes: on master the new tool travels from the position of the previous tool to its first extrusion at the layer height, over the print, e.g. after `T2` at Z 0.4 from X99.977 Y185.405 to X315.039 Y273.626 (232 mm). This is #472.

## Result
- before: `T2` ... `G1 X315.039 Y273.626 F24000` at Z 0.4 (see `before/after-tool-change.gcode.txt`).
- after: `G1 Z1.9 F720`, the travel at Z 1.9, then `G1 Z.4 F720` (see `after/after-tool-change.gcode.txt`).

![Z along the travel after the tool change](z-after-tool-change.png)
