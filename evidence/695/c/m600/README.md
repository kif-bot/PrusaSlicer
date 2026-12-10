# #695 part C, round 2: M600 tool changes, purge volumes, 3MF notice in the CLI

Before: `e8deebdc01` (part C round 1). After: `b753396c11` (round 2). Both are Release builds of the CLI.
The commands are in `inputs/run.sh`. The inputs are those of `../README.md` (`config-14584.ini`, the 3MF of `Undead-Dragon_200x188.zip`, `cube.stl`, `infill-2.ini`, not copied again) and:
- `inputs/m600.ini`: a tool change G-code that changes the filament with M600 (`; change the filament by hand\nG1 E-2 F2400\nM600\nG1 E2 F2400`);
- `inputs/matrix.ini`: a custom purge volume matrix of 2 x 2 [from][to] (`0,70,80,0`).

The same lines are removed from the outputs as in `../README.md`. Each `*.summary.txt` has the tool changes, the color changes and the configuration lines of the G-code (round 1 did not list the matrix and the colors).

## The 2.x configurations of the corpus

`prusa3d/PrusaSlicer#14339` (3MF) and `prusa3d/PrusaSlicer#14584` (config.ini) have an empty tool change G-code. Their M600s come from `color_change_gcode`:

```
dragon-14339:  ; toolchange_gcode =
               ; color_change_gcode = M600\nG1 E0.3 F1500 ; prime after color change
ini-14584:     toolchange_gcode =
               color_change_gcode = M600\nG1 E0.4 F1500 ; prime after color change
```

So the M600 rule (a tool change G-code that issues M600) does not apply to them: they keep their MMU3 mapping. `ini-14584-m600` is the same configuration with the tool change G-code of `inputs/m600.ini`.

| Case | Before | After |
|---|---|---|
| ini-14584 | exit 0, MMU3 0.6 | exit 0, MMU3 0.6 (the default sentence without the comma splice) |
| ini-14584-m600 | exit 0, MMU3 0.6 | exit 1, part A's refusal with the M600 advice |
| ini-14584-matrix (custom 2 x 2, infill with filament 2, wipe tower) | not run (round 1 reads the 2 x 2 matrix as 5 x 5, out of bounds) | exit 0, 61 tool-select lines (T0, T1), `wiping_volumes_matrix` 5 x 5 with 70 and 80 kept |
| dragon-14339 (its matrix is 2 x 2) | exit 0, no notice in the CLI | exit 0, the CLI prints the notice; the matrix is 5 x 5, the extruder colors 5 |

The refusal of `ini-14584-m600` (after):

> Cannot use the PrusaSlicer 2.x configuration for the printer model "MK3S": The configuration of the printer preset "Original Prusa i3 MK3S & MK3S+ 0.6 nozzle" lists 2 filaments. PrusaSlicer 3.0 loads it as Prusa MK3S & MK3S+ 0.6, which has 1 filament slot, so it cannot be loaded. Its tool change G-code changes the filament by hand (M600). In PrusaSlicer 3.0, print with one filament and use color changes instead: set Extruders to 1 in PrusaSlicer 2.x and save a copy of the project or export the configuration again.
