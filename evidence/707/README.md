# #707: the sequential check misses the #96 collision that 2.9.7 reports (epic #7)

Fix branch: `epic/7-707-check-parity`, commit `08eb74a1bc` "libseqarrange: Check placed objects with a polygon that float noise cannot turn" on master `93a26be07b`. It merges cleanly with master `78e1f42340`; none of the commits in between touch the files the fix changes.

**Result:**
- With the fix, 3.0 reports the #96 collision (`small-tree-1 / small-tree-base`), as 2.9.7 does.
- The verdict holds for all 20 seeds of vertex jitter up to 1e-4 mm.
- On the V3 corpus, every polygon of the check contains 2.9.7's polygon for the same object; the largest excess is 0.13 µm, the size of the injected jitter.
- The V3 re-run matches 2.9.7's verdict on all 30 layouts, the #96 project included.
- The full ctest passes (22/22).

## Root cause

The check decimates each object's convex hull (Douglas–Peucker, tolerance t = 0.65 mm). It then grows the result until it contains the hull: it scales about the origin and re-centres the bounding box. On a nearly round hull (the #96 base has 101 vertices), the vertices that the decimation keeps depend on the last digits of the coordinates. The decimated polygon, and so the side that faces a neighbour, changes with float noise.

- 3.0 (`sequential_objects_to_print`) and 2.9.7 (`get_objects_to_print`) compute the same hulls, up to 8e-6 mm (`results/polygon-diff-before.txt`). That difference changes the decimated base by 0.61 mm (Hausdorff distance), and the verdict flips.
- **Cross replay:** each library gives the same verdict for the same dump. The 2.9.7 dump collides and the 3.0 dump does not, in both libraries. So the code paths agree; only the noise of the input differs.
- **Under ±5e-6 mm jitter of the vertices:** the given position collides on 12 of 20 seeds (`results/bisect.txt`) and on 7 of 10 seeds (`results/boundary-scan.txt`), in both versions. 2.9.7's report on this project was a lucky draw.

### Bisect

The suspects were (a) the S5 growth bound, (b) `334116e707`, (c) the extra 23 mm slice of 3.0 and (d) the printer geometry. Every tree of epic #7 behaves the same (`results/bisect.txt`, `results/cli-margin-scan-*.txt`):

| Tree | #96 bed 0 (repro96) | CLI margin scan (bs-*) | Noise share at the given position |
|---|---|---|---|
| S3 `4c89c0940d` | none | bs-x-0.5 collides, bs-y-0.5 does not | 12/20 |
| S4 `f0c0a1611a` | none | same | 12/20 |
| S5 `776c6f8b7d` | none | same | 12/20 |
| master `69061cd24c` (V3) | none | same | – |
| 2.9.7 | collision | collides to bs-x+0.1 / bs-y+0.2 | 7/10 to 12/20 (same code path, cross replay) |

- (a) and (b) are not the cause.
- (c): replaying the dumps with the 23 mm slice added to the 2.9.7 dump, or removed from the 3.0 dump, does not change the verdict (`results/replay-after.txt`: `d297_plus23`, `d30_minus23`).
- (d): the printer geometry is the same in both dumps.

## Fix

All of it is in `src/libseqarrange/src/seq_preprocess.cpp`. Two call sites in `seq_interface.cpp` switch to the new preparation.

- **The check polygon** (`prepare_PolygonForSequentialSolver`, `extra_safety` false): the convex hull of an *envelope* and of the old decimation of the same input.
  - The envelope is a 64-direction k-DOP around the hull. Each support distance is grown by 0.5 % plus an adaptive margin. It does not depend on which vertices survive, so it cannot turn under noise.
  - The margin is `weight · t · (1 + 1/√2)`, where the weight goes from 0 to 1 as the hull gets rounder. The roundness is the smallest distance of a hull vertex from the chord of its neighbours, below 2t. Hulls whose vertices the decimation cannot drop (boxes, low-vertex hulls) get no margin.
  - Including the old decimation makes the polygon never less cautious than before on the same input.
- **The arrange polygon** (`extra_safety` true): the old decimation of the original polygon, grown until it contains the check polygon. This keeps the S5 growth bounds and their fallbacks (no decimation hang and no overflow, round 2–5 guards of #651). It keeps the vertex count low and the arrange deterministic, and the arrange never places objects that the check then rejects.
- **Scale-down:** the polygon is replaced by its convex hull after the truncation to solver units. The truncation of closely spaced vertices made the 64-gon non-convex, which made the solver miss two V3 collisions in an earlier version of the fix (`mk4s-near-bed-plus`, `c1l-close`).

### Tests added

- `seq_test_preprocess.cpp`, "The polygon of the check contains the decimated polygon and follows the vertices". It uses 4000 random hulls with the same generator as #651, 339 of them nearly round, and checks:
  - the envelope contains the hull and has at most 64 vertices;
  - its extension is bounded;
  - on the round hulls the envelope contains the decimation under noise;
  - the check polygon contains the decimation of the same input;
  - the support stays continuous across noise.
- `seq_test_interface.cpp`, "The check of placed objects keeps its verdict under float noise": a synthetic equivalent of #96, since the project file has no stated licence. Its slices are 88/77/88/154-gons and a 101-gon base on the CORE One geometry. It scans −2 to +4 mm in 0.1 mm steps with 8 noise seeds and asserts:
  - a collision at the reported position for every seed;
  - wherever the old decimation collides, the new check collides too;
  - at most one mixed position, and a monotone boundary.

  Output: `results/unit-test-output.txt`.
- The tests of #651 and the `[SequentialPrint]` and `[SequentialArrange]` tests pass unchanged.

## Results

### #96 reproduction (bed 0 of the reporter's project)

| | Before (3.0 master) | 2.9.7 | After |
|---|---|---|---|
| CLI `repro96`, `--fail-on-sequential-collision` | exit 0, no collision | collision (2.9.7 driver) | exit 3, `small-tree-1 / small-tree-base` |
| Replay of the 2.9.7 dump | collision (8 / 9) | collision | collision (8 / 9) |
| Replay of the 3.0 dump | none | none | collision (60 / 69) |
| Jitter, 20 seeds, 2.9.7 dump | mixed (12/20 at ±5e-6 mm) | mixed (same code path) | 20/20 collision at ±1e-4 mm |
| Jitter, 20 seeds, 3.0 dump | mixed | mixed | 20/20 collision at ±1e-4 mm |
| V3 `issue96-small-tree` | none (verdict ≠) | `small-tree-1 / small-tree-base` | `small-tree-1 / small-tree-base` (verdict =) |

Files: `results/cli-margin-scan-30-after.txt`, `results/replay-after.txt`, `results/jitter-1e-4mm-after.txt` and `results/exp2-after-*.txt` (±2 mm in 0.1 mm steps, 20 seeds per position, all collide).

### Margin probes: where the #96 base stops colliding

The probe moves the base away from the tree along +X or +Y. Each position gets 10 verdicts: the dump as given plus 9 seeds of ±5e-6 mm jitter. The tables give the first position with no collision; the full rows are in `results/boundary-scan.txt`.

| Polygon of the check | +X clear from | +Y clear from | Stable under noise |
|---|---|---|---|
| exact hull (no decimation; reference) | −1.1 mm | −1.6 mm | yes |
| before = 2.9.7 (old decimation) | +0.2 mm (mixed 6–7/10 from −0.4 mm) | +0.3 mm (mixed 5–7/10 from −0.7 mm) | **no** |
| fix with margin 0 | +0.2 mm (mixed) | +0.3 mm (mixed) | no |
| fix with margin B = t (0.65 mm) | +1.1 mm | +1.5 mm | yes |
| **fix with margin A = t·(1 + 1/√2) (1.11 mm), on the branch** | **+2.2 mm** | **+3.0 mm** | yes |

The CLI probe on the real project agrees (`results/cli-margin-scan-*.txt`):
- 2.9.7 collides up to bs-x+0.1 and bs-y+0.2.
- 3.0 before the fix: up to bs-x-0.5 and bs-y-1.
- The fix collides on every probe, up to bs-x+2 and bs-y+2.

The synthetic unit test agrees: the decimation band ends at +0.1 mm, and the envelope is clear from +2.1 mm (X) and +2.6 mm (Y).

### V3 corpus: conservativeness against 2.9.7, per layout

`results/per-layout.md` and `results/containment.txt` compare every polygon of the check with 2.9.7's polygon for the same object and slice. The 2.9.7 dumps come from the 2.9.7 driver; the 3.0 dumps from the fix build. Each 2.9.7 polygon is decimated as given and under 20 seeds of ±1e-4 mm jitter, then tested against the 3.0 envelope.

- **Containment:** every 2.9.7 polygon lies inside the 3.0 envelope in all 29 layouts that have a 3.0 dump. The largest excess is 0.13 µm, the size of the jitter itself.
- **Extra margin over 2.9.7, mean of 64 directions:** 0 for every box and low-vertex hull, and up to 1.01 mm for round hulls. Per-layout means are 0.19 to 1.01 mm on layouts with round objects: issue96 0.89 mm, mini-close 1.01 mm, mixed layouts 0.34–0.44 mm.
- `mk4s-near-bed` produces no 3.0 dump, as before the fix. Its verdict is none on both sides.
- `results/excess297-*.txt` gives 2.9.7's own decimation excess over the hull per polygon, for reference.

### V3 re-run (`results/v3-rerun/`)

The full corpus of `evidence/7-v3` was run again with the fix build. The #96 project now stays in the corpus permanently: `evidence/7-v3/tools/fetch_issue96.sh`.

- **Verdicts:** 30 of 30 match 2.9.7. `issue96-small-tree` changes from ≠ to =. `mk4s-instances-close` stays "~", the instance naming of V3, which is not a difference.
- **Arrange:** valid on all 30 layouts, with the same bed counts as before the fix. `custom-mixed6` still fits on 1 bed where 2.9.7 used 2.
- **Positions:** arrange positions differ from the first V3 run on more layouts, because the arrange polygon of round objects is larger. All of them are valid.

### Tests

Clean Release build of `08eb74a1bc`. Full ctest: 22/22 passed (`results/ctest-after.txt`). `libseqarrange_tests`: 1 224 060 assertions in 30 test cases.

## Margin trade-off (A is on the branch)

| Option | Margin | Random round hulls (339): old decimation outside the check polygon under noise | #96 probe clear from (X / Y) | V3 corpus |
|---|---|---|---|---|
| **A** | t·(1 + 1/√2) = 1.11 mm | 0 | +2.2 / +3.0 mm | 30/30 verdicts =, all contained |
| B | t = 0.65 mm | 28 hulls, by up to 0.43 mm | +1.1 / +1.5 mm | 30/30 verdicts =, all contained |
| C | 0.5 mm fixed | not bounded (empirical) | – | – |

- A is the smallest margin that contains 2.9.7's decimation under any noise on the random round hulls. The bound comes from the re-centring shift of up to t/2 per axis.
- None of the 30 V3 layouts is accepted by 2.9.7 and rejected by A.
- **The cost:** the #96 base moved 0.2–2.1 mm (X) or 0.3–2.9 mm (Y) away from the tree is accepted by 2.9.7 and rejected by A. On round objects, A keeps them up to about 2 mm further apart than 2.9.7's best case. B would reject the same layouts only up to +1.0 / +1.4 mm.
- The switch is one constant: `SEQ_POLYGON_ENVELOPE_MARGIN` in `seq_preprocess.hpp`.

## Reproduce

The scripts expect a source tree with `i707/` beside it: the dumps, the probe 3MFs and these tools; and `v3/`: the V3 corpus and the tools of `evidence/7-v3`.

1. **Probe projects.** Make them from the #96 project with `evidence/7-v3/experiments/repro96.py` and `mkexp9.py`: `repro96.3mf` and the `bs-*.3mf` margin probes. List the probe names in `i707/list9.txt`.
2. **Dump hook.** `tools/patch_tree.py <tree> <297|30> tools` adds the dump hook `SEQ_DUMP=<prefix>` and `seqreplay` to a 2.9.7 or 3.0 tree. A dump holds the printer geometry, the object slices and the schedule that the check receives.
3. **Replay.** `seqreplay <dump>` prints the verdict. It reads three environment variables:
   - `SEQ_REPLAY_SHIFT="<id> <dx> <dy>"` moves an object;
   - `SEQ_REPLAY_JITTER="<seed> <amplitude>"` adds vertex noise (scaled units, 1 = 1e-6 mm);
   - `SEQ_REPLAY_NODECIMATE=1` checks the exact hulls.
4. **Evaluation.** `tools/fixeval.sh <jobs>` builds the tools, then runs the CLI reproduction and the probes, the replays, `exp2.sh` and the jitter runs. `tools/fixcorpus.sh` runs V3 and the per-layout containment (`seqcontain`, with the 2.9.7 dumps of the driver). `tools/exp3.sh` gives the boundary positions.
5. **Options.** Set `SEQ_POLYGON_ENVELOPE_MARGIN` and rebuild `seqreplay` to compare the margin options.

The #96 project itself and the dumps made from it are not stored here, since the project has no stated licence.
