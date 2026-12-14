# #943: print-volume check, 3.0 vs 2.9.7 on the MK3S bed

**Result: not a defect.** 3.0 and 2.9.7 accept and reject exactly the same objects on the MK3S bed
(250 × 210 mm, 210 mm high), and the accepted ones give identical G-code extents. The difference
reported in the E33 triage came from the triage harness: every 2.9.7 run there used the default
printer (`- default FFF -`, a 200 × 200 mm bed, 200 mm high), not the MK3S.

## Cause of the triage difference

The 2.9.7 runs used a throwaway data directory whose `PrusaSlicer.ini` listed `MK3S = 0.4` under
`[vendor:PrusaResearch]`. 2.9.7 reads installed printer models only as `model:MK3S = 0.4`
(`AppConfig.cpp`, `MODEL_PREFIX`), so no printer model was installed and the MK3S printer and
filament presets stayed invisible. `PresetCollection::select_preset_by_name(name, true)` then falls
back to the first visible or default preset without an error, so 2.9.7 sliced with
`printer_settings_id = - default FFF -`, `bed_shape = 0x0,200x0,200x200,0x200`,
`max_print_height = 200` and the default filament; only the print preset loaded. The 209.5 mm
bins, the 240 mm tray and the 171.6 mm-wide panel centred at (125, 105) do not fit a 200 × 200 mm
bed, so 2.9.7 rejected them correctly for the bed it was given.

`scripts/run297.fixed.sh` is the corrected harness: it writes `model:` entries and stops when the
saved 2.9.7 config does not name the MK3S printer.

## The check in code

Both versions test the mesh vertices of the model parts (not a convex hull, no extrusion width,
skirt or brim margin) against the bed rectangle widened by `BuildVolume::SceneEpsilon` (`EPSILON`),
and the top against `max_print_height`:

- 2.9.7: CLI `update_instances_outside_state()` → `ModelObject::update_instances_print_volume_state()`
  → `BuildVolume::object_state()`; a partly outside instance is not printable, `Print::apply()` gets
  no object and `Print::validate()` reports "All objects are outside of the print volume." (exit
  code 0).
- 3.0: the bed's colliding instances → "Some objects are partially outside of the bed and would not
  be printed" (exit code 1).
- `BuildVolume::object_state()` differs between the versions only in the multi-bed handling that
  3.0 moved out of it; the geometric test is the same.

## Job

One job, 8 CPUs, 20 GB memory limit; every slice bounded (300 s timeout, 24 GB address space),
elapsed time and peak RSS in `results/*/runs.jsonl`.

- Generated models (`scripts/gen943.py`, hashes in `results/models943.sha256`): boxes centred by
  `--center 125,105` 0.05 mm inside and outside the bed in X and Y, 0.1 mm below and above the
  210 mm height, and plain 3MF boxes placed by their build item 0.05 mm inside and outside the +X
  edge (`--dont-arrange`); plus the three triage models.
- 3.0 profiles `Prusa MK3S & MK3S+ 0.4`, `0.20mm QUALITY @MK3 0.4`, `Generic PLA@MK2.5_MK3 0.4`;
  2.9.7 profiles `Original Prusa i3 MK3S & MK3S+`, `0.20mm QUALITY @MK3`, `Generic PLA` with the
  fixed data directory (`results/297/cfg_check.txt`: the saved config names the MK3S printer and
  filament, bed 250 × 210, height 210). The panel uses a 0.8 mm nozzle and the honeycomb-panel
  settings of the triage on both versions.
- Arc fitting, skirt and brim off; extents of the extruding moves after the first layer change
  (the start G-code purge line left out), measured by `scripts/gext943.py`.
- The 3.0 binary is the Release launcher of the base build (master + the #278 fix) as left in the
  build cache by the #279 profiling job, i.e. with that job's Clipper timers compiled in
  (`results/binaries.sha256` equals the launcher hash of `evidence/279`). The timers do not change
  any output; the 3.0 extents of the triage models equal those of the triage's 3.0 runs.

## Results

| case | geometry | 3.0 | 2.9.7 (MK3S profile) | same |
|---|---|---|---|---|
| e943_x249.9 | inside | X 0.275–249.725, Y 80.225–129.775, z 5.00 | X 0.275–249.725, Y 80.225–129.775, z 5.00 | yes |
| e943_x250.1 | 0.05 mm out | rejected | rejected | yes |
| e943_y209.9 | inside | X 100.225–149.775, Y 0.275–209.725, z 5.00 | X 100.225–149.775, Y 0.275–209.725, z 5.00 | yes |
| e943_y210.1 | 0.05 mm out | rejected | rejected | yes |
| e943_z209.9 | inside | X 115.225–134.775, Y 95.225–114.775, z 209.80 | X 115.225–134.775, Y 95.225–114.775, z 209.80 | yes |
| e943_z210.1 | 0.1 mm too high | rejected | rejected | yes |
| e943_edge_in | inside | X 230.175–249.725, Y 95.225–114.775, z 5.00 | X 230.175–249.725, Y 95.225–114.775, z 5.00 | yes |
| e943_edge_out | 0.05 mm out | rejected | rejected | yes |
| i284_bin_6 | inside (0.25 mm in Y) | X 20.475–229.525, Y 0.475–209.525, z 20.00 | X 20.475–229.525, Y 0.475–209.525, z 20.00 | yes |
| i285_tray_rot45 | inside | X 5.095–244.905, Y 55.814–154.191, z 99.00 | X 5.095–244.905, Y 55.814–154.191, z 99.00 | yes |
| i280_hsw_rot30 | inside | X 39.735–210.265, Y 23.533–186.467, z 8.00 | X 39.735–210.265, Y 23.533–186.467, z 8.00 | yes |

| case | 3.0 s / peak RSS MB | 2.9.7 s / peak RSS MB |
|---|---:|---:|
| e943_x249.9 | 2.43 / 1039 | 1.69 / 343 |
| e943_x250.1 | 1.74 / 958 | 1.33 / 274 |
| e943_y209.9 | 1.78 / 1000 | 1.73 / 329 |
| e943_y210.1 | 1.26 / 957 | 1.22 / 274 |
| e943_z209.9 | 2.61 / 1040 | 1.93 / 346 |
| e943_z210.1 | 1.42 / 956 | 1.32 / 274 |
| e943_edge_in | 1.37 / 994 | 1.37 / 283 |
| e943_edge_out | 1.61 / 957 | 1.37 / 273 |
| i284_bin_6 | 23.32 / 2914 | 26.04 / 2006 |
| i285_tray_rot45 | 6.83 / 1100 | 1.67 / 456 |
| i280_hsw_rot30 | 4.92 / 1083 | 1.32 / 347 |

Rejected runs write no G-code; their message is in `results/*/extents.jsonl`. Both versions reject
an object 0.05 mm outside the bed in X or Y and 0.1 mm above the print height, and accept the same
object 0.05 mm inside. The three triage models fit the MK3S bed and slice on both versions with
identical extents (by geometry: bins X 20.25–229.75, Y 0.25–209.75; tray X 5–245, Y 55.5–154.5,
height 99; panel 171.6 × 164.0 mm, X 39.2–210.8).

The time and memory columns confirm, on the same printer profile, the triage observation that
3.0 CLI runs start at about 1 GB RSS where 2.9.7 needs about 0.3 GB.

## Reproduce

```
python3 -B scripts/gen943.py models943
bash scripts/job_943.sh     # needs the 3.0 build and the 2.9.7 build of the triage (scripts/job_297.sh)
```
