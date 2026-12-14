# #251 round 1 (review r1 of the PR): repair only at the folds, pair limits, per-instance export repair, warning names

Branch `epic/27-251-csg-repair`. The r1 head was `4132f36280`. The new head is `4eed2a5296`, with three new commits on top:
- `b858051a42`: local repair, pair limits, never throws;
- `cefeaf5006`: per-instance repair in the export;
- `4eed2a5296`: warning names.

Base `3eb457e631`. All runs use one Linux build container and a release build. Inputs are generated models only.

## Test runs

| run | tree | cgal `[MergeObjectVolumes],[MeshBoolean]` | shared `[MeshExportLogic]` | ctest |
|---|---|---|---|---|
| `green/` | head `4eed2a5296` | pass: 32 assertions, 7 test cases | pass: 73 assertions, 7 test cases | **22/22** |
| `red-r1head/` | `4132f36280` plus the head's `MeshExportLogicTests.cpp` | pass (r1 tests) | **4 of 7 fail**: the three warning tests (r1 text: "these parts … : same, , c, d, e, f"), and the 65 m export (see below) | – |
| `red-master/` | master plus the head's `MeshExportLogicTests.cpp` and chain A | chain A **fails** | **4 of 7 fail**: the export rounds (fallback from export 4), the three warning tests | – |

The logs include per-test durations (`--durations yes`).

The three "written as before the repair" tests pass on master. That is their purpose: they pin the master output byte for byte. They cover an export without folds, two overlapping instances, and the 65 m export.

On the r1 head, the 65 m export fails. The r1 whole-mesh repair had no pair limit and changed that file (4701 self-intersecting pairs). The head declines it.

The six-round test takes 5.9 s at the head, against 2.1 s at the r1 head. With the local repair the files keep more faces (export 6: 13536, against 8764), so the later booleans take longer.

## Cost on a large mesh (`bench/`, harness `harness/Bench251Tests.cpp`)

The harness is a hidden Catch2 test added to `slic3r-shared-tests` only for these runs (`harness/run.sh bench-*`). It is not part of the branch. The large mesh is an icosphere: 327,680 faces, radius 20 mm.

| case | master `3eb457e631` | r1 head `4132f36280` | head `4eed2a5296` |
|---|---|---|---|
| merge of a part with a real self-intersection, few pairs (one vertex pushed through, 14 pairs) | 0.131 s | 0.480 s | 0.478 s |
| merge of a part with a real self-intersection, many pairs (a cap moved through, 1310 pairs) | 0.088 s | 0.355 s | **0.178 s** |
| export, 2 overlapping instances, no folds (the negative volume misses the sphere) | 0.534 s | 0.972 s | 1.017 s |
| export, 1 instance, no folds | 0.528 s | 0.735 s | 0.805 s |
| export, 2 overlapping instances, hole through the sphere | 0.545 s, file not repaired | 1.007 s, union repair rejected, file not repaired | 1.583 s, each instance repaired (109 pairs each) |
| export, 1 instance, hole through the sphere | 0.535 s, **file self-intersects** | 0.877 s, repaired | 1.055 s, repaired |

Notes on the rows:
- Few pairs: the 0.01 mm pass removes none of the 14 pairs, so there is no retry. The remaining cost is one attempt (0.35 s).
- Many pairs: the 1310 pairs exceed the limit of 200, so the part is not repaired. The cost is the pair count.
- No folds: there is nothing to repair. The extra time over master is the check for folds in each instance.

## Threshold sweep of the local repair (`bench/head-4eed2a5296.txt`, `SWEEP251` lines)

These are the files of the six export rounds before the repair, each repaired with one threshold. The volume change is in mm³, the face count is after the repair.

| export (centre x) | pairs | 0.001 mm | 0.01 mm | 0.02 mm | 0.05 mm | two-step (as shipped) |
|---|---|---|---|---|---|---|
| 3 (315 mm) | 22 | rejected | 6612 → 4970, -0.0029 | 4688, -0.0098 | 3144, +0.0054 | 0.01 mm, 0.33 s |
| 4 (415 mm) | 28 | 9658, -0.0015 | 8168, +0.0034 | 7962, -0.0029 | 5982, +0.0068 | 0.01 mm, 0.54 s |
| 5 (515 mm) | 13 | rejected | rejected, 3 pairs left | 10512, -0.0068 | 9214, +0.0195 | 0.02 mm retry, 1.02 s |
| 6 (615 mm) | 49 | rejected | rejected, 7 pairs left | 11016, +0.0137 | 8490, +0.0488 | 0.02 mm retry, 1.19 s |

Far from the origin (the first round, cube and hole):
- At 16, 24 and 32 m the repair succeeds.
- From 40 m the files have 388 to 4701 pairs, and the repair declines them.

## Pair counts (`probe/`)

These come from an instrumented build of the head's code, which is not part of the branch: `fprintf` of the self-intersecting pairs before and after each pass.
- `probe1-*`: an earlier draft, with a retry limit of 4 and a pair limit of 64. It ran with the repair local (`local`) and over the whole mesh (`global`, the step 2 behaviour). With the local repair, export 6 had 7 pairs left after 0.01 mm. A retry limit of 4 skipped the retry and the test failed. This chose the limit of 10.
- `probe2-local.txt`: the head's limits (200 and 10). It gives the largest fold count, 109 pairs (the sphere with a hole at bed coordinates), and the real self-intersections: 14 pairs (spike) and 1310 pairs (cap).

The probe timings are inflated by the extra full pair counts. Use `bench/` for timings.
