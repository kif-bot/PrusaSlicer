# #130 option B (#690): no retraction in a continuing spiral vase layer (PR #698)

The owner decided on #690 for option B. A spiral vase layer never retracts at its layer change. The exception is the first vase layer above the solid bottom layers. This must hold for any minimum travel, including 0, and for both normal and firmware retraction.

PR #698, head `4aede4bb62` (review round 3), on master `a877f71df9` (with #689 and #687). The build tree `1c734fb618` is the same as `git merge-tree a877f71df9 4aede4bb62`. This is a fresh incremental build, and master sources are swapped in for the master rows. The first version of this evidence (`7d0ede275f`) was built on master `80209e5523` without `4aede4bb62` and gave the same corpus counts.

| file | content |
|---|---|
| `ctest.txt` | full ctest: 22/22 |
| `tests.txt` | `[Shells]`, `[SpiralVase]`, `[retraction]`, `[AvoidCrossingPerimeters]` and `[Multi]` all pass. The single-vase-layer test fails without the `SpiralVase.cpp` fix of `4aede4bb62`: 2 retractions after the last extrusion instead of 1, because the ramp-down tail repeated the entry retraction. The `[SpiralVase]` tests of the PR fail with master sources (21 of 114 assertions) |
| `corpus.sh` | the corpus of `../option-a/corpus.sh`: the #130 bottle and a 20 mm cube. It uses the #130 profile with retract on layer change on and a minimum travel of 0, its 1.5 mm minimum-travel variant (`travel15`), and its firmware-retraction variant (`fw`) |
| `vase-reporter.json` | the reporter's configuration: the `fw` profile with *Retract on layer change* off (firmware retraction, minimum travel 0). It slices the bottle as `bottle-vase-reporter` |
| `vaselayers.py`, `vaselayers.txt` | per G-code: the vase layers, the retractions in the first vase layer, and the retractions in the other vase layers. `c698m` is master, `c698h` is the PR |
| `corpus-summary.txt` | the diff of each G-code, PR vs master, with the changed lines grouped by form (numbers replaced by N) |
| `corpus-excerpt-bottle-vase-len.txt` | the first lines of the literal diff of `bottle-vase-len`: per vase layer, the retraction pair is removed and the feedrate changes from `F1506` to `F1498` |

## Result

In every row, the PR has exactly 1 retraction in the first vase layer and 0 in the other vase layers.

| G-code | master `a877f71df9` (first / other vase layers) | PR |
|---|---|---|
| bottle, minimum travel 0 | 1 / 1245 | 1 / 0 |
| bottle, firmware retraction | 1 / 1245 | 1 / 0 |
| bottle, the reporter's configuration | 1 / 1245 | 1 / 0 |
| bottle, minimum travel 1.5 | 0 / 0 (#689) | 1 / 0 |
| cube, minimum travel 0 | 1 / 95 | 1 / 0 |
| cube, firmware retraction | 1 / 95 | 1 / 0 |

The `travel15` row gains the retraction of the first vase layer, which the owner's decision expects: with *Retract on layer change*, the first vase layer retracts as any layer does. Other than the removed retraction pairs (`G1 E-.8`/`G1 E.8`, or `G10`/`G11`), the added entry pair of the `travel15` row and the estimated printing time comments, the G-code changes only in the feedrate of the vase layers (`F1506` to `F1498` on the bottle, see the excerpt). The slowdown for the minimum layer time no longer counts the time of the dropped retraction.

The retraction of the first vase layer is not followed by its travel: the spiral vase filter drops the XY move to the spiral start. That predates #689 and #698 and is filed as #702.
