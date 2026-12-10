# #695 part A: refusal of a 2.x configuration with more filaments than its 3.0 slots

Before: `7a5c142bc5` (master, the base of PR #735). After: `63ee1a5c4b` (PR #735 head, round 2).
Both are Release builds of the CLI. The same script ran on each. To rerun it, put `Bridges_fail.3mf` and `legacy_2_9_7_mk4s_full.ini` into `inputs/`, then from this directory run `sh inputs/run.sh <slic3r-app-launcher> <out>`. (The captures were made with the same commands from a staging copy of `inputs/`.)
The D-Bus warnings of a headless run are removed from the outputs.

Cases:
1. `Bridges_fail.3mf`, the project attached to `prusa3d/PrusaSlicer#14504` (not copied here). It is a 2.9.2 project with the user printer preset "MMU" (MK3S, single extruder multi material, 18 extruders and 18 filaments).
2. The test fixture `src/slic3r-shared/test/data/legacy_2_9_7_mk4s_full.ini` (one extruder) with `inputs/unnamed.ini`: no printer preset name and two filament selections. The advice is to select fewer filaments, not to reduce the extruders.
3. The same fixture with `inputs/named.ini`: printer preset "MMU" with two extruders and two filaments. The advice is to set Extruders.

All three are refused (exit 1) before and after; only the message changes: `before.txt`, `after.txt`.
