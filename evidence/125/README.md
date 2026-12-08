# #125: avoid crossing perimeters suppresses the wipe

Evidence for the PR of #125 (epic #14), head `6f4bce8349` on master `9aad4e85e6`. The owner chose
option A: wipe on every retraction when *Wipe while retracting* is on, whatever the travel path.

## Tests

`tests/fff_print/test_avoid_crossing_perimeters.cpp`, "Avoid crossing perimeters does not drop
the wipe of a retraction". It slices a 20 mm cube with wipe on, 0 % before wipe and a retraction
at every travel over 2 mm. It does this with avoid crossing perimeters off and on, and requires as
many retractions without a wipe in both. With straight travels, one retraction has no wipe path.

| file | content |
|---|---|
| `tests-master.txt` | master `9aad4e85e6` with the new test: fails, 64 of 196 retractions without a wipe with avoid crossing perimeters, 1 of 196 without |
| `tests-head.txt` | the head: `[AvoidCrossingPerimeters]` passes (1 of 196 in both), then the full ctest of a fresh build: 22/22 suites |

## G-code corpus

`corpus.sh <build-dir> <out-dir> <input-dir>` slices on the XL profile of the E14 corpus
(`evidence/127`):
- a 20 mm cube;
- the model of #126 (`acp126.stl`, made with `evidence/126/tostl.py`);
- the project of #128 (`holder128.3mf`).

The cube and #126 run with the profile as it is (wipe on, avoid crossing perimeters off), with
wipe and avoid crossing perimeters both on, wipe on and avoid off, and wipe off and avoid on. The
#128 project runs as it is and with both on.

`wipes.py` counts in each G-code the retractions (a run of retracting moves before the next
extrusion) and how many of them move the nozzle (wipe). Its output for master and the head is
`wipes.txt`:

| G-code | master: retractions without wipe | head |
|---|---|---|
| cube, wipe + avoid | 95 of 292 | 2 of 292 |
| #126, wipe + avoid | 5 of 54 | 2 of 54 |
| #128, wipe + avoid | 271 of 2777 | 1 of 2777 |
| every other row | as on the head | the same as with avoid off |

The retractions left without a wipe on the head are the same as with avoid crossing perimeters off.

`corpus-summary.txt` gives the line differences between master and the head for each G-code. The
time stamps, ids, `M73` progress lines and thumbnails are filtered out. Only the three rows with
both wipe and avoid crossing perimeters on change. All other G-code is identical, which also shows
that removing the unused wipe check (second commit) changes nothing else.

`corpus-cube-wipe-avoid.diff` is the diff of the cube. The changes are:
- the added wipe moves (`;WIPE_START`, the retracting `G1` moves, `;WIPE_END`) in place of the
  E-only retractions;
- the travels that start where the wipe ends;
- an estimated time 4 s longer (19m 6s → 19m 10s).
