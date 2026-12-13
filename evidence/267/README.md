# #267 + #900: the ramping layer change into the next object, inside its label block

Fix: branch `epic/267-ramp-into-object-block`, head `3277e29f75` (three commits on master `bed1d7bd2c`; the PR merges
as a whole, the second commit is required by the first and the third completes the fix):

- `ee290e4cf7` GCode: Emit the last move of a ramping layer change in the label block of the next object
- `3993b21f21` GCode: Keep the pending layer change move before a travel to another first point
- `3277e29f75` GCode: Take the exact first point after a pending ramping layer change (review round 1)

Triage and the E30 scripts reused here: `evidence/30` (published at `463aca0d55`).

## Review round 1 (head `3277e29f75`)

The review found that with `avoid_crossing_perimeters` the last ramp move still went out before the label change
(B-1). The origin is the object shift already during the layer change, and `last_position` reached the first point
through truncating conversions, one scaled unit off. `travel_to_first_position()` then took the planner branch and
the pending move before `insert_gcode()`. The same one-unit case is what `3993b21f21` had made visible in other
layers (skirt, wipe tower, `extruder_idler`): there the move was kept but still before the label change. The
classifier at `3993b21f21` shows it: 7 moved travels of `extruder_idler-ramp-firmware` outside the next object's
block (`results/classify-corpus.md`, 1028/1035).

`3277e29f75` records the first point the pending move ends at and, when the layer travels to that same point, sets
`last_position` to it exactly (no tolerance). A custom G-code that reports a new position drops the pending move.

### Tests (`results/r1/tests`)

| | `3993b21f21` | master `bed1d7bd2c` | head `3277e29f75` |
|---|---|---|---|
| `[RampingLift]` | 1 of 2 test cases fails: "with avoid crossing perimeters" 66 moves into an object outside its block, 897 extrusions from a wrong position; "... and a skirt" 64 and 873 | 2 of 2 fail | pass (95 assertions, 2 test cases) |
| `[CancelObject]` | | | pass (496 assertions, 7 test cases) |
| `[ToolChangeMotion]` (E02) | | | pass (1701 assertions, 15 test cases) |
| full ctest (Xvfb, software GL) | | | 22/22 passed |

The cancel simulation now compares Z as well as XY for the ramping sections. For the section without ramping lift
it compares XY only: in the test configuration the travel has no lift, so the plain layer change (`G1 Z`) stays in
the block of the last object of the previous layer and a cancel of that object leaves the next object at the old Z
(5642 extrusions). That is not a ramping layer change and the PR does not touch it (no pending move without a ramp;
the no-ramp corpus is byte-identical). With the CORE One profile, which lifts on travels, the E30 no-ramp slices
show no wrong Z. A follow-up issue is suggested in the PR.

### Corpus at head `3277e29f75` (`results/r1`)

New cases with `avoid_crossing_perimeters`: `A`, `extruder_idler`, `cube_with_hole` x3 with ramping lift on/off
(firmware labels), a 3-layer skirt with ramping lift, the MMU3 wipe tower project; in the E30 matrix simultaneous
(firmware and OctoPrint labels) and sequential, ramping lift on/off.

`classify.py` now also checks the label blocks: every moved travel followed by an extrusion of an object must be
inside that object's block (after the label change). A moved Z-only move is accepted as well: with avoid crossing
perimeters master wrote the last ramp move and the descent to the layer before the label change, the head writes
both after it.

| set | cases | identical | differing, all explained | unexplained layers | moved travels into an object inside its block |
|---|---|---|---|---|---|
| models, sequential, skirt, wipe tower (`classify-corpus.md`) | 37 | 13 (all without ramping lift) | 24 | 0 | 1712/1712 (128 more precede the skirt or the wipe tower, outside every block) |
| E30 matrix (`classify-e30.md`) | 32 | 12 (all without ramping lift) | 20 | 0 | 960/960 |
| spiral vase (`classify-vase.md`) | 4 | 2 | 2 | 0 | 4/4 |

Cancel simulation of the E30 avoid crossing perimeters slices (`results/r1/e30/{master,head}/summary.md`):

| slice | layer-change travel into the next object, master → head | worst whole-object cancel, master → head |
|---|---|---|
| simavoid_firmware_noramp | {'next': 24} → {'next': 24} | 0/25 bad, xy 0.0 mm, e 0.0 → 0/25 bad, xy 0.0 mm, e 0.0 |
| simavoid_firmware_ramp | {'prev': 24} → {'next': 24} | 24/24 bad, xy 39.985 mm, e 0.0; low travels 1 → 0/25 bad, xy 0.0 mm, e 0.0 |
| simavoid_octoprint_noramp | {'next': 24} → {'next': 24} | 0/25 bad, xy 0.0 mm, e 0.0 → 0/25 bad, xy 0.0 mm, e 0.0 |
| simavoid_octoprint_ramp | {'prev': 24} → {'next': 24} | 24/24 bad, xy 39.985 mm, e 0.0; low travels 1 → 0/25 bad, xy 0.0 mm, e 0.0 |

The other E30 rows are as at `3993b21f21` (all ramping slices 24/24 bad → 0/25). #900: `results/r1/park_check.txt`,
24 → 0 extrusions from the park position.

The 128 moved travels whose next extrusion is outside every block fall into two cases (wording corrected after review round 2, R2-2):
- **Skirt first:** the label stop is written before the travel to the first point. The moved travel follows it, so it is outside every block, not in the previous object's block, and no cancel can skip it.
- **Wipe tower first** (a tool change or the finishing pass): the pending move is taken before the tower. With a single extruder it stays in the label block of the last object of the previous layer, as the whole ramp did on master. With multiple extruders, `change_layer()` already writes the label change before the ramp. If that previous object is cancelled, the move is skipped and the tower's own first travel starts from where the nozzle stopped. That is the same hazard as on master (see #908), not made worse by this PR.

## Round 0 (heads `ee290e4cf7`, `3993b21f21`)

The rest of this README describes the first round. The tables in `results/*.md` were regenerated with the current
`classify.py` (same data).

## Commits of the runs

| run | binary / sources | where |
|---|---|---|
| reproducers, base | `GCode.cpp`/`GCode.hpp` of master `bed1d7bd2c` with the test file of the PR | `results/tests/base-bed1d7bd2c` |
| reproducers + full ctest, head | `3993b21f21` | `results/tests/head-3993b21f21` |
| corpus, first head | CLI of master `bed1d7bd2c` vs CLI of `ee290e4cf7` | `results/classify-*-ee290e4cf7.md` |
| corpus, head | CLI of master `bed1d7bd2c` vs CLI of `3993b21f21` | `results/classify-corpus.md`, `results/classify-e30.md`, `results/classify-vase.md`, `results/e30/`, `results/park_check.txt` |

All runs: Release build (CLI of `slic3r-app-launcher`) on one Linux x86_64 server. The base and the head were
built in the same build tree, only `GCode.cpp`/`GCode.hpp` swapped (and touched). Exit codes of every slice:
`results/runs/` (all 0).

## Reproducers (`tests/fff_print/test_cancel_object.cpp`, tag `[RampingLift]`)

1. "The ramping layer change into an object belongs to the label block of the object". Three cubes, firmware
   labels, `travel_max_lift` 1.5, `travel_slope` 3. Sections: ramping lift, ramping lift with wipe, no ramping lift.
   Checks:
   - every last XY move into an object is in the label block of that object;
   - a simulated cancel of each object leaves no extrusion that starts from a wrong position. The simulation
     follows the Prusa firmware: moves in the block of a cancelled object are skipped, and only the axes a line
     names are moved.
2. "A layer starts at its first point after a layer G-code which moves the nozzle" (#900). Two cubes, ramping lift,
   `layer_gcode` = `G1 X5 Y5 F6000 ; park`. The first extrusion of every layer must start where it starts with a
   layer G-code that does not move, and never at the park position.

| | base `bed1d7bd2c` | head `3993b21f21` |
|---|---|---|
| `[RampingLift]` | **2/2 test cases fail**, 71 of 85 assertions fail: 66 moves into an object outside its block, 66 extrusions from a wrong position after cancelling object 0 (each ramp section), 66 layers starting at the park position. The section without ramping lift passes. | all pass (85 assertions, 2 test cases) |
| `[CancelObject]` | - | all pass (486 assertions, 7 test cases) |
| `[ToolChangeMotion]` (E02) | all pass (1701 assertions, 15 test cases) | all pass (1701 assertions, 15 test cases) |
| full ctest (Xvfb, software GL) | - | 22/22 passed |

## Corpus, master vs head

Scripts:

- `scripts/corpus.sh`: CORE One profile, `--merge`.
  - Seven models of `tests/data` with `--duplicate 3`, each in three variants: ramping lift + firmware labels,
    no ramping lift + OctoPrint labels, ramping lift + no labels.
  - `pyramid`, `20mm_cube`.
  - A sequential print and a 3-layer skirt (boxes from `scripts/gen_models.py`).
  - The MK4 + MMU3 wipe tower project `src/slic3r-shared/test/data/wipe_tower.3mf`, with and without ramping lift.
  - The E30 matrix: `scripts/run_matrix.sh`, 26 slices: labels firmware/OctoPrint, simultaneous/sequential, ramping
    lift on/off, wipe on/off, brim, the unchanged CORE One and MK4 profiles, a moving `layer_gcode`.

  Note: the `*-vase-*` cases of `corpus.sh` are not spiral vase prints. The print preset overrides a `--load` of
  `spiral_vase = 1` (their G-code has `spiral_vase = 0`), so they count as two more plain models.
- `scripts/vase.sh`: the spiral vase cases. It saves the CORE One presets as a 3.0 configuration (`--save`), sets
  `spiral_vase` in it and slices with `--load` (`spiral_vase = 1` in all 8 outputs).
- `scripts/classify.py`: compares master and head layer by layer and explains every differing layer.
  - It ignores the per-run noise: time stamp, embedded configuration time, UUIDs.
  - Each differing layer gets one of these kinds:
    - "moved travel": a travel that comes later in the same layer, with every other line in the same order;
    - "feedrate": the same moves with other `F` words;
    - "M73": progress lines and the estimated times in the footer.
  - The lines a moved travel now follows are counted by kind. Any motion line among them is listed.

### Totals at head `3993b21f21`

| set | cases | byte-identical (after the noise) | differing, all explained | unexplained layers |
|---|---|---|---|---|
| models, sequential, skirt, wipe tower (`classify-corpus.md`) | 29 | 10 (every case without ramping lift) | 19 | 0 |
| E30 matrix (`classify-e30.md`) | 26 | 9 (every case without ramping lift) | 17 | 0 |
| spiral vase (`classify-vase.md`) | 4 | 2 (without ramping lift) | 2 | 0 |

Every difference is the last move of the ramping layer change. It now comes after the layer G-code (`;AFTER_LAYER_CHANGE`,
`M74`, a `M104` of the MMU profile) and after the label change (`M486`, `; printing object`). That is one move per
layer change with ramping lift: for example 59/60 layers of `A`, 187/188 layers of the wipe tower project, and
24/25 layers of the E30 simultaneous cases. Other kinds:

- spiral vase with ramping lift: only the 2 bottom layers before the spiral differ. The spiral layers are identical.
- `simlayergcode_firmware_ramp` (#900): the moved travel now crosses the parking move of the layer G-code
  (`G1 X10 Y200`, 24 layers). It carries `F21000` there, because the parking move left the feed rate at 6000. The
  estimated times in the footer change accordingly ("feedrate" and "M73").
- No case without ramping lift changes, with any label style, wipe tower, sequential print, skirt or brim.

### What the corpus found at the first head `ee290e4cf7`

`results/classify-corpus-ee290e4cf7.md`: 115 unexplained layers in 6 cases (`extruder_idler`, `pyramid`,
sequential, skirt, wipe tower). There the last ramp move was missing. Instrumenting the CLI on `skirt3` showed the
cause: the end of the ramp, converted back to scaled coordinates, and the first point of the layer differed by
1 unit (an object origin of `132.999999, 101.999999` mm). In that case `travel_to_first_position` took the pending
move and then assigned the travel G-code over it. The first extrusion of such a layer started from the
second-to-last ramp point, 7.6 mm off. `3993b21f21` appends instead. The corpus above (0 unexplained layers) is at
that head.

A unit test for this case was tried and dropped. Three-cube models at 24 sub-micron positions never produced the
1-unit mismatch in the test configuration, so the test passed on `ee290e4cf7` as well. The corpus is the evidence
for this case.

### #267 and #900 in the CLI output (E30 matrix, `results/e30/{master,head}/summary.md`)

`scripts/analyze_labels.py` and `scripts/summarize.py` from E30 simulate the firmware cancel. "Bad" means the
resume after a cancelled object starts with an extruding move from the wrong place.

| slice | layer-change travel into the next object: in the block of | worst whole-object cancel: master | head |
|---|---|---|---|
| sim_firmware_ramp_wipe | previous → **next** object (24/24) | 24/24 bad, 40.1 mm | 0/25 bad |
| sim_firmware_ramp_nowipe | previous → **next** (24/24) | 24/24 bad, 40.0 mm | 0/25 bad |
| sim_octoprint_ramp_wipe / _nowipe | previous → **next** (24/24) | 24/24 bad, 40.1 / 40.0 mm | 0/25 bad |
| sim_coreone_profile / sim_mk4_profile (unchanged profiles) | previous → **next** (24/24) | 24/24 bad, 40.2 / 39.8 mm | 0/25 bad |
| simbrim_firmware / simbrim_octoprint | previous → **next** (24/24) | 24/24 bad, 40.2 mm | 0/25 bad |
| simlayergcode_firmware_ramp | previous → **next** (24/24) | 24/24 bad, 137.7 mm | 0/25 bad |
| all `noramp` slices | next (unchanged) | 0/25 bad | 0/25 bad |

The mid-object cancel shows `e 0.7` (nozzle primed by the de-retraction of a block whose retraction was skipped)
on master and head alike, with and without ramping lift. It is a known limitation from the triage (`evidence/30`
README) and not in the scope of this fix. Its XY error goes from 45.3 mm to 0.

#900 (`results/park_check.txt`, `scripts/park_check.py`): with ramping lift, extruding moves from the park
position go from 24 (longest 118.9 mm) on master to 0 on head. Without ramping lift there are 0 on both.

## Not checked

- No print on a printer. The firmware cancel is simulated from the public Prusa firmware source (see `evidence/30`).
- No unit test for the 1-unit rounding case (see above); the corpus covers it.
