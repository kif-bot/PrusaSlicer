# #166: a speed modifier keeps the walls of the object and prints with its speeds

**Final:** head `3f9a03ef7c` (walls `07b228faac`, fills `3f9a03ef7c`) on master `c15ffa8c86` (with #207, #212, #169, #778, #784). The code is the same as in round 2; the rebases had no conflicts.
- Tests: `[SpeedModifier]` 9 of 9 in 3 of 3 runs — `test-head.txt`; the tests of #207, #212 and #784 pass — `test-shared.txt`; ctest 22/22 — `ctest-head.txt`.
- Gate, master `c15ffa8c86` vs head: `gate-raw.txt`. Every project without a speed modifier is **byte-identical**, i171 and i172 included (with #778 master is deterministic there), in both runs of each; i173 with its random painted fuzzy skin is the exception, all its role lengths except the fuzzy external perimeter are identical — `i173-fuzzy-roles.md`. Speed projects — `speeds.md`.
- Round 2 (master `d15093b9bc`, before #778 and #784): `round2-d15093b9bc/` — the same gate (i171/i172: same extrusion moves per layer and role, in another order, as master vs master), `perf.md` (master vs head, alternating runs; no difference above the run-to-run spread), `mutation.txt` (the new small perimeter test fails when a tagged path takes the island config; the older one fails when it takes the island small perimeter speed).
- Round 1 (master `28e1fe1444`): the sections below and `before-rebase/`.

Round 1 commits (local, never pushed; the same code as the final commits apart from the round 2 test and helper rename) under test before the rebase, branch `epic/166-speed-regions` on master `28e1fe1444`:
- (before the rebase) `a4d6c81101`, walls: Slicing: Let a speed modifier keep the walls of the object.
- `d7e6b54ae1` (head), fills: Fill: Print the infill of a speed modifier with its speeds.

"master" below is `28e1fe1444`. "master\*" is `28e1fe1444` plus only the declarations the new tests need to compile (`SpeedRegions.{hpp,cpp}`, the unused `ExtrusionAttributes::speed_region` field), without the fix. The tests ran on master\*. The G-code gate ran against master, and the speed tables are the same against both.

## Tests
| Build | Runs | Result |
|---|---|---|
| master\*, `[SpeedModifier]` | 3 | 6 of 8 test cases fail in every run — `test-master.txt`. The two that pass are the option list check and the "no speed options, no tags" guard. |
| commit `a4d6c81101` alone, all `fff_print_tests` and `[SpeedModifier]` | 1 | 278 test cases pass; `[SpeedModifier]` 7 of 7 (83 assertions) — `test-commit-a.txt` |
| head, `[SpeedModifier]` | 3 | 8 of 8 (90 assertions) — `test-head.txt` |
| head, full ctest | 1 | 22/22 — `ctest-head.txt` |

Failures on master\*, run 1:
- **A speed modifier does not cut the perimeters:** 6 external perimeter extrusions lie inside the box along the modifier border, for both perimeter generators.
- **A modifier with speed-type options only does not split the perimeters:** the external loop count is 2 instead of 1.
- **A speed modifier keeps its small perimeter speed:** wrong speeds.
- **Changing a speed of a modifier updates the speeds of the walls:** wrong speeds.
- **Dynamic overhang speeds of a speed modifier:** no tagged paths with overhang data.
- **A speed modifier keeps its infill speeds:** wrong speeds.

## Corpus
`corpus/m` holds the `evidence/18` projects (`i166`–`i173`, from the upstream reports; not copied here) and the projects that `scripts/mk166.py` builds:
- `g-walls`, `g-small`, `g-gapfill`, `g-overhang`, `g-infill`: the #167 box, with its modifier changed to set only the speeds named.
- `g-density`: the same box with a modifier that sets only `fill_density`.
- `i173-nofuzzy`: i173 without its painted fuzzy skin. Fuzzy skin is random (`std::random_device`), so i173 itself differs from run to run on master.

Every project is sliced to text G-code by `scripts/corpus.sh`, using `scripts/job.sh`. `scripts/compare.py` compares G-code. It ignores only the header time stamp, `config_id` and random UUIDs. Its `layers` mode compares, per layer and `;TYPE:` role, the extruded length (G2/G3 measured as arcs), E and the length per feed rate. `gate-raw.txt` is its full output.

### Projects without a speed modifier
| Project | master vs head |
|---|---|
| i167, i168, i168-noper, i168-onlyper, i169, i170-range, i170-vlh, i170-vlh-range, g-density | **byte-identical** |
| i173-nofuzzy, bed 1 | **byte-identical** (master = master over 2 runs, head = head over 2 runs) |
| i173-nofuzzy, bed 2 | **byte-identical** to master run 1. Master itself differs from run to run here: the `M486` object ids and the `objects_info` order change. `LabelObjects::init` numbers the objects in the order of a `std::map` keyed by `ModelObject` pointer, so the ids follow the heap layout. Master with `GLIBC_TUNABLES=glibc.malloc.tcache_count=0` changes them too. With the ids replaced by the object names, all runs are identical apart from the `objects_info` order. |
| i171, i172 | the infill order differs from run to run on master (#778). Per layer and role, head = master, and master = master over 2 runs (2258 and 181 layer/role pairs). |
| i173 (fuzzy) | random by design. Per-role lengths: every role is identical across all runs except the fuzzy external perimeter, where head is within the master spread — `i173-fuzzy-roles.md`. |

### Projects with a speed modifier
`speeds.md`: per role, the total extruded length and the length at the speeds of the modifier, master / head.
- **i166** (the reported project) and **g-walls**: the cut is gone. The wall lengths equal those of the box without a speed modifier (g-walls: external perimeter 20899 → 14151 mm, the same as g-small and g-infill). The modifier side keeps the modifier speeds. In i166, about a quarter of the master wall length is the extra walls along the cut; on the head, infill fills that space.
- **g-infill:** sparse infill at the modifier speed goes from 314 mm to 17936 mm. Solid infill at the modifier speed: 3588 → 3616 mm. The top solid infill lies only on the last layer, above the modifier, so it keeps the object speed.
- **g-small, g-gapfill, g-overhang:** the cut is gone (g-gapfill and g-overhang). These boxes have no small loops, gap fill or overhangs inside the modifier, so no path changes speed. The unit tests cover these speeds.

## Performance
`perf.md`: wall time and peak RSS of the launcher, master\* vs head, 3 alternating runs on a shared machine. No difference shows above the run-to-run spread: medians are within 7 % in time and 1 % in RSS.

Print test: **needed** (`needs-print-test`). Print a box with a speed-only modifier over half of it (the #166 project) and check two things: the walls are continuous across the modifier border, and the surface looks the same where the speed changes.

## Round 2: review r1 fixes
Head `6e04e9621d` (commit 3, "Slicing: Ignore the ironing speed, keep a modifier's over bridge speed") on `3f9a03ef7c`, master `c15ffa8c86`. Files: `review-r1/`, script `scripts/review-r1.sh`.

Changes:
- `ironing_speed` is no longer a speed-type option. A modifier that sets only `ironing_speed` shares the walls and fills and tags nothing, as on master.
- `calculate_extrusion_speed_limits` also splits the solid infill over bridges of a layer region whose fills have parts tagged with a region with a non-zero `over_bridge_speed`. Before, a fill stored in a region with `over_bridge_speed` 0 ignored the non-zero over bridge speed of a modifier sharing it.
- New tests check feed rates in the G-code: the ironing-only modifier, the gap fill speed (1.2 mm thin wall, Classic), the over bridge speed (object/modifier 19/7, 0/7, 19/0, on a slab bridging between front and back legs, so the solid infill above the bridge is shared by both halves), and the dynamic overhang speed (a model that overhangs in both halves). The small perimeter test now checks the speed of every wall of each half.

Tests:

| Build | Runs | Result |
|---|---|---|
| head, `[SpeedModifier]` | 3 | 12 of 12 (151 assertions) — `review-r1/test-head.txt`, list `review-r1/test-list.txt` |
| head, full ctest | 1 | 22/22 — `review-r1/ctest-head.txt` |

Mutations, each built and run alone, then reverted (`review-r1/mutation.txt`):

| Mutation | Test | Result |
|---|---|---|
| `ironing_speed` back in `speed_type_options` | ironing speed modifier | fails, 17 of 23 assertions |
| over bridge split only in regions with their own non-zero speed | over bridge speed | fails in the 0/7 case |
| gap fills not split by speed regions | gap fill speed | fails, 2 assertions |
| no overhang data for walls tagged with a region with dynamic speeds | dynamic overhang speeds | fails: no tagged overhang data, no extrusion at the overhang speed |
| a tagged small loop gets the small perimeter speed of the island (B) | small perimeter speed | fails on the speed checks; the extent check passes |
| reverted | `[SpeedModifier]` | 12 of 12 |

Gate (`review-r1/gate-raw.txt`): the projects without a speed modifier, sliced with a launcher built from the code of `6e04e9621d` (only the test file changed after that build), against the master `c15ffa8c86` outputs of the final round. All are **byte-identical**: i167, i168, i168-noper, i168-onlyper, i169, i170-range, i170-vlh, i170-vlh-range, g-density, i171, i172, i173-nofuzzy (both beds). Second runs of i171, i172 and i173-nofuzzy are identical to the first and to master's second run.
