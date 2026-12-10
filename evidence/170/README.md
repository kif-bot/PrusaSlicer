# #170: a height range with a layer height overrides the variable layer height profile

Commit under test: `f0d1ba6ee4` (branch `epic/170-ranges-over-vlh`, on master `03a39a4f18`). Round 3 was `c8192d7569`; the round 4 tests below ran on `129a453370`, which differs from `f0d1ba6ee4` only in a code comment and the commit message. Round 1 was `de37ceaabe` and round 2 `ed4889e9ef`, both on master `6503a3ded6`. The review fixes are below, in "Round 2", "Round 3" and "Round 4".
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

## Round 3
Fixes of review round 2:
- **Steps of the painted profile:** a step away from the ranges and their transitions is kept. Before, only one point was emitted per height, so a step became a ramp. For example, a profile painted from a 5–10 mm range at 0.3 mm, with the range then moved to 6–10 mm, sliced 0.20 → 0.30 mm below 5 mm instead of 0.2 mm. A new unit test covers this case and a step far from any range.
- **Variable layer height gizmo:** after Reset it clears the stored profile before redrawing. It uses the stored profile only if it is valid for the object height.

| Build | Result |
|---|---|
| round 2 rebased onto master `05f3d026e6` (merge-result), slicing tests 3 runs, ctest | 3/3; 22/22 |
| round 3 `c8192d7569` (on `03a39a4f18`), slicing tests 3 runs | 3/3 (125 assertions in 2 test cases) |
| round 3, unit tests `[layer-height]` | 45 assertions in 7 test cases pass |
| round 3, full ctest | 22/22 |
| round 3 corpus G-code compared with round 2 | identical, for all three projects |

The corpus profiles have no steps away from their ranges, so round 3 does not change them.

## Round 4
Fix of review round 3: when the painted profile steps exactly where a transition ends (3 × max layer height from a range edge), the transition zig-zagged between two ramps, one ending at each side of the step. A transition now ramps to the profile height on the side of its end that faces the range, and a sample at the very end of a transition counts as outside it, so the step stays a step and the ramp is one line.

| Build | Result |
|---|---|
| round 3 `c8192d7569` with the new unit test | fails, 4 assertions: 0.25 instead of 0.2 at 10.45 mm, and two heights at 4.55 and 10.45 mm — `unit-r3-new-test.txt` |
| round 4 `129a453370`, unit tests `[layer-height]` | 54 assertions in 8 test cases pass — `unit-head-r4.txt` |
| round 4, all `slic3r-biz-algorithms` tests | 91 test cases pass |
| round 4, slicing tests 3 runs | 3/3 (125 assertions in 2 test cases) |
| round 4, full ctest | 22/22 — `ctest-head-r4.txt` |
| round 4 corpus G-code compared with round 3 | identical, for all three projects |

The corpus profiles have no step at the end of a transition, so round 4 does not change them.
