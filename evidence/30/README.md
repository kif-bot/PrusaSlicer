# E30 triage: G-code between labelled and sequential objects

Triage of #266, #267, #268 and #269 (epic #30) on fork master `bed1d7bd2c`, with PrusaSlicer 2.9.6 (Flathub
build) as the 2.x reference. `version_2.9.6..version_2.9.7` changes only the filament statistics in the G-code
export (`be184c8860`, `used_filament_compensation`), nothing in travels, labels, brims or custom G-code.

## Triage table

| Issue | Reproduces on master | 2.9.6 | Numbers (master) | Root cause (3.0) | Fix size | Overlap | needs-human? |
|---|---|---|---|---|---|---|---|
| #267 ramping lift: layer-change travel in the previous object's label block | **yes**, with ramping lift (on by default in the CORE One and MK4 profiles); not with ramping lift off | yes, with ramping lift on **and** off | 24/24 layer changes: the whole travel to the next layer's first point is in the block of the last object of the layer. Cancelling that object: 24/24 resumes start with an extruding move from the wrong place, up to 40.2 mm (CORE One), 39.8 mm (MK4); 0/24 with ramping lift off | `GCodeGenerator::change_layer` emits the ramping layer change up to the first point of the next layer before `process_layer` emits the label change; `travel_to_first_position` then sees the head "already above the first point" and only inserts the label change | S–M: ~40–80 lines in `GCode.cpp` + tests | none with E07 or E21 #194 | no (design detail: optional Z clearance at the start of a block, see triage.md) |
| new (found here): layer G-code that moves the head + ramping lift | **yes** (no cancel needed) | no | 24/24 layers: after `G1 X10 Y200` in `layer_gcode` the first extrusion starts from the park position, a 118.9 mm extruding move; 0/24 with ramping lift off; 2.9.6 0/24 | fork commit `a68b8757ea` (E02, #472, merged in #477) added the "already above the first point" branch in `travel_to_first_position`, which drops the forced XY move to the first point that upstream 3.0 and 2.9 emit after the label change; `layer_gcode` runs between the ramp and that branch | shares the #267 fix | none | no |
| #268 sequential + labels: travel to the next object in the previous block, cancelled object crushed | **no** | no | 2/2 sequential transitions: retract and wipe in the previous block, label closed, the clearing lift and the travel to the next object outside every block, the descent in the next block. Cancelling any object (whole or mid-print): 0 resumes with an XY or Z error | fixed upstream in 2.7.3 (`fdbe119658`, 2024-02): `_do_export` closes the label before the travel (`label_stop_instance()`) | none | — | no |
| #266 `between_objects_gcode` after the travel to the next object | **yes** | yes (same order) | 2/2 transitions: `G1 Z5.2` lift, `G1 X125 Y105` travel to the next object, then the first-layer temperatures and `between_objects_gcode`, outside every block | `GCodeGenerator::_do_export`, sequential branch: `travel_to(... "move to origin position for next object")` is written before `between_objects_gcode` | S: ~10–20 lines + test (option A); M with a new option (B) | none | **yes**: changes the order of user custom G-code |
| #269 sequential + brim: all brims printed before the first object | **yes** | yes (same order) | first layer: the brims of all 3 objects (92 + 91 + 91 extrusion lines) are printed before object 0 starts, outside every label block | one brim for the whole print (`Print::m_brim` from `make_brim` in `Brim.cpp`), taken once by `get_extrusions(..., get_brim = !m_brim_done)` in `GCode/ExtrusionOrder.cpp`; `process_layer` closes the label before skirt and brim | M–L: Brim.cpp + Print + ExtrusionOrder/GCode + the sequential check/arrange must include the brim | **E07** (SequentialPrint check/arrange ignores the brim; open PR #892 there) and **E21 #194** (ExtrusionOrder, Print.cpp brim) | **yes**: possibly intentional (spacing, bed temperature); per-object brim needs more spacing |

## What firmware skips while an object is cancelled

Prusa Buddy firmware (public source, master `7d9a6f1e13`): `GcodeSuite::get_destination_from_command()` sets
`destination = current_position` while the current object is cancelled, and `G0_G1.cpp` / `G2_G3.cpp` return
without moving. So every G0/G1/G2/G3 between `M486 S<cancelled>` and the next `M486 S<other>`/`M486 S-1` is
dropped (X, Y, Z and E; only the feedrate is kept). Temperatures, fan, `G92` and other custom commands still run.
`scripts/analyze_labels.py` simulates exactly this. For OctoPrint labels it simulates two variants: the stop
comment ends skipping ("stoptags"), or skipping lasts until the next start comment ("nostop", the default of the
OctoPrint Cancelobject plugin described in the upstream issue of #268).

## Method

1. `python3 -B scripts/gen_models.py models` writes six 10 x 10 x 5 mm boxes: three close together for
   simultaneous printing, three far apart for sequential printing.
2. `scripts/run_matrix.sh <cli> models <out> [3.0|2.9]` slices with `--merge --dont-arrange --binary-gcode=0`:
   `gcode_label_objects` firmware/octoprint, `complete_objects` 0/1, ramping lift on (`travel_max_lift 1.5`,
   `travel_slope 3`)/off, wipe on/off, brim (`outer_only`, 5 mm) for both modes, the unchanged CORE One and MK4
   profiles, and a run with a moving `layer_gcode`. `between_objects_gcode` is set to a marker comment.
   3.0: Release build of master `bed1d7bd2c` (CLI of `slic3r-app-launcher`), profiles
   "Prusa CORE One & One+ 0.4 HF" / "0.20mm SPEED @COREONE 0.4HF" / "Prusament PLA @COREONE HF0.4@COREONE 0.4" and
   "Prusa MK4 0.4" / "0.20mm SPEED @MK4 0.4" / "Prusament PLA @MK4 0.4". 2.9.6: Flathub CLI with a datadir holding
   the bundled `PrusaResearch.ini`, profiles "Prusa CORE One HF0.4 nozzle" / "0.20mm SPEED @COREONE HF0.4" /
   "Prusament PLA @COREONE HF0.4" and "Original Prusa MK4 0.4 nozzle" / "0.20mm SPEED @MK4 0.4" /
   "Prusament PLA @PG". All 26 slices exit 0 on both versions (`results/*/runs.txt`).
3. `python3 -B scripts/summarize.py <out> <analysis-dir>` runs `analyze_labels.py` on every G-code and writes
   `results/<version>/summary.md`; per-slice transition excerpts are in `results/<version>/excerpts/`
   (`[prev]`, `[none]`, `[next]` = the block the line is in).
4. `python3 -B scripts/park_check.py` counts extrusions that start at the `layer_gcode` park position
   (`results/<version>/park_check.txt`).

Arc fitting stays at the profile default (G2/G3); the analyzer uses the arc end points, it does not measure
lengths along arcs.

## Key excerpts

#267, master, CORE One profile (ramping lift on), last object of layer 1 -> first object of layer 2
(`results/master/excerpts/sim_coreone_profile.excerpts.txt`):

```
  2942 [prev] G1 E-.7 F2700
  2943 [prev] G1 X87.028 Y93.909 Z.2 F21000
  2944 [prev] G1 X104.753 Y116.898 Z.707
  ...
  2949 [prev] G1 X114.368 Y129.368 Z.8         <- the first point of the next object, still in the old block
  2950 [prev] ;AFTER_LAYER_CHANGE
  2953 [none] M486 S-1
  2954 [next] M486 S2
  2955 [next] G1 Z.4 F720
  2956 [next] G1 E.7 F1500
  2962 [next] G1 X105.632 Y129.368 E.2957       <- after a cancel of the old object: extrudes from where it stopped
```

The same transition with ramping lift off on master has the XY travel in the next block
(`sim_firmware_noramp_*`); in 2.9.6 it is in the previous block with ramping lift on and off.

#266 and #268, master, sequential (`results/master/excerpts/seq_firmware_noramp_nowipe.excerpts.txt`):

```
  5043 [prev] G1 E-.7 F2700
  5044 [none] M486 S-1
  5047 [none] G1 Z5.2 F720
  5048 [none] G1 X125 Y105 F21000             <- "move to origin position for next object"
  5050 [none] M104 S230 ; set temperature
  5051 [none] ; E30_BETWEEN_OBJECTS_GCODE idx=1   <- between_objects_gcode after the travel (#266)
  5056 [none] G1 Z5.2 F720
  5057 [next] M486 S1
  5058 [next] G1 X129.093 Y109.093 F21000
  5059 [next] G1 Z.2 F720                      <- descent only inside the next object's block (#268 not reproducible)
```

#269, master, sequential with brim (`results/master/excerpts/seqbrim_firmware.labels.txt`): the first layer
starts with `;TYPE:Skirt/Brim` at line 2717; the brims of all three objects follow, then a travel (lines
3147-3151) to object 0, whose block starts with `M486 S0` at line 3152; objects 1 and 2 start at lines 5441 and 7734 without a brim.

New regression, master, ramping lift on, `layer_gcode = G1 X10 Y200 F6000`
(`results/master/excerpts/simlayergcode_firmware_ramp.excerpts.txt`):

```
  2943 [prev] G1 X114.368 Y129.368 Z.8
  2944 [prev] G1 X10 Y200 F6000 ; E30_LAYER_GCODE_PARK
  2945 [none] M486 S-1
  2946 [next] M486 S2
  2947 [next] G1 Z.4 F720
  2949 [next] G1 E.7 F1500
  2955 [next] G1 X105.632 Y129.368 E.2957      <- extrudes from X10 Y200
```

2.9.6 emits `G1 X114.368 Y129.368 F21000` after `M486 S1` in the same place.

## Other observations

- Wipe on/off changes nothing about the block assignment (the wipe always stays in the previous block).
- Cancelling an object in the middle of its layer leaves the nozzle primed while the object's own end-of-block
  retraction is skipped; the next object's de-retraction then primes 0.7 mm extra once (0.8 mm with the 2.9.6 MK4 profile). This is the
  same in 2.9.6 and 3.0 and in every label style; it depends on what the firmware does at the moment of the cancel
  (not checked), it is not part of E30.
- Same-layer transitions (non-sequential) already put the last XY segment of the travel into the next block on
  both versions; only the layer change differs.
- With ramping lift off, the layer-change lift stays in the previous block on master: after a cancel of the last
  object the next XY travel runs at the previous layer height (the top of the printed layers), without the lift.
  No extrusion error results (0/24), see triage.md for the optional Z clearance.
- OctoPrint "nostop" variant, sequential, object cancelled mid-print: the clearing lift (outside every block) is
  skipped, the next block's travel starts at the cancel height (3.0 mm) while 5.0 mm tall objects exist; no descent
  at the wrong place. This is the plugin's default setting, not a G-code defect.

## Not checked

- No print on a real printer; the firmware behaviour is taken from the public Buddy source, not measured.
- What Buddy does at the moment of a cancel (retract/lift) was not checked.
- The OctoPrint Cancelobject plugin was not run; its two modes are simulated on the motion lines only (the plugin
  skips whole lines).
- Multi-tool printers (XL, INDX): with several extruders `change_layer` emits the label change before the ramp,
  so #267 should not apply there; not sliced.
- Binary G-code (only `binary_gcode=0`), 2.9.7 itself (2.9.6 used, see above), MK3 firmware.
