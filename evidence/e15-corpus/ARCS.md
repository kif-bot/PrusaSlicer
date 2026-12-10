# Arc moves in the E15 corpus (audit of 2026-12-10)

The corpus G-code is sliced with arc fitting on: some extrusions are `G2`/`G3` arcs. The tools in
`tools/` (`judge.py`, `bridges.py`, `cmpbridges.py`, `bdir.py`, `blen.py`, `zdiff.py`,
`solidcross.py`, `sheet.py`, `layer.py`) read only `G0`/`G1`. They skipped the arcs, and they did not
move the position to the end of an arc, so the first `G1` after an arc was measured from where the
arc started.

How much is in arcs, on the master corpus (`tools/roles_arc.py`-style count, arc length):
- bridge infill: 0.38 % of the length (up to 7.6 % in one model);
- solid infill: 1.7 % (up to 27 % in one model);
- sparse infill: 4.4 % (gyroid is mostly arcs at its crests).

## Audit
`tools/lin.py` replaces every arc with `G1` chords at most 0.1 mm long, `E` split by length. The
lengths and the extrusion per role are the same as the arc lengths (checked per role on a model).
For every published sheet of the final results, the same tool was rerun on the same pair of
corpus runs, first on the original G-code (it reproduces the published file exactly), then on the
linearized copies. The arc-aware outputs are published next to the old ones as `*-arcs.txt`.

No verdict changes:
- `../132/changed-layers.txt`: the same 67 reported layers. Bridge directions are the same, except
  four small regions: `i142-Overhang_Flower` z 1.2 (the pads between the petals, head 154 -> 61
  degrees, they still turn), `i146-bugreport-stand-prusa` z 84.6 and 84.8 (head 101 -> 89 degrees)
  and `i160-ClamptopRamped` z 49.16 (head 59 -> 120 degrees). Spans come out up to 0.4 mm shorter,
  more in the thin arcs of `i142` (about 3 -> 0.9 mm instead of about 4 -> 1); every reported layer
  keeps a shorter or the same span as before, as stated, `i150` z 15.2 still the one longer (4.5 ->
  4.7).
- `../134/changed-layers.txt`: the same 13 layers, the same bridge directions and spans. The
  "infill below" direction and the `x` angle to it move for gyroid (`i134` z 5.2: 169 -> 90
  degrees, `i151-PVCOctagonLock` z 1.2: 0 -> 90). The dominant 1-degree bin is not a good measure
  of the direction of gyroid waves, with or without arcs; the statements in the README come from
  the sheets, and a plot of the linearized G-code confirms them (`i134` z 5.2: waves along X,
  bridge at 90 degrees, across them).
- `../136/changed-layers.txt` (head against master): 74 better, 4 same, 1 worse before; 73 better,
  5 same, 1 worse arc-aware. `i138-part` z 9.6 moves from better (84 -> 89 %) to the same (84 ->
  88 %). The worse layer is the same (`i142-Overhang_Flower` z 7.8: 60 -> 39 % arc-aware, 54 -> 47 %
  before).
- `../136/changed-layers-merge-vs-master.txt`: 74 better, 7 same, 1 worse, unchanged.
- `../683/bridge-directions.txt`: the same main directions, a larger share in them (for example
  `i147` z 22.7: 159 degrees 78 % -> 94 %, as the arc pieces join it); the same line counts and
  lengths within a few lines.
- `../683/changed-layers-*.txt`: the same changed layers with bridge changes; lengths up to 4 %
  longer (`i134` z 2.2: 8748 -> 9119 mm). A few lines that only differed by 1 to 4 mm of support or
  solid infill disappear.

The results of the earlier review rounds (`../683/changed-layers-r4.txt`, `-r5.txt`, the
`-r3` files, and the round sections of `../136/README.md`) were measured with the `G1`-only tools.
They are superseded by the final results above and were not recomputed.

Corpus runs sliced from now on: arc fitting off (`--arc-fitting disabled`), or tools that read arcs.
