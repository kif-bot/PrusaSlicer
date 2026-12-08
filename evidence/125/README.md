# #125: avoid crossing perimeters suppresses the wipe

Evidence for PR #686 of #125 (epic #14). The head `d97102540b` builds on the #127 PR #663 (head
`fa53a91300` on master `9aad4e85e6`). The owner chose option A: wipe on every retraction when *Wipe
while retracting* is on, whatever the travel path.

The PR depends on #663. A wipe that does the whole retraction lost the extra length of the
de-retraction (#127). This PR adds wipes to travels inside the object, which used to retract
without one, so without #663 it would extend that loss to them (review round 1).

## Tests

`tests/fff_print/test_avoid_crossing_perimeters.cpp`:
- "Avoid crossing perimeters does not drop the wipe of a retraction". A 20 mm cube with wipe on,
  0 % before wipe and a retraction at every travel over 2 mm, sliced with avoid crossing perimeters
  off and on. Both must have the same number of retractions and as many retractions without a wipe.
  With straight travels, one retraction has no wipe path.
- "A wipe inside the object with avoid crossing perimeters de-retracts the extra length". The same
  cube with avoid crossing perimeters on, a 0.8 mm retraction done entirely by the wipe and a 0.2 mm
  extra. Every de-retraction must be the retracted length plus 0.2 mm.

| file | revision | wipe test | extra length test |
|---|---|---|---|
| `tests-head.txt` | head `d97102540b` | pass | pass |
| `tests-no127.txt` | the head without the #127 changes | pass | fails, 194 of 197 assertions (`0.8 == Approx(1.0)`) |
| `tests-base663.txt` | #663 head `fa53a91300` | fails | pass |
| `tests-master.txt` | master `9aad4e85e6`, round 1 (wipe test only) | fails, 64 of 196 retractions without a wipe against 1 | — |

`tests-head.txt` also has `[retraction]` (all pass) and the full ctest of the head: 22/22 suites.

## G-code corpus

`corpus.sh <build-dir> <out-dir> <input-dir>` slices on the XL profile of the E14 corpus
(`evidence/127`). Its header says where the two inputs come from:
- a 20 mm cube;
- the model of #126 (`acp126.stl`);
- the project of #128 (`holder128.3mf`).

The cube and #126 run four ways:
- with the profile as it is: wipe on, avoid crossing perimeters off;
- with wipe and avoid crossing perimeters both on;
- with wipe on and avoid off;
- with wipe off and avoid on.

The #128 project runs as it is and with both on. The script exits non-zero if a slice fails.

The base is the #663 head `fa53a91300`, so the comparison shows this PR's change only.

`wipes.py` counts in each G-code the retractions (a run of retracting moves before the next
extrusion) and how many of them move the nozzle (wipe). `wipes.txt` has its output:

| G-code (wipe and avoid crossing perimeters on) | base: retractions without wipe | head |
|---|---|---|
| cube | 95 of 292 | 2 of 292 |
| #126 | 5 of 54 | 2 of 54 |
| #128 | 271 of 2777 | 1 of 2777 |

The other rows do not change:
- with wipe on and avoid off, the head has the same counts as the base, and they equal those of
  the rows with both on;
- with wipe off nothing wipes, on either revision.

On the head, the retraction counts are the same as on the base in every row.

`corpus-summary.txt` gives the line differences between the base and the head for each G-code. The
time stamps, ids, `M73` progress lines and thumbnails are filtered out. Only the three rows with
both wipe and avoid crossing perimeters on change. Every other G-code is identical.

`corpus-cube-wipe-avoid.diff` is the diff of the cube. Its changed lines:
- the added wipes. The E-only retraction (`G1 E-.8 F2100`) becomes the part before the wipe, 80 % of
  it (`G1 E-.64 F2100`, the profile retracts 80 % before the wipe), then `;WIPE_START`, the
  retracting `G1 X Y E-` moves at the wipe speed (`G1 F19200`) that give the other 0.16 mm, and
  `;WIPE_END`. The total stays 0.8 mm;
- the travels that now start where the wipe ends. Their lift Z changes with the start position, by
  the ramp of the lift: e.g. `Z.505` to `Z.506` in the first diff hunk, `Z1.247` to `Z1.273` in the
  next;
- feed rates of extrusions that change by 1 mm/min (e.g. `G1 F1261` to `G1 F1262`). The wipes make
  each layer a little longer, so the cooling slowdown to the minimum layer time is a little smaller;
- the estimated time: 19m 6s to 19m 10s (normal mode).

The #128 project also gets wipes along arcs (`G2`, `G3`).

### The second commit

The corpus compares the base with the final head. It cannot separate the second commit, which
removes the unused wipe check, in the three changed rows. That commit changes no planned path:
- `AvoidCrossingPerimeters::travel_to()` still uses the line containment test to decide whether
  to plan inside the object;
- it still plans outside the object in world coordinates and translates back;
- it still replaces a path over the maximum detour with the direct line.

It removes only the computation of the discarded flag (`need_wipe()` and its polyline containment
test) and the parameters that fed it. The rows with avoid crossing perimeters on and wipe off are
identical between the base and the head, which supports this: they plan the same travels.
