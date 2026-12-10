# #695 part C: a 2.x single extruder multi-material printer is loaded with the MMU of its model

Before: `f064a3dab8` (master, with part A). After: `e8deebdc01` (the part C branch, based on that master).
Both are Release builds of the CLI. The same commands ran on each: `sh inputs/run.sh <slic3r-app-launcher> <out>`, run from a directory that holds the inputs.
Removed from the outputs: the D-Bus and bed model warnings of a headless run, the info lines of `--loglevel 3`, and the list of 2.x keys not imported (the same before and after).
The G-code is not kept; `after/*.summary.txt` has its line count, the tool changes per tool, the color changes and the configuration lines of the G-code.

Cases:
1. `Bridges_fail.3mf`, the project attached to `prusa3d/PrusaSlicer#14504` (not copied here): user preset "MMU" (MK3S, single extruder multi material, 0.6 nozzle) with 18 filaments. The MMU3 has 5 slots, so it does not fit. It is refused before and after with the part A message, unchanged.
2. `ini-14584`: the `config.ini` attached to `prusa3d/PrusaSlicer#14584` (2.9.2, "Original Prusa i3 MK3S & MK3S+ 0.6 nozzle" with single extruder multi material and 2 filaments, not copied here) and `inputs/cube.stl`. Before: refused (2 filaments, 1 slot). After: loaded as "Prusa MK3S & MK3S+ MMU3 0.6", the CLI says so and names the MMU2S printer to switch to; sliced with 5 slots.
3. `ini-14584-infill-2`: case 2 with `inputs/infill-2.ini` (infill with extruder 2, wipe tower). After: 60 tool changes (T0 31 lines, T1 30 lines), filament used 9.67 g and 7.37 g.
4. `dragon-14339`: the 3MF in `Undead-Dragon_200x188.zip` attached to `prusa3d/PrusaSlicer#14339` (2.9.1, "Single Extruder Multi-Material MK3S & MK3S+" with 2 extruders, 0.4, color changes with M600; not copied here). Before: refused. After: loaded as the MMU3 and sliced (2,734,121 G-code lines, 3 M600, no tool changes, as in the project).
   The CLI does not print the mapping for a 3MF project: the CLI sets no dialog provider for project loading, so no load notice of a 3MF project reaches its output (this is so for all such notices, not only this one). In the GUI the mapping is an info dialog; the test "Legacy 3MF of a single extruder multi-material printer says which multi-material unit it is loaded with" checks the text.

| Case | Before | After |
|---|---|---|
| Bridges_fail.3mf (18 filaments) | exit 1, part A message | exit 1, the same message |
| ini-14584 (2 filaments) | exit 1, refused | exit 0, MMU3 0.6, 0 tool changes |
| ini-14584-infill-2 | exit 1, refused | exit 0, MMU3 0.6, 60 tool changes |
| dragon-14339 (2 extruders, M600) | exit 1, refused | exit 0, MMU3 0.4, 3 M600 |
