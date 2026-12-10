# #212 Small perimeter speed vs. a slower external perimeter

Base `330ddd5f00`, head `dda91fa9e8`. The fix uses the lower of the small perimeter speed and the role speed for the perimeter paths of a small loop (length up to 2 x pi x 6.5 mm).

## Test
- `before-unit-test.txt`: "The small perimeter speed does not speed up a slower perimeter" on the base. The external perimeter of a 5 mm cube is printed at F2700 (the small perimeter speed of 45 mm/s) instead of F1200 (20 mm/s).
- `after-ctest.txt`: the head passes the full ctest, 22/22 suites. The run was split: 20 suites, then the last two after an out-of-memory stop of the first run.

## Corpus
- `cor212.sh`: 4 models (20 mm cube, 6 mm cylinder, wedge, tube). The model sets are:
  - "Prusa MK4 0.4" with Prusament PLA;
  - the same with the issue's speeds (`--external-perimeter-speed 20 --small-perimeter-speed 45`, `mk4issue`);
  - "Prusa CORE One L 0.4 HF" with Prusament PETG.

  The run also includes the issue's project (`i212`).
- `cor212b.sh`: the MK4 sets again with `--no-cooling` and without arcs.
- `cor212c.sh`: the issue's project without arcs, with and without cooling.

`corpus-compare.txt` (`cmpcorpus.py`): every file of `cor212.sh` except the issue's project differs only in 3 lines (the timestamp and two random ids). The reasons:
- The profile speeds never make an external perimeter slower than the small perimeter speed: on MK4 both are 170 mm/s; on CORE One L the external perimeter is 200 mm/s and the small perimeter 170 mm/s, so the small perimeter speed stays the lower one, as before.
- With the issue's speeds, the cooling slowdown (`slowdown_below_layer_time`) already slows the small layers of the cylinder to 20 mm/s on both sides. The cube, the wedge and the tube have no loop short enough to be a small perimeter.

`corpus-paired.txt` (`pairf.py`, move by move, arc-free files only):
- `mk4issue-nocool-cyl6`: 792 moves change, all external perimeters of the small cylinder, from F2700 to F1200 (45 -> 20 mm/s). The other 1493 moves are unchanged.
- `mk4issue-nocool` cube, wedge and tube, and every `mk4-nocool` file: unchanged.
- `i212-noarc-nocool`: 3500 moves change, all external perimeters, all slower, all at or below F1200 after the fix. 1930 of them change exactly 45 -> 20 mm/s. The others are graded by the dynamic overhang speed, which starts from 45 mm/s before and from 20 mm/s after. Every other move is unchanged.
- `i212-noarc` (with cooling): the same 3500 external perimeter moves. In addition, 17609 moves of other roles become faster, all in the 51 layers whose external perimeters became slower. The longer external perimeters reduce the cooling slowdown of those layers. No role exceeds its configured speed: the solid infill maximum is F7200 = 120 mm/s, the configured solid infill speed.
- The "unchanged, over the cap" class (i212: filament cap 8 mm3/s, extrusion multiplier 1.04) is the separate #207 issue, the same before and after.
- 52 external perimeter moves of the project stay above F1200 (up to F1609). They are the same on both sides: the dynamic overhang speeds `overhang_speed_1`/`_2` = 25/30 mm/s exceed the external perimeter speed by configuration.
