# #175, round 3: tests for k = −1 and for a horizontal last edge

This is the final round after the r2 review of #997. It adds tests only; the production code is the same as in r2
(`PerimeterGenerator.cpp` and `.hpp` unchanged). The r2 evidence is in `../r2/`. Its README was corrected for the
width numbers and the line direction, as marked there.

- **Head:** `a9c1c17706` (tests) on `dc77fd99f3`, master `d6006372b0`. Built as `build/`.
- **Variants:** the same tree with `clip_extrusion` changed:
  - **no shear:** `{0, 1, −1}` → `{0}`, which is master's clipping;
  - **k ∈ {0, 1}:** `{0, 1, −1}` → `{0, 1}`;
  - **no range:** `if (! in_range)` → `if (false && ! in_range)`.
- **Run:** all six tags on head, then `[ArachneFoldBack175]` and `[ArachneFoldBack175Clip]` on each variant
  (`results/job.log`).
- **ctest:** `ctest -j4` on head passes 22 of 22 suites (`results/ctest_head.log`).
- **Corpus:** not rerun, because no production code changed.

## The new cases

In `[ArachneFoldBack175Clip]`, every direct case now runs on its path and on the reversed path (`reversed`), so a
horizontal last edge is tested directly too.

The new chamfered path is (0, 0) (4, 0) (4, −2) (3, −1) (0, −1) (−2, 1) mm. Its first edge is horizontal, which rules
out k = 0, and its last edge is (−2, 2), which rules out k = 1. Only k = −1 works. It runs kept whole, and cut on its
first edge at x = 0.5, 1.5 and 2.5.

## Red / green (`results/junit_*.xml`)

| case | head | no shear | k ∈ {0, 1} | no range |
|---|---|---|---|---|
| tip path kept whole | green | **red** | green | green |
| tip path kept whole, reversed (horizontal last edge) | green | **red** | green | green |
| chamfered path kept whole | green | **red** | **red** | green |
| chamfered path kept whole, reversed | green | green | green | green |
| tip path cut at x = −9, −7, −5, −2 | green | **red** ×4 | green | green |
| tip path cut, reversed | green | **red** ×4 | green | green |
| chamfered path cut at x = 0.5, 1.5, 2.5 | green | **red** ×3 | **red** ×3 | green |
| chamfered path cut, reversed | green | green | green | green |
| exact retrace (r1 N1), both directions | green | green | green | green |
| path near the coordinate limit, both directions | green | green | green | **red** ×2 (path lost) |
| Ω plate, fins on the layer below (`[ArachneFoldBack175]`) | green | **red** (7.446 mm, mirror (1, 1)) | green | green |
| Ω plate, fin tips overhanging 0.5 to 7 mm | green | **red** ×8 | green | green |
| `[ArachneFoldBack175Clipper]`, `[ArachneStubs177]`, `[ArachneInnerCorner176]`, `[ArachneOrderE17]` | green | not run | not run | not run |

The cases that stay green without the shear (the reversed chamfered path and the retrace) are ones Clipper alone also
gets right. They guard against the shear breaking a path that was right before.

`scripts/check_cases.cpp` runs the same cases outside the test suite, with `clip_extrusion` copied verbatim and the
k list as a parameter. `results/check_cases.txt` gives the same red/green and the pieces Clipper returns. It also
lists the width error at the cut, which is the same on the reversed path.

## Width at the cut

At the cuts x = −9, −7, −5 and −2 of the tip path, the interpolated width is off by:
- 0.000067, 0.000087, 0.000123 and 0.000309 mm on head;
- 0.000134, 0.000174, 0.000246 and 0.000614 mm with master's clipping, computed from `ZFillFunction`.

The test allows 1e-3 mm, so the margin is about 3. The cause is pre-existing: Clipper calls `ZFillFunction` with
`pt.z() == 0`, so the 3D distance from the start of the edge includes the start width (0.5 mm here). `t` comes out
too large by about w² / (2 d L). A follow-up in #996 can compute `t` from x and y only.
