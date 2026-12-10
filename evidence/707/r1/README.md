# #707 r1: the check and the arrange on the solver grid (PR #736, review r1)

Fix branch `epic/7-707-check-parity`, commit `fca82bc5da` "libseqarrange: Keep the check within the arrangement on the grid of the solver", on top of `08eb74a1bc` (r0, `../README.md`).

## What changed since r0

- **Invariants on the grid.**
  - The invariants arrange ⊇ check ⊇ 2.9.7 now hold after the conversion to the solver grid. They cover the object footprints and the unreachable zones.
  - Each prepared polygon carries the polygons it must cover:
    - the arrange covers the check and the old decimation;
    - the check covers the old decimation.
  - Their truncated points are merged, and the hull is verified to contain them. If it does not, the fallback is a box of whole grid steps.
- **Degenerate input.**
  - Points and lines keep an area of at least one grid step.
  - The range is checked on the input before any hull.
- **Margin.**
  - The margin follows a continuous estimate of how deep the decimation can cut (`calc_PolygonSequentialCutDepth`). It no longer depends on the vertices of the hull.
  - Rectangles with sides of at least 2√2·t (1.84 mm) get no margin at any rotation. Smaller boxes get the full margin.
- **Arrange growth.** It is bounded by the source polygon's box, not by the check polygon's.

## Results

| | r0 (`08eb74a1bc`) | r1 (`fca82bc5da`) |
|---|---|---|
| #96 CLI `repro96` | exit 3, `small-tree-1 / small-tree-base` | same (`results/cli.txt`) |
| Replays of the 2.9.7 / 3.0 dumps | collide | collide (`results/replay.txt`) |
| Jitter ±1e-4 mm, 20 seeds | 20/20 / 20/20 | 20/20 / 20/20 (`results/jitter.txt`) |
| #96 base clear from (X / Y) | +2.2 / +3.0 mm | **+2.0 / +2.7 mm** (`results/boundary-scan.txt`) |
| Exact hull (reference) | −1.1 / −1.6 mm | −1.1 / −1.6 mm |
| 2.9.7 | +0.2 / +0.3 mm, unstable | – |
| CLI probes `bs-*` | collide on all, up to bs-x+2 / bs-y+2 | collide up to bs-x+1 / bs-y+2; bs-x+2 is clear |
| V3 verdicts against 2.9.7 | 30/30 | 30/30 (`results/v3-rerun/`) |
| V3 arrange | valid on 30, same bed counts | valid on 30, same bed counts |
| 2.9.7 polygons inside the check (V3) | all, excess ≤ 0.13 µm | all, excess ≤ 0.13 µm (`results/contain.txt`) |
| Mean extra margin over 2.9.7, issue96 | 0.89 mm | 0.77 mm |
| Full ctest | 22/22 | 22/22 (`results/ctest-r1.txt`) |

The trade-off table of r0 does not get worse: the cost on #96 is 0.2–0.3 mm lower. The only change in box behaviour is that boxes under 1.84 mm now get the full margin, which is conservative. On the grid, the check footprint of a box with no margin can be one grid step (0.1 mm) larger than 2.9.7's.

`results/unit-test-output.txt` is the output of `libseqarrange_tests` (35 test cases, all pass). It includes:

- the noise scan of the synthetic #96 layout. The genuine 2.9.7 grid path changes its verdict with the noise 0.3–0.5 mm closer than the reported position; the new check does not change its verdict;
- the thin rectangle: 4 vertices on the grid, against 4 vertices of area 0 in 2.9.7;
- margin continuity: the square with a sample on its top edge gets a margin of 0 at −1, 0 and +1 unit, and 0.0034 mm at +1000 units;
- the grid boundary of a box of half-side 10.049749 mm: −100..100 steps in 2.9.7, −101..101 now;
- the arrange growth on review finding 6: 2.48 mm, against 2.70 mm in 2.9.7;
- the vertex counts and preparation times per object, and the time of the check of the reported plate;
- the statistics of the random hulls. The largest change of the margin under noise of 100 units is 0.0022 mm.

## Reproduce

The setup is the same as r0 (`../README.md`, "Reproduce"): `i707/` holds the dumps, the probes and the r0 tools, and `v3/` holds the V3 corpus.

1. `tools/r1eval.sh` builds the tools, then runs:
   - the CLI reproduction and the probes;
   - the replays and the jitter runs;
   - the boundary scan (`../tools/exp3.sh`, both dumps, with and without decimation);
   - `tools/fixcorpus.sh`, the V3 run and the containment.
2. Compare the V3 output with `v3/tools/compare.py corpus <2.9.7 out> v3/out30r1 summary.json table.md`.
