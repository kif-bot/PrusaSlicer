# #175, round 2: clip open lines in a frame without a horizontal end edge

This is the fix round after the r1 review of #997. The r1 evidence is one directory up and is unchanged.

- **Head:** `3164c1b7eb` (fix) and `dc77fd99f3` (tests). They sit on `2dd4bbc371`, which merges master `d6006372b0`
  into the r1 head `53d87e5ba5`. Built as `build/`.
- **Base:** the same tree with the shear turned off. In `clip_extrusion`, `for (const int64_t k : {0, 1, -1})` is
  replaced by `{0}`, so the function clips exactly as master's does. This is called "no shear" below.
- **No range fallback:** the same tree with `if (! in_range)` replaced by `if (false && ! in_range)`.

## What changed since r1

r1 repaired Clipper's output afterwards (`restore_subject_order()`). That covered only a line kept whole, and it was
quadratic. The repair is gone. The defect is now avoided where it starts:

- **Where the defect starts.** Clipper 6.4.2 reverses a horizontal edge at the start of a bound
  (`ClipperBase::ProcessBound` calls `ReverseHorizontal`). For an open path, that edge can only be the first or the
  last edge, and the output keeps the reversed order. The local harness below agrees: of the wrong outputs, every one
  at a realistic scale has a horizontal first or last edge, and none has only a horizontal middle edge.
- **The fix.** If an end edge of the subject is horizontal, `clip_extrusion` clips in a sheared frame,
  (x, y) → (x − cx, (y − cy) + k (x − cx)). Here (cx, cy) is the centre of the subject's bounding box, and k is the
  first of 0, 1 and −1 for which neither end edge is horizontal. Each end edge rules out at most one k, so one of
  the three always works. After clipping, the shear is undone.
- **Why it is exact.** The shear is an integer map with determinant 1. It keeps areas and orientation, so the
  non-zero fill rule gives the same regions, and it is undone exactly for every vertex of the subject and of the
  clip. A crossing point is rounded in the sheared frame, so it can differ from Clipper's unsheared point by one unit
  (1 nm).
- **Range.** `ClipperLib_Z` uses 32-bit coordinates (±1,073,676,288). If a sheared point falls outside that range,
  the line is clipped without the shear, as before.
- **Cost.** One pass over the subject and the clip polygons, O(n + m), and only for lines with a horizontal end
  edge. With k = 0, nothing changes.
- **Testable seam.** The function now lives in `PerimeterGenerator::detail` and is declared in
  `PerimeterGenerator.hpp`. The call sites in `traverse_extrusions` are unchanged, through a `using` declaration.

## Unit tests: red without each mechanism, green on head

`results/junit_*.xml` and `results/test_*.log`, from `libslic3r_tests` on the final tree. "Red" means the case fails.

| test (tag) | case | head | no shear | no range fallback |
|---|---|---|---|---|
| `[ArachneFoldBack175Clip]` path with a horizontal first edge | the whole path is kept | green | **red**: the first two points are swapped | green |
| `[ArachneFoldBack175Clip]` path with a horizontal first edge | its tip is cut off at x = −9, −7, −5, −2 | green | **red** for all 4 cuts: a shortcut plus a separate 2-point piece inside, an out-and-back piece with coinciding ends outside, widths off by 0.02 to 0.09 mm (16 checks) | green |
| `[ArachneFoldBack175Clip]` exact retrace (0,0) (10,0) (5,0) (5,5) clipped at x ≥ 3 (r1 N1) | the return leg is kept | green | green | green |
| `[ArachneFoldBack175Clip]` path near the limit of the coordinates | clipped on the path | green | green | **red**: the path is lost (0 pieces) |
| `[ArachneFoldBack175]` Ω plate through `process_arachne` | the fins rest on the layer below (4 mirrors) | green | **red**: 7.446 mm fold-back for mirror (1, 1) | not run |
| `[ArachneFoldBack175]` Ω plate through `process_arachne` | the fin tips overhang by 0.5, 1, 2, 3, 4, 5, 6, 7 mm (r1 S1) | green | **red** for all 8: 7.34 to 9.49 mm fold-back | not run |
| `[ArachneFoldBack175Clipper]` pin of the Clipper behaviour | Clipper alone swaps the points | green | green | not run |
| `[ArachneStubs177]`, `[ArachneInnerCorner176]`, `[ArachneOrderE17]` | 2 + 4 + 8 test cases, unchanged | green | green | not run |

- **The width check** (corrected in round 3, see `../r3/`). The overhang case checks the width of the cut point to
  1e-3 mm. At the cuts x = −9, −7, −5 and −2, the interpolation is off by 0.000067, 0.000087, 0.000123 and 0.000309 mm
  on head, and by 0.000134, 0.000174, 0.000246 and 0.000614 mm with master's clipping. That leaves a margin of about 3
  to the tolerance. The cause: Clipper calls `ZFillFunction` with `pt.z() == 0`, so the distance from the start of
  the edge includes the start width.
- **The first run.** The first run of the fix round (`results/job_a.log`, `results/ctest_head_first.log`) checked the
  width to 1e-5 mm, which was too tight for either. It failed that check only, and the point positions were right.
  The final tree (`results/job_b.log`) differs from it only in that tolerance and in a code comment.

## Timing (S2)

`[ArachneFoldBack175Benchmark]` (hidden; run by tag): a closed circle of n points, radius 20 mm, its first edge made
horizontal so that every call is sheared. It is clipped by a rectangle that covers half of it, intersection and
difference, per line. Clipper alone vs `clip_extrusion`, from `results/bench_head.log` (first run; the code differs
from the final tree only in a comment):

| points | Clipper alone (ms) | `clip_extrusion` (ms) |
|---|---|---|
| 200 | 0.0111 | 0.0123 |
| 1000 | 0.0571 | 0.0620 |
| 2000 | 0.1158 | 0.1265 |
| 5000 | 0.2931 | 0.3207 |
| 20000 | 1.2055 | 1.2428 |

The r1 repair took 2.3, 54 and 860 ms at 1000, 5000 and 20000 points (reviewer's measurement on the same kind of
line).

## Local harness: which outputs are wrong, and which ways out work

`scripts/harness.cpp` and `scripts/candidates.cpp`, built against the bundled `clipper_z.cpp`. They clip random
simple open polylines of 2 to 8 points with random rectangles and triangles, by intersection and by difference. A
quarter of the edges are horizontal and a quarter vertical. A result is wrong if any of these holds:

- a piece is out of order along the subject;
- a piece goes out and back (its ends coincide);
- a point lies off the subject;
- the length does not add up.

The tolerance is 3 nm, and an out-and-back piece counts once it is longer than 30 nm. `SCALE` is the grid step in
nanometres. 100000 random subjects (seed 7), of
which about 70000 are simple and are used. The output is in `results/harness_results.txt`.

| way of clipping | 1 µm grid | 0.1 mm grid | 1 mm grid |
|---|---|---|---|
| Clipper alone | 1054 wrong | 1045 wrong | 1058 wrong |
| sheared when an end edge is horizontal (the fix) | 5 wrong | 0 wrong | 0 wrong |
| subject reversed, result reversed back | | 1069 wrong | |
| rotated by 90° | | 1058 wrong | |
| rotated by 90° only when an end edge is horizontal | | 275 wrong | |

- **Where Clipper alone goes wrong.** In 1045 of 1045 wrong outputs (0.1 mm grid), the first or the last edge is
  horizontal. The other rows show why reversing or rotating does not help: they only move the horizontal edge to the
  other end, or make a vertical end edge horizontal.
- **Agreement with Clipper alone.** With the fix, every output that Clipper alone gave right is identical, or within
  one unit (1 nm) at a crossing.
- **The 5 left on the 1 µm grid.** They are listed at the end of the results. Each retraces less than 0.3 µm where
  edges nearly overlap. Four of them have no horizontal end edge, and Clipper alone has 4 such outputs too.
- **Closed subjects.** 18905 simple polygons: no wrong output with or without the fix. With the fix, 444 differ by
  one unit at a crossing.

`results/whole_horizontal_lines.txt` (`scripts/whole_horizontal_lines.cpp`) shows a line that is horizontal from end
to end. Clipper alone returns it reversed, and the fix returns it in its own direction. Vertical and diagonal lines
come back in their own direction either way.

## ctest

`ctest -j4` on the final tree: 22 of 22 suites pass (`results/ctest_head.log`).

## Corpus subset (`results/compare_175r2.md`, `results/corpus_segments.txt`)

The same 18 cases × Arachne/Classic as in r1, sliced with `scripts/run30.sh` from the r1 directory. The no-shear
build was sliced twice.

- **Variance:** 36 of 36 identical between the two no-shear runs.
- **No shear → head:** 32 of 36 identical. All 18 Classic outputs are identical, because Classic does not use
  `clip_extrusion`. Four Arachne outputs changed:
  - **wedge, taperfin, lattice:** on 19, 7 and 14 layers, lines that are horizontal from end to end changed. Clipper
    alone returned them reversed; head prints them in their own direction. Per layer, the undirected set of extrusion
    segments is identical, and all 298 reversed segments are horizontal (`scripts/segdiff.py`). Extrusion is the same
    within 0.0001 mm of filament. Travel is −263 mm (wedge), −37 mm (taperfin) and +6 mm (lattice).
  - **necks, and some lines of lattice:** the width of a point where a line crosses the edge of the lower layer
    differs in the 5th or 6th digit (necks: 0.500335 → 0.500382 mm, one point). `ZFillFunction` measures the
    distances along the edge with the width difference included, and the shear does not scale that part.
  - The pockets, double coverage and minimum width of the changed regions are unchanged
    (`results/compare_175r2.md`).
- **Fold-backs:** the same on both sides; none in wedge, taperfin or lattice, and necks keeps its short pre-existing
  spurs.

**The direction of whole lines** (corrected in round 3). Lines with a horizontal end edge are no longer a special
case: they follow the same rule as every other line. Clipper's output direction depends on the shape of a line in
general, and other lines can come back reversed with or without the shear. That is pre-existing, and the comment in
`traverse_extrusions` says so. Lines that are horizontal from end to end now come back in their own direction. This
does not make an open line start where `Arachne::PerimeterOrder` (#962) turned it to start. An earlier version of
this paragraph said it did; that was wrong.

## Reporter project (`results/reporter_175r2.md`)

The project stays private; only numbers are given there.

- **11 vs 0 fold-backs.** With master's clipping (no shear) there are 11 fold-backs on 11 layers, z 3.0 to 26.2 mm,
  8.59 to 9.01 mm each. Head has 0. Both option sets give the same result.
- **Other changed layers.** On 11 more layers, open lines with a horizontal end edge are printed the other way
  round than on master. The segments are the same, and each of these layers has 12.3 to 12.4 mm more travel than on
  master, about +136 mm in total; the whole file has +96 mm. The layer at z 26.0 gains one fan command. z 33.4 is the
  last layer, and its only change is the filament statistics after it.
- **r1 count vs reviewer.** The r1 reviewer counted 9 fold-backs on base (not z 11.0 and 12.0) with the settings
  stored in the project. Here, z 11.0 and 12.0 fold back by 8.63 and 8.64 mm on base with those settings too. The
  options are listed in `results/reporter_175r2.md`.
