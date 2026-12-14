# #266: the between objects G-code before the travel to the next object (+ #267 review nits)

Branch `epic/266-between-objects-gcode-order` on master `53f5702a5a`, two commits:

- `254ace0f20` GCode: Take the first point of a pending layer change without a recorded copy (#267, review R2-1 and
  R2-3 of #902; no G-code change)
- `d115f02689` GCode: Run the between objects G-code before the travel to the next object (#266, head)

Build variants (one build tree, `scripts/build-test3.sh`; the first run of the same script, `scripts/build-test.sh`,
had an earlier version of the R2-3 test and is superseded):

| variant | `GCode.cpp/.hpp` | test file |
|---|---|---|
| master | `53f5702a5a` | head |
| nits | `254ace0f20` | `254ace0f20` |
| nodrop | `254ace0f20` without `take_pending_layer_change_move()` in `placeholder_parser_process()` | `254ace0f20` |
| head | `d115f02689` | `d115f02689` |

## Tests (`results/tests`, `summary.txt`)

| test | master `53f5702a5a` | nits `254ace0f20` | nodrop | head `d115f02689` |
|---|---|---|---|---|
| "Sequential print runs the between objects G-code before the travel to the next object" (#266) | **fails**: 34 of 200 assertions | | | passes (200) |
| "A layer G-code which reports the position it moves to drops the pending layer change" (#267 R2-3) | passes (327) | passes (327) | **fails**: 65 of 327 (`xy_moves.size() > 1`, 1 move) | passes (327) |
| `[CancelObject]` | | passes (823, 8 test cases) | | passes (1023, 9 test cases) |
| full ctest (Xvfb, software GL) | | | | 22/22 passed |

The #266 test, per section on master (`section-master-*.log`): "the G-code runs after the clearing lift, before the
travel" fails (the head is no longer above the end of the finished object when the G-code runs, 6), "the travel to the
next object returns to the clearing height first" fails (the first travel after the G-code is the travel to the first
point, inside the block of the next object, 4), "the first layer temperatures are set before the travel" fails (24, with
and without a between objects G-code), "the next object starts at its first point" passes on master as well (master
also reaches the first point: the travel to it starts from the origin of the object the writer believes it is at).
Each runs with firmware, OctoPrint and no labels, ramping lift on and off.

The R2-3 test: a layer G-code `G1 X5 Y5 F6000 ; park` followed by `{position[0] = 5}{position[1] = 5}`. With the drop,
the travel to the first point is planned from the parking position (lifted, several moves, `travel to first layer
point`); without it, the rest of the old ramp goes from the parking position to the first point in a single move
(`layer change`). Both reach the first point, which is why the #900 test did not see the difference. CLI excerpts of
the second layer, `results/probe-267/` (`scripts/nodrop-probe.sh`, CORE One profile, two cubes, ramping lift).

## Corpus (`scripts/corpus.sh`, `scripts/corpus-job.sh`, `scripts/classify.py`)

CLI slices with the CORE One (and MK4) profile, master vs head and master vs nits, 27 cases + the E30 matrix
(`scripts/run_matrix.sh`, 32 cases, models of `evidence/30`); all 54 + 2×32 runs exit 0 (`results/corpus/runs-*.txt`,
the cases in `jobs.txt`). The cases: three models (`A`, `cube_with_hole`, `frog_legs`, 3 copies each) sequential with
an empty `between_objects_gcode`, the RatRig `;BETWEEN_OBJECTS\nG92 E0`, a park (`G1 X5 Y5`), a park after a Z move
down (`G1 Z1`, `G1 X5 Y5`), first layer temperatures which differ from the other layers (230/215 °C, bed 70/60 °C),
ramping lift on and off, labels firmware, OctoPrint and off; the MK4 profile with a 20 mm cube; non-sequential
controls with the park G-code set.

### master vs head (`results/corpus/classify-master-vs-head.md`, `classify-e30-master-vs-head.md`)

| | cases | result |
|---|---|---|
| sequential | 23 + 14 (E30) | all `reordered`: the only differences are the first layer temperatures and the lines of `between_objects_gcode` moved before the travel to the next object, plus, after a non-empty G-code with ramping lift, one `G1 Z` per transition at the start of the travel (the forced first Z, at the clearing height; it repeats the current height unless the G-code moved Z; without ramping lift the travel starts with its lift move, which master emits too); 0 removed, 0 other moved or added lines |
| non-sequential controls | 4 + 18 (E30) | byte-identical |

Every transition between two objects of head (2 per sequential case): the temperatures and the between objects G-code
come before the travel to the next object (`order ok` 2/2 everywhere, master 0/2), the travel starts at or above the
highest extrusion so far (2/2), and with labels they are outside every block (2/2). `M73`/estimate lines change only in
the cases with a park move (the head now travels to the park position from the end of the object, not from the next
one).

With an empty `between_objects_gcode` the only change is the position of the first layer temperatures (`M104`, and
`M140` when the bed temperature changes): now before the travel to the next object instead of after it. No move
changes (`seq-*-empty-*`, `seq-*-temps-empty-*`, `seq_coreone_profile`, `seq_mk4_profile`: 0 added lines).

Excerpts: `results/excerpts/` (a transition with an empty G-code and with the `G1 Z1` park, master and head). In the
`G1 Z1` park case the head travels to the next object only after lifting back from Z1 (`G1 Z12.2` first); on master
the G-code ran at the origin of the next object, down to Z1 next to it.

### master vs nits (`classify-master-vs-nits.md`, `classify-e30-master-vs-nits.md`)

All 59 files byte-identical apart from the generation time and the UUIDs: the #267 commit does not change the G-code.

## Bundled profiles

- 3.0 bundled presets (`resources/presets`, 546 files, master `53f5702a5a`): none sets `between_objects_gcode`.
- 2.9.8 bundles (upstream `resources/profiles`, 35 `.ini`): 24 have the key, only RatRig sets it: `G92 E0` or
  `;BETWEEN_OBJECTS\nG92 E0`, which do not depend on the order. The 2.9.7 test copies in the repository
  (`legacy_2_9_7_datadir`) have it empty.

## Not checked

- Printing on hardware.
- Firmware flavours other than Marlin 2 (test) and the CORE One / MK4 bundles (corpus), e.g. RepRapFirmware `G10`
  temperatures.
- A between objects G-code which waits for temperatures (`M109`/`M190`): the custom G-code check (`custom_gcode_sets_temperature`)
  is unchanged; such a G-code now waits above the finished object instead of above the next one.

## Review round 1 (head `63299bf063`)

New commit `63299bf063` GCode: Test the position reported by the between objects G-code (on top of `d115f02689`).
It removes the forced XY move to the reported position, which no real case could reach: a reported `position` is
already in the writer and in `last_position` when `placeholder_parser_process()` returns, so the travel starts there.
It also removes the `position_before_custom_gcode` variable and corrects the comment at the G-code: the head is at the
clearing height without any z-hop, because the lift of the travel comes after the G-code. The commit adds:

- "Sequential print travels to the next object from the position the between objects G-code reports": a between
  objects G-code `G1 X5 Y5 Z1` with `{position[0] = 5}{position[1] = 5}{position[2] = 1}`, ramping lift on. Checks:
  - the travel starts at (5, 5) at or above the clearing height;
  - every move of the travel is on the line from (5, 5) to the origin;
  - the next object starts at its first point;
- a section "An empty G-code adds no move" in the #266 test: every move between the temperatures and the travel is
  above the clearing height;
- the R2-3 test of #267: a comment that the planner's move count is the discriminator. The highest-Z check was
  removed because it did not tell the two paths apart.

Scripts: `scripts/r1.sh` (build, tests, variants, corpus) and `scripts/multi.sh` (multi-extruder cases). The variant
`nohandle` is the head without the position update in `placeholder_parser_process()`.

| test (`results/tests-r1`) | master `53f5702a5a` | nohandle | head `63299bf063` |
|---|---|---|---|
| #266 test | **fails** | | passes (227) |
| reported position test | **fails**: `REQUIRE(travel.size() > 1)`, the travel is one move from the old position | **fails**: collinearity 3.78 (limit 0.01), the travel starts elsewhere | passes (9) |
| `[CancelObject]` | | | passes (994, 10 test cases) |
| full ctest (Xvfb, software GL) | | | 22/22 passed |

Corpus (`results/corpus-r1`): the old head `d115f02689` against the new head, the 27 + 32 cases above. All 54 runs exit
0, and all 59 files are identical apart from the generation time and the UUIDs. The commit does not change the G-code.

### Multi-extruder sequential (`results/multi`, `results/excerpts-r1`)

Setup:
- XL 2T profile, two cubes (`scripts/gen_seq_tools.py`, one per tool), `--complete-objects`, labels firmware;
- `--no-wipe-tower`, because 3.0 refuses a wipe tower with a multi-material sequential print;
- between objects G-code empty, `;BETWEEN_OBJECTS\nG92 E0`, or a park `G1 X5 Y5`;
- ramping lift on and off.

All 18 runs exit 0. Master against head, `classify-master-vs-head.md`:
- all transitions are reordered as on the single-tool corpus;
- with ramping lift, a non-empty G-code adds the one `G1 Z<clearing>`;
- the only other differences are the `M104.1` preheat lines of the XL. Their time estimates (P/Q) move by 1 s.

On this profile `order ok` and `outside blocks ok` show 0/1 for master and head alike, and do not flag a defect. The
classifier counts the tool change temperature (`M104 S70 T0 ; set temperature ;cooldown`), which belongs to the next
object inside its label block.

### The z-hop variant (A1, prepared, not in the PR: `scripts/a1-zhop.patch`)

Before a non-empty G-code it lifts by the travel lift (`get_travel_lift()`) as a Z-only move. `[CancelObject]` passes
(994). `classify-head-vs-a1.md` shows:

- an empty G-code: identical to the head;
- a non-empty G-code: `G1 Z<clearing + lift>` before the G-code. The travel then starts from that height, so with
  ramping lift it climbs by the lift a second time. Clearing height 20, lift 1.5: the travel's peak is Z 23 instead of
  21.5 on master and on the head (`excerpts-r1/seq-xl2t-park-ramp-*.txt`). If A1 is chosen, the travel should stay at the
  lifted height instead of adding the lift again.

## Review round 2: A1, the owner's decision (head `1ffa1a767e`)

New commit `1ffa1a767e` GCode: Lift the head before the between objects G-code (on top of `63299bf063`). The owner
chose A1: a z-hop before a non-empty between objects G-code, and the same G-code as before when it is empty.

- When the G-code is not empty, the head is lifted by the z-hop of the travel (`get_travel_lift()`: the ramp height with
  ramping lift, the lift height without; 0 outside of the lift limits) as a move of Z only, after the clearing lift.
- The travel to the next object starts with the forced move back to that height (as before, for a G-code which moves Z
  without reporting it). It does not lift the head again: it goes at that height and descends at the origin of the next
  object. This fixes the double lift of the prepared variant (peak Z 23 instead of 21.5): the peak of the transition is
  the clearing height and the z-hop, as with an empty G-code.
- Without a z-hop nothing is added; the G-code runs at the clearing height as in `63299bf063`.
- An empty G-code takes the same path as before: byte-identical output.
- On master, the G-code ran after the travel, at the clearing height over the origin of the next object (the travel
  descends there). With A1 it runs over the end of the finished object, at the clearing height plus the z-hop.

Script: `scripts/a1.sh` (build, tests, variants, ctest, corpus, multi-extruder cases); classifier
`scripts/classify_a1.py`. The variant `nohandle` is A1 without the position update in `placeholder_parser_process()`;
"63299bf063" is the test binary built with the `GCode.cpp`/`GCode.hpp` of the previous head. Launchers:
`launchers.md5`. A first job on `140067bbeb` (the same `GCode.cpp`) found a wrong search in the new z-hop 0 test (it
took the first layer temperature of the start G-code); the test was corrected, and the job's corpus had not run (the
A1 launcher was not saved), so all results below are from the second job.

### Tests (`results/tests-a1`)

| test | 63299bf063 | nohandle | A1 `1ffa1a767e` |
|---|---|---|---|
| #266 test, new section "The G-code runs with the z-hop of the travel above the clearing height" and "The transition gets no higher than with an empty G-code" | **fails**: 12 of 290 assertions, all in the z-hop section (the G-code runs at the clearing height) | | passes (302) |
| reported position test (ramping lift): the travel starts at (5, 5) at the clearing height + 1.5, no higher, on the line to the origin | **fails**: the travel starts at 20.0 instead of 21.5 | passes | passes (9) |
| new: "does not repeat the move to the next object which the between objects G-code reports": the G-code parks at the origin of the next object and reports it; no `G1` with X or Y may follow before the travel to the first point | passes | **fails**: 2 of 32, `G1 X40 Y10 F7800 ; move to origin position for next object` (ramping lift on and off) | passes (30) |
| new: "without a z-hop runs the between objects G-code at the clearing height" (lift 0, ramping on and off): no move between the temperatures and the G-code | passes | | passes (8) |
| `[CancelObject]` | | | passes (1107, 12 test cases) |
| full ctest (Xvfb, software GL) | | | 22/22 passed |

With A1 the travel after a non-empty G-code is a single move (no ramp), so the collinearity of the reported position
test no longer depends on the position update (it passes for `nohandle`). The new test does: with the report the
writer knows the head is at the origin and writes no XY move; without it, it writes the move again.

### Corpus (`results/corpus-a1`, `results/excerpts-a1`)

The 27 + 32 cases above with master, `63299bf063` and A1; all 108 runs exit 0, the 18 multi-extruder runs too.
`classify-a1*.md`: old head vs A1, and for each transition the Z at the first line of the G-code and the peak, for
master / `63299bf063` / A1.

| | cases | `63299bf063` vs A1 | G-code Z (master / old / A1) | peak |
|---|---|---|---|---|
| empty between objects G-code, sequential | 10 + 2 (E30) + 2 multi | **byte-identical** | – | unchanged |
| non-sequential controls | 4 + 18 (E30) | byte-identical | – | – |
| `G92 E0` or park, ramping lift (lift 1.5) | 6 + 5 (E30) | transitions only: `G1 Z<top + 1.5>` before the G-code; the ramp after it (6 moves) becomes one XY move at that height and the descent | top / top / top + 1.5 | top + 1.5 everywhere |
| park or `G92 E0`, no ramping lift (lift 0.2 on the CORE One, 0.3 on the XL) | 6 + 5 (E30) + 2 multi | transitions only: `G1 Z<top + lift>` before the G-code | top / top / top + lift | top + lift everywhere |
| E30 brim cases (lift 0.6) | 2 | transitions only: `G1 Z<top + 0.6>` before the G-code | top / top / top + 0.6 | top + 0.6 everywhere |
| MK4 `G92 E0` (lift 0.6) | 1 | transitions only | 20.0 / 20.0 / 20.6 | 20.467 and 20.6 / same / 20.6 and 20.6 |
| XL 2T `G92 E0` and park, ramping lift | 2 multi | the transition as above, and the `M104.1` preheat estimates (P/Q) move, as in round 1 | 20.0 / 20.0 / 21.5 | 21.5 everywhere |

The peak never exceeds the clearing height plus the z-hop. In one MK4 transition the ramp of master and of the old head
was cut short by an obstacle (20.467); A1 lifts the full z-hop (0.6) before the G-code, so that transition peaks at
20.6, the configured lift. `classify-master-a1.md` is the round-1 classifier, master vs A1: the 7 `UNEXPLAINED` cases
are the ramp cases with a non-empty G-code, whose removed lines are the ramp moves replaced by the flat travel.

Excerpts: `seq-A-park-ramp-disabled-{63299bf063,a1}.txt` (the old head plans the ramp from the end of the finished
object while the head is at the unreported park position; A1 goes straight from there at Z 13.5) and
`seq-A-parkz-noramp-firmware-{63299bf063,a1}.txt` (`G1 Z12.2` before the G-code which goes down to Z 1, then the
forced `G1 Z12.2` before the travel).
