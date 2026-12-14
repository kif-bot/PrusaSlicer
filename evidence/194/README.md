# #194: The brim is printed by the perimeter extruder of the first object

Upstream: `prusa3d/PrusaSlicer#15573`. Epic: #21.

- base: `edacd1929cb3c816dc07d7d9909450202d1ae2fe` (master)
- head: `a4ea8f1801fe4ad641d051f7f739c23c297dfba3` (branch `epic/21-brim-perimeter-extruder`)
- one build job: Release build in `build`, `-j8`, the full ctest with `-j4` under a virtual display, then
  the corpus on head; then the changed sources of base (the test file stays at head), a rebuild, the new
  test and the corpus on base.

## Tests

| run | result | log |
|---|---|---|
| new test on head | passed, 54 assertions | [tests/new-test-head.log](tests/new-test-head.log) |
| new test on base | **red**: 5 of 54 assertions fail | [tests/new-test-base.log](tests/new-test-base.log) |
| full ctest on head | 22/22 suites passed | [tests/ctest-head.log](tests/ctest-head.log) |

On base the new test fails in three sections:

- "Support printed by the other extruder touches the bed": the brim goes to tool 0 (support), and the
  first layer starts with tool 0, for the model on tool 1;
- "With objects of different extruders, the first object decides": the same with the first object on tool 1;
- "With a wipe tower, a soluble support extruder still starts the first layer": the brim goes to the
  soluble support tool 0 instead of the model tool 1.

The other sections pass on base and on head: support printed by the current extruder, a raft (an object
with a raft has no brim), a first object whose perimeter extruder does not print on the first layer, no
brim setting (brim width 0, no brim type), a sequential print, and a single-extruder printer.

## Corpus

An inverted L (an arm 24 mm over the bed, 8 mm high, on a 6 mm column; `scripts/gen_model.py`), sliced
by the CLI of each build with the system profiles of the Prusa XL 2T (PETG on T0 with an 80 °C bed, PLA
on T1 with a 60 °C bed) and the MK4 (`scripts/run_corpus.py`). The CLI takes 1-based extruders, the
G-code has 0-based tools: "model 2, support 1" is "model T1, support T0".

| case | settings | what it checks |
|---|---|---|
| d194 | support T0 from the bed, model T1, brim 5 mm, no skirt | the reported case |
| d194r | support T1, model T0 | the model tool is already the lowest |
| d194z | support with the current tool (0), model T1 | only one tool on the first layer |
| d194s | d194 with a 3-loop skirt on the first layer | the skirt split over the tools |
| d194m | no support, perimeters T1, infill T0, skirt 3 layers high | perimeter and infill tools differ |
| d194w | d194 with a wipe tower (contact distance 0 and synchronized support layers, as the wipe tower requires) | the wipe tower |
| d194seq | d194 printed sequentially | must stay identical |
| d194n | d194 with brim width 0 | must stay identical |
| single | MK4, support, brim, skirt | must stay identical |

### Summary

From [corpus/report.md](corpus/report.md) (`scripts/compare.py`). "Identical" ignores only the run
metadata (the date, the "time" field and the random ids). The filament totals are the slicer's own.

| case | identical | bed_temperature_extruder | initial tool | first bed temperature (M140/M190) | tool changes | total filament [g] | wipe tower filament [g] |
|---|---|---|---|---|---|---|---|
| d194 | no | 0 | T0 -> T1 | 80 -> 60 | 53 -> 54 | 4.57 -> 4.57 | 0.00 -> 0.00 |
| d194m | no | 0 | T0 -> T1 | 80 -> 60 | 80 -> 80 | 3.34 -> 3.34 | 0.00 -> 0.00 |
| d194n | yes | 0 | T0 -> T0 | 80 -> 80 | 53 -> 53 | 4.53 -> 4.53 | 0.00 -> 0.00 |
| d194r | yes | 0 | T0 -> T0 | 80 -> 80 | 54 -> 54 | 4.61 -> 4.61 | 0.00 -> 0.00 |
| d194s | no | 0 | T0 -> T1 | 80 -> 60 | 53 -> 54 | 4.63 -> 4.62 | 0.00 -> 0.00 |
| d194seq | yes | 0 | T0 -> T0 | 80 -> 80 | 55 -> 55 | 4.57 -> 4.57 | 0.00 -> 0.00 |
| d194w | no | 0 | T0 -> T1 | 80 -> 60 | 41 -> 40 | 7.45 -> 7.39 | 2.89 -> 2.83 |
| d194z | yes | 0 | T1 -> T1 | 60 -> 60 | 0 -> 0 | 4.42 -> 4.42 | 0.00 -> 0.00 |
| single | yes | 0 | none -> none | 60 -> 60 | 0 -> 0 | 4.39 -> 4.39 | 0.00 -> 0.00 |

The initial tool is the first tool change of the slicer (the tool picks of the XL start G-code,
`T1 S1 L0 D0`, are not counted); the single-tool MK4 G-code selects no tool.

### The first layer

From [corpus/layer0.md](corpus/layer0.md) (`scripts/layer0.py`): the runs of extrusions on the first
layer, in print order.

| case | before | after |
|---|---|---|
| d194 | T0 brim > T0 support > T1 model | **T1 brim** > T1 model > T0 support |
| d194s | T0 skirt/brim > T0 support > T1 skirt > T1 model | **T1 skirt/brim** > T1 model > T0 skirt > T0 support |
| d194m | T0 brim > T0 solid infill > T1 perimeters | **T1 brim** > T1 perimeters > T0 solid infill |
| d194w | T0 brim > T0 support > tower T0, T1 > T1 model | **T1 brim** > T1 model > tower T1, T0 > T0 support |
| d194r, d194z, d194n, d194seq, single | unchanged | unchanged |

In d194seq the first layer of the sequential print already starts with T1 on base, so the brim is
printed by T1 on base and on head: the sequential tool ordering is not changed (see the limits below).

### What changes, and why

Every difference comes from the new order of the first layer. The extrusion paths and the filament per
role of the objects are the same in all cases (the per-layer tables of `corpus/report.md`; the wipe tower
of d194w excepted, see below).

The count of differing layers in `corpus/report.md` includes layers whose moves are all equal. In d194, 58
layers differ: the moves change on layers 0 and 1 only (the new order, and the travel from the tool that
ends layer 0). On the other 56 layers every move is equal (0 changed, 0 added, 0 removed), and only the
`M73` progress lines differ, because the time estimate changes by about a second; the last layer also
carries the statistics at the end of the file (filament per tool, 54 tool changes). The `M104.1` preheat
lines of layers 0 and 1 follow the new tool-change positions (`corpus/diff-d194.txt`). d194s is alike.

1. **The brim** moves from the support or infill tool to the perimeter tool of the object (24.85 mm of
   filament from T0 to T1 in d194 and d194w, with the first skirt loops in d194s). This is the fix.
2. **The initial tool** is the first tool of the first layer, so it changes from T0 to T1 in d194,
   d194s, d194m, d194w. The XL start G-code follows: it heats, homes and purges the initial tool first
   (`; purge first tool` instead of `; purge second tool`), see the preamble hunks of
   [corpus/diff-d194.txt](corpus/diff-d194.txt).
3. **The first-layer bed temperature**: these XL profiles have `bed_temperature_extruder = 0`, which
   means the first printing tool decides the bed temperature. The first tool is now T1 (PLA, 60 °C)
   instead of T0 (PETG, 80 °C), so `M140`/`M190` set 60 instead of 80 in d194, d194s, d194m and d194w.
   With `bed_temperature_extruder` set to a tool, or with filaments of the same bed temperature,
   nothing changes. The cases that already start with the brim tool (d194r, d194z) and those without
   a change (d194n, d194seq, single) keep their bed temperature.
4. **The skirt** (d194s): the loops of a first-layer skirt are split over the tools of the first layer in
   their order (`skirt_loops_per_extruder_all_printing`). The first tool gets two of the three loops, so
   they move from T0 to T1 with the brim: skirt and brim 37.85 mm on T0 and 6.34 mm on T1 before,
   the other way round after. The skirt and brim filament is the same in mm; the slicer's total differs
   by 0.01 g because PLA and PETG have different densities.
5. **The tool order of later layers** (d194m, d194w): each layer starts with the last tool of the layer
   below, so when the first layer ends with another tool, the order of the following layers with two
   tools flips too (T0 T1 <-> T1 T0). The extrusion paths of one tool are the same, but their start
   points follow the new order, so the moves change (d194m: 3 skirt layers and alternate layers). The
   filament per role and the number of tool changes stay the same in d194m.
6. **The number of tool changes** can differ by one, because the chain starts with another tool:
   d194 and d194s +1 (53 -> 54: the first layer now ends with the support tool, and the next layer is
   printed by the model tool only), d194w -1 (41 -> 40), d194m ±0.
7. **The wipe tower** (d194w): the tool changes on the tower go the other way (PLA to PETG instead of
   PETG to PLA on the first layer and the flipped chain above), and there is one tool change less. The
   slicer's totals: 7.45 g -> 7.39 g in all, 2.89 g -> 2.83 g on the wipe tower. The per-role sums of
   `compare.py` count every move with a positive E, so on the tower they include the ramming and the
   unretracts and are not comparable. For the same reason the per-layer columns "same extrusion paths"
   and "same filament per role" of d194w read "no" on every layer: they include the tower. That the
   objects are unchanged rests on the whole-print table of d194w in `corpus/report.md`: every object role
   has the same filament on the same tool before and after (the brim moves from T0 to T1), and only
   `Wipe tower T0` and `Wipe tower T1` differ. The lower tower total comes from the tool changes alone:
   one change fewer, and the changes go the other way. The wiping volumes matrix of these profiles is the
   same in both directions (140 mm³), so the direction moves the purge from one tool to the other rather
   than changing the volume.

### Unchanged

- **d194n** (brim width 0): no brim setting, no change of the order.
- **d194seq** (sequential printing): the brim stays with the first extruder of the first layer, as on
  base. The sequential tool ordering does not put the brim extruder first; follow-up #941 tracks it.
  This case does not exercise the sequential guard of `get_extrusions()`: its sequential first layer
  already starts with T1, the perimeter extruder, so the brim goes to T1 with or without the guard. The
  test section does exercise it, see "Round 2" below.
- **d194r, d194z**: the brim tool already printed first.
- **single**: one tool.

## Limits

- With objects of different perimeter extruders, the first object decides (the brim is one collection
  for all objects; `Print::brim_flow()` already used the first region).
- An object with a raft has no brim, so the brim setting does not change its order.
- If the perimeter extruder of the first object does not print on the first layer (its first part starts
  above the bed), the brim goes to the first extruder of the layer, as before.
- The tool ordering is planned before the brim is generated, so a brim setting that generates no brim (for
  example an inner brim on an object without holes) still starts the first layer with the perimeter
  extruder.
- With a wipe tower and a soluble extruder on the first layer, the soluble extruder still starts the
  layer; the brim extruder follows it and prints the brim in its turn.

## Round 2 (review of #940, round 1)

- head: `1d1fbddf14` (adds the test commit "Tests: Pin the sequential brim and the raft exclusion of the
  brim rule" on top of `a4ea8f1801`); base master `edacd1929c`, unchanged. No source file changed, so the
  corpus above (run on `a4ea8f1801`) stands.
- one build job: the head build, the new test, the new test with the sequential guard removed (a local
  edit in the job, never committed), the head source back, the full ctest with `-j4`.

| run | result | log |
|---|---|---|
| new test on head | passed, 60 assertions | [round2/new-test-head.log](round2/new-test-head.log) |
| sequential section with the guard removed | **red**: 2 of 9 assertions fail | [round2/new-test-noguard.log](round2/new-test-noguard.log), edit [round2/guard-removed.diff](round2/guard-removed.diff) |
| new test with the head source back | passed | [round2/new-test-restored.log](round2/new-test-restored.log) |
| full ctest on head | 22/22 suites passed | [round2/ctest-head.log](round2/ctest-head.log) |

What changed in the test:

- **Sequential section.** Before, it used support on tool 0 and the model on tool 1, where the sequential
  first layer already starts with the perimeter extruder (as d194seq), so it could not fail without the
  guard. It now puts perimeters and infill on different tools, in both assignments, and requires that at
  least one starts the sequential first layer with a tool other than the perimeter extruder. With
  perimeters on tool 1 and infill on tool 0 the sequential first layer starts with tool 0; without the
  guard the brim goes to tool 1, after tool 0, and the two checks of the brim tool and of the brim first
  fail ("perimeter tool 1" in the log).
- **Raft section.** It now has two objects: the first with a raft on tool 0 and its perimeters on tool 1,
  the second without a brim on tool 1. The first layer has both tools, no object has a brim, and the order
  stays ascending (0, 1). A regression of the raft exclusion would start the layer with tool 1.

The base run of round 1 (5 of 54 assertions fail) was not repeated: the two changed sections check the
base behaviour (no reorder with a raft, the sequential brim on the first extruder) and are not meant to be
red on base.

## Files

- `scripts/gen_model.py`: the model; `scripts/run_corpus.py`: the cases and the profiles;
  `scripts/compare.py`: the paired move-by-move comparison (G0/G1/G2/G3 counted, layer by layer);
  `scripts/layer0.py`: the first-layer sequences.
- `corpus/report.md`: the full comparison; `corpus/layer0.md`: the first layers;
  `corpus/diff-<case>.txt`: the unified diff of the G-code of the cases that differ, without the run
  metadata.
- `tests/`: the logs of the new test on head and base and of the full ctest on head.
