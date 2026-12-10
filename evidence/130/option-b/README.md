# #130 option B (#690): no retraction in a continuing spiral vase layer (PR #698)

The owner decided on #690 for option B. A spiral vase layer never retracts at its layer change. The exception is the first vase layer above the solid bottom layers. This must hold for any minimum travel, including 0, and for both normal and firmware retraction.

PR #698, rebased onto master `80209e5523` (with #689): commits `e4b2e17565` and `8d2bcc5684`. This is a fresh incremental build in the merge-result tree, and master sources are swapped in for the master rows.

| file | content |
|---|---|
| `ctest.txt` | full ctest: 22/22 |
| `tests.txt` | `[Shells]`, `[SpiralVase]`, `[retraction]`, `[AvoidCrossingPerimeters]` and `[Multi]` all pass. The `[SpiralVase]` tests of the PR fail with master sources (19 of 82 assertions) |
| `corpus.sh` | the corpus of `../option-a/corpus.sh`: the #130 bottle and a 20 mm cube. It uses the #130 profile with retract on layer change on and a minimum travel of 0, its 1.5 mm minimum-travel variant (`travel15`), and its firmware-retraction variant (`fw`) |
| `vase-reporter.json` | the reporter's configuration: the `fw` profile with *Retract on layer change* off (firmware retraction, minimum travel 0). It slices the bottle as `bottle-vase-reporter` |
| `vaselayers.py`, `vaselayers.txt` | per G-code: the vase layers, the retractions in the first vase layer, and the retractions in the other vase layers. `c698m` is master, `c698h` is the PR |
| `corpus-summary.txt` | the diff of each G-code, PR vs master, with the changed lines grouped by form |

## Result

In every row, the PR has exactly 1 retraction in the first vase layer and 0 in the other vase layers.

| G-code | master `80209e5523` (first / other vase layers) | PR |
|---|---|---|
| bottle, minimum travel 0 | 1 / 1245 | 1 / 0 |
| bottle, firmware retraction | 1 / 1245 | 1 / 0 |
| bottle, the reporter's configuration | 1 / 1245 | 1 / 0 |
| bottle, minimum travel 1.5 | 0 / 0 (#689) | 1 / 0 |
| cube, minimum travel 0 | 1 / 95 | 1 / 0 |
| cube, firmware retraction | 1 / 95 | 1 / 0 |

The `travel15` row gains the retraction of the first vase layer, which the owner's decision expects: with *Retract on layer change*, the first vase layer retracts as any layer does. Other than the removed retraction pairs (`G1 E-.8`/`G1 E.8`, or `G10`/`G11`), the G-code changes only in the feedrate of the vase layers (`F1506` to `F1498` on the bottle). The slowdown for the minimum layer time no longer counts the time of the dropped retraction.

The retraction of the first vase layer is not followed by its travel: the spiral vase filter drops the XY move to the spiral start. That predates #689 and #698 and is filed as #702.
