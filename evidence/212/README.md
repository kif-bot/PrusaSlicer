# #212 Small perimeter speed vs. a slower external perimeter

Base `330ddd5f00`, round 1 head `dda91fa9e8`, round 2 head `7a20ee3f54` (rebased onto master `ebdad07e7b`, which contains #207). The fix uses the lower of the small perimeter speed and the role speed for the perimeter paths of a small loop (length up to 2 x pi x 6.5 mm). Round 2 resolves a speed of 0 (automatic) to the volumetric speed limit of the path before taking the minimum.

No preset or project of the corpus has a small perimeter, perimeter or external perimeter speed of 0, so the round 2 change does not affect the round 1 corpus files below. `zero-speed-scan.txt` lists the perimeter-related speeds of all 104 corpus files; none is 0.

## Test
- `before-unit-test.txt`: "The small perimeter speed does not speed up a slower perimeter" on the base. The external perimeter of a 5 mm cube is printed at F2700 (the small perimeter speed of 45 mm/s) instead of F1200 (20 mm/s).
- `before-unit-test-r2.txt`: the round 2 test case on the base: 5 of 10 assertions fail, including both automatic speed sections.
- `after-ctest.txt`: round 1 head, full ctest 22/22 suites. The run was split: 20 suites, then the last two after an out-of-memory stop of the first run.
- `mr-ctest.txt`, `mr-unit-tests.txt`: round 2 head on master `ebdad07e7b` (the merge result): the #212 and #207 test cases, and the full ctest.

## Corpus
- `cor212.sh`: 4 models (20 mm cube, 6 mm cylinder, wedge, tube). The model sets are:
  - "Prusa MK4 0.4" with Prusament PLA;
  - the same with the issue's speeds (`--external-perimeter-speed 20 --small-perimeter-speed 45`, `mk4issue`);
  - "Prusa CORE One L 0.4 HF" with Prusament PETG.

  The run also includes the issue's project (`i212`).
- `cor212b.sh`: the MK4 sets again with `--no-cooling` and without arcs.
- `cor212c.sh`: the issue's project without arcs, with and without cooling.

`corpus-compare.txt` (`cmpcorpus.py`): every file of `cor212.sh` except the issue's project differs only in 3 lines (the timestamp and two random ids). The reasons:
- The `0.20mm SPEED` presets of `cor212.sh` never make a perimeter role slower than the small perimeter speed: on MK4 both are 170 mm/s; on CORE One L the external perimeter is 200 mm/s and the small perimeter 170 mm/s, so the small perimeter speed stays the lower one, as before.
- With the issue's speeds, the cooling slowdown (`slowdown_below_layer_time`) already slows the small layers of the cylinder to 20 mm/s on both sides. The cube, the wedge and the tube have no loop short enough to be a small perimeter.

`corpus-paired.txt` (`pairf.py`, move by move, arc-free files only):
- `mk4issue-nocool-cyl6`: 792 moves change, all external perimeters of the small cylinder, from F2700 to F1200 (45 -> 20 mm/s). The other 1493 moves are unchanged.
- `mk4issue-nocool` cube, wedge and tube, and every `mk4-nocool` file: unchanged.
- `i212-noarc-nocool`: 3500 moves change, all external perimeters, all slower, all at or below F1200 after the fix. 1930 of them change exactly 45 -> 20 mm/s. The others are graded by the dynamic overhang speed, which starts from 45 mm/s before and from 20 mm/s after. Every other move is unchanged.
- `i212-noarc` (with cooling): the same 3500 external perimeter moves, in 54 layers (6..75). Moves of other roles also change, in 51 layers. The union over all other roles is 51 layers, and none of them is outside those 54 layers (`corpus-paired.txt`, line "layers with changed moves of roles other than External perimeter: 51, of them outside the External perimeter layers: 0"). Slower external perimeters make those layers longer, so the cooling slowdown of the layer is smaller. No role exceeds its configured speed: the solid infill maximum is F7200 = 120 mm/s, the configured solid infill speed.
- The "unchanged, over the cap" class (i212: filament cap 8 mm3/s, extrusion multiplier 1.04) is the separate #207 issue, the same before and after.
- 52 external perimeter moves of the project stay above F1200 (up to F1609). They are the same on both sides: the dynamic overhang speeds `overhang_speed_1`/`_2` = 25/30 mm/s exceed the external perimeter speed by configuration.

## Bundled presets with a small perimeter speed above a role speed (round 2)
`cor212d.sh`: "Prusa CORE One L & L+ 0.4 HF", Prusament PETG, arcs off, with and without cooling, on the 4 models:
- `0.20mm BALANCED @COREONEL 0.4HF`: perimeter 150 mm/s, small perimeter 170 mm/s.
- `0.28mm DRAFT @COREONEL 0.4HF`: external perimeter 180 mm/s, small perimeter 200 mm/s.

`corpus-paired-c1l.txt` (round 2 head against the base):
- `c1lbal-nocool-cyl6`: 787 internal perimeter moves of the small cylinder, F10200 -> F9000 (170 -> 150 mm/s, ratio 0.882), in layers 2..25. Every other move is unchanged. This is the owner-accepted consequence of decision A.
- `c1ldraft-*`: unchanged. The filament's 24 mm3/s cap already holds those external perimeters at F10498 (175 mm/s), below both speeds.
- With cooling, every file is unchanged: the minimum layer time already slows the small layers of the cylinder below both speeds.
- The one "unchanged, over the cap" move in `c1ldraft-nocool-tube` is identical before and after.
