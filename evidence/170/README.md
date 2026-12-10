# #170: a height range with a layer height overrides the variable layer height profile

Commit under test: `ed4889e9ef` (branch `epic/170-ranges-over-vlh`, based on master `6503a3ded6`). Round 1 was `de37ceaabe`; the review round 1 fixes are below in "Round 2".
Owner decision (E18): B, the range wins inside its z span, with smooth transitions at its edges.

## Rule
Inside a height range that sets `layer_height`, the layer height is the range height. Outside it, the
height changes linearly from the range height at the edge to the profile height 3 × max layer height
away (three layers of the maximum height, so at most a third of the difference per layer). Where the
transitions of two ranges overlap, the height goes linearly from one range height to the other.
Ranges without a layer height keep the profile. The result is clamped to the min/max layer height.

## Tests
| Build | Runs | Result |
|---|---|---|
| master + the new slicing test | 3 | fails 3/3: layers inside the range are 0.1 mm, not 0.2 mm — `test-master.txt` |
| fix, slicing test | 3 | passes 3/3 — `test-head.txt` |
| fix, unit tests `[layer-height]` | 1 | 18 assertions in 4 test cases pass — `unit-head.txt` |
| fix, full ctest | 1 | 22/22 — `ctest-head.txt` |
| round 2 (`ed4889e9ef`), both slicing tests | 3 | pass 3/3 (125 assertions in 2 test cases) — `test-head-r2.txt` |
| round 2, unit tests `[layer-height]` | 1 | 29 assertions in 6 test cases pass — `unit-head-r2.txt` |
| round 2, full ctest | 1 | 22/22 |

## Corpus
Projects built by `scripts/mk170.py` from the #167 project (one box): a 0.1 mm variable layer height
profile and/or a height range at 5–10 mm with 0.3 mm (max layer height 0.3 mm, transition 0.9 mm).
`layer-heights.txt` lists print z:height for z 3.5–12; `layer-heights.png` plots the first project.

| Project | master (= 2.9.7, `evidence/18`) | fix |
|---|---|---|
| profile + range | 0.10 mm throughout (profile wins) | 0.10 → 0.11 → 0.13 → 0.16 → 0.20 → 0.24 → 0.29 → 0.30 into the range, 0.30 inside, 0.29 → 0.22 → 0.17 → 0.13 → 0.10 out of it |
| range only | 0.25 / 0.30 / 0.25 | identical G-code |
| profile only | 0.10 throughout | identical G-code |

Projects with both a profile and such a range slice differently from 2.x. Print test: needed
(`needs-print-test`): check the transitions for visible banding.

## GUI
`png/gizmo-head.png`: the profile + range project with the height range gizmo open (fix build). The
layer height bar on the left of the panel now shows the profile with the range applied: the range span
at 0.3 mm and the linear ramps on both sides. On master, the gizmo showed only the variable profile
when one existed, so the range did not appear in the bar.

## Round 2
Fixes of review round 1:
- **Touching ranges:** the height steps between two ranges that touch, and a short upper range gets its height.
- **Trimming:** every range trims the range above it, also one without a layer height.
- **Re-slicing:** with a profile, adding or removing a range layer height equal to the object's layer height now re-slices (`PrintApply.cpp`). There is a new slicing test for it.
- **Gizmos:** the variable layer height gizmo colors the layers as sliced. The height range gizmo clamps the displayed profile.

The corpus G-code sliced by round 2 is identical to round 1, except for the header: none of the corpus projects has touching ranges or a range without a layer height.
