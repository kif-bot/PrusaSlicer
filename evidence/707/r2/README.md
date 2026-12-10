# #707 r2: bounded margin on dense hulls (PR #736, review r2)

Fix branch `epic/7-707-check-parity`, commit `a554a7999e` "libseqarrange: Bound the work of the margin of the check on dense hulls", on `fca82bc5da` (r1, `../r1/README.md`).

## What changed since r1

- **Bounded cut-depth estimate** (`calc_PolygonSequentialCutDepth`). The support is found by bisection over the hull. At most 8 support points count at each end of a span, with their weights lowered by that of the next point so that the depth stays continuous. The work is at most 32,768 chords plus 1024 linear scans of the points. Polygons with at most 8 points within the support band, which covers boxes and the usual hulls, compute exactly the r1 value.
- **Nested conversions on the grid.** The arrange conversion includes the grid polygon of the check, which includes that of 2.9.7's polygon, so containment holds exactly, also for degenerate fallbacks.
- **Degenerate fallback.** It is now the hull of the grid cells of the points rather than their bounding box: a strip along a slanted line.
- **Clipper range.** It is checked in the zones of every caller, including the overloads for printer types.

## Results

| | r1 | r2 |
|---|---|---|
| Prepare, 1024 vertices of 30 mm | 134 ms (review) | 4.1 ms |
| Prepare, 2048 vertices of 5 mm | 6.0 s (review) | 6.2 ms |
| Prepare, 4096 vertices of 30 mm | 7.6 s (review) | 9.0 ms |
| Prepare, 4096 vertices of 150 mm | 1.6 s (review) | 9.0 ms |
| 2.9.7 decimation of the same hulls | 0.04–0.36 ms | same |
| #96 `repro96`, replays, jitter 20/20 | collide | identical (`results/cli.txt`, `replay.txt`, `jitter.txt`) |
| #96 base clear from (X / Y) | +2.0 / +2.7 mm | identical (`results/boundary-scan.txt`) |
| V3 verdicts against 2.9.7 | 30/30 | identical (`results/v3-rerun/`) |
| V3 arrange | valid, same beds | identical |
| 2.9.7 polygons inside the check (V3) | all, excess ≤ 0.13 µm | identical (`results/contain.txt`) |
| Full ctest | 22/22 | 22/22 (`results/ctest-r2.txt`) |
| `libseqarrange_tests` | 35 cases | 39 cases, all pass (`results/unit-test-output.txt`) |

The polygons of the evaluation do not change: the r2 outputs are byte-identical to r1's for the CLI probes and the containment, and identical in the verdict and arrange columns of V3.

`results/unit-test-output.txt` also shows the following.

**Work and timings of the cut-depth estimate.** For 64 to 4096 vertices; the chord bound and the exact point-visit count are asserted.

**Margin of squares by side.** This corrects the r1 README sentence "boxes under 1.84 mm now get the full margin":
- full margin (1.11 mm) up to 1.55 mm;
- 1.00 mm at 1.60 mm, 0.62 mm at 1.70 mm, 0.18 mm at 1.80 mm;
- 0 at the tested rotations from 1.85 mm.

Review r2 measured up to 2 µm for some rectangles just above 1.84 mm, and exactly 0 from about 2.5 mm.

**Arrange polygon width against 2.9.7.** This is the bed-size trade-off. The arrange polygon is wider by:
- circles: 2.28 mm at 20 mm, 3.05 mm at 100 mm, 4.05 mm at 200 mm and 3.64 mm at 240 mm, which is two margins plus up to two growth steps;
- boxes: 0.20 mm at 20 mm and 1.01 mm at 200 mm, up to two growth steps.

**The review's symmetric hexagon under ±1e-6 mm noise.**
- The decimation keeps 4 to 6 vertices, and the check box moves by up to 2.10 mm.
- For every seed the check polygon contains the noisy hull and its decimated polygon, so the remaining noise sensitivity never makes the check smaller than the object or than 2.9.7's polygon.

**The 50 × 50 mm diagonal line.** It becomes a strip of 1001 grid steps², not its 250,000-step bounding box.

## Reproduce

As in r1 (`../r1/README.md`). Run `tools/r2eval.sh` from the tree root with `i707/` and `v3/` beside it, then `v3/tools/compare.py` on `v3/out30r2`.
