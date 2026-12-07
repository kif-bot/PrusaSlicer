# #128: Under-extrusion after many small fills

## Result
Not reproducible as a slicer defect. The reporter's `holder.3mf` sliced on master with its own
configuration (MK3.5, 1 mm filament retraction, wipe with 70 % before wipe, no extra length): every
retraction, wipe moves included, is de-retracted by exactly the retracted length. Nothing is skipped
before the perimeters that follow the run of small holes.

## Reproduction
Master `fb466bc867`, CLI: `slic3r-app-launcher --export-gcode holder.3mf --output holder128.gcode`.
`ebalance.py` pairs each run of retractions (negative E, G1/G2/G3) with the next de-retraction:

`balance-master.txt`: 2777 pairs, 0 mismatches.
