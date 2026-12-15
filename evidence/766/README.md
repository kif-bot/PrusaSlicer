# #766 Phase B: the check is the envelope only

Branch `epic/7-766-noise-stable-verdict`, code commit d97e043d79, head b5e9592a5a (merge of master 40fb171eca).
Base for "before" is master a02129f80d (with #949). The "before" runs swap master's `seq_preprocess.cpp` into the same build tree (`tools/` has the dump tool and scripts).

Owner decision: B. The check uses the envelope (`calc_PolygonSequentialEnvelope`) alone. The arrangement is unchanged.

## Layout

| Folder | Content |
|---|---|
| `phase-a/` | Phase A model and results (unchanged) |
| `before/` | base: polygon and placement dumps, E07 corpus, first versions of the new tests on base |
| `before-final-tests/` | base: the final new tests (they fail on base, as expected) |
| `after/` | head before the master merge: dumps, corpus, ctest, the libseqarrange and `[SequentialPrint]` suites |
| `after-merged/` | head b5e9592a5a: ctest, libseqarrange and `[SequentialPrint]` suites, CLI rerun |
| `compare/` | `base-vs-head.txt` (arrange dumps), `v297-verdicts.md` (V3 corpus against 2.9.7), `v3-table-707r2.md` (2.9.7 source table) |
| `tools/` | `seq766dump.cpp` (polygon and placement dump), `compare_dumps.py`, `v3/` corpus generator |

## The arrangement is unchanged (with one grid-level exception)

`compare/base-vs-head.txt`, 4000 random hulls of #736 plus 3 fixtures:

- arrange polygon: 0 of 4003 differ
- solver footprint: 0 of 4003 differ
- solver zones: **1 of 4003 differs** (hull 3118, one zone). The head zone contains the base zone and is larger by 3 square grid steps: one vertex moves from (-1018,-382) to (-1012,-376) in grid units. The cause is the envelope, which is now one of the references of the arrange polygon. It keeps arrange ⊇ check exactly on the solver grid. Without it, the check zone of this hull would stick out of the arrange zone by that much.
- placements: 24 random sets on the CORE One, 139 lines, 0 differ
- E07 corpus (arrange 1 and 2, as-is and strict checks, slices): 232 files, 0 differ

## Tests (head)

- `[Sequential Arrangement Interface],[Sequential Arrangement Preprocessing]`: 31 cases pass (`after-merged/libseqarrange-interface-preprocess.txt`).
- `[SequentialPrint]`: 33 cases pass, including `check_outline_rays` (`after-merged/fff-sequentialprint.txt`). The drawn nozzle-level zone takes the same path (`calc_NozzleUnreachableZone` → `prepare_PolygonForSequentialSolver`), so it follows the envelope. The triangle section now places a square inside the triangle's bounding rectangle but outside its envelope: there is no conflict, and the outline does not overlap.
- Noise test, 200 seeds of ±1e-6 mm, 8 rays, 0.1 mm steps:

| Shape | base: largest move | base: verdicts turned | head: move | head: turned |
|---|---|---|---|---|
| #766 hexagon | 21.0 steps | 6634 | 0.0 | 0 |
| elongated tip | 32.6 steps | 10680 | 0.0 | 0 |
| 3 or 4 vertices | 18.7 steps | 0 (2.9.7: 158) | 0.0 | 0 |
| 10 random elongated hulls | 0 | 0 | 0.0 | 0 |

- Cover test: the hull is strictly inside the check, and the check reaches the hull support × 1.005 plus the margin in the 64 envelope directions. The 2.9.7 polygon stays inside the check for circles. For the hexagon it reaches beyond the check on 121/200 seeds (fails on base, by design).
- #736 containment test: arrange ⊇ 2.9.7 footprint and zones, and arrange ⊇ check, for every hull. Check ⊇ 2.9.7 is kept for the round hulls (ellipses, box) only. 2.9.7 reaches beyond the check for 10 of 205 hulls.
- Full ctest on the head: 21/22. Only `slic3r-app-cli-tests` fails ("CLI reports invalid G-code substitutions": "Execution blocked: Pending forced preset reconfigurations or updater error"). It passed on the unmerged head. Rerun alone on the same tree: the test passes twice, and the whole `slic3r-app-cli-tests` suite passes (`after-merged/cli-rerun.txt`). This is an environment flake, not caused by this change.

## Parity deviation (C++, head, 4000 hulls of #736)

The 2.9.7 polygon reaches beyond the new check for 897/4000 hulls. Median 1.29 mm, 90 % 10.60 mm, 99 % 73.4 mm, max 138.5 mm. This is the same as the Phase A model (897, 1.29, 10.6, 138), because the envelope did not change. Under 1e-4 mm noise, 3586 of 16000 noisy 2.9.7 decimations fall outside the noise-free check. That is the instability that B removes.

## E07 2.9.7 comparison corpus

`compare/v297-verdicts.md`: 29 V3 layouts run, base and head give the same verdicts, and 0 collision verdicts differ from 2.9.7. `issue96-small-tree` was not run: the reporter project is not committed.
