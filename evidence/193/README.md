# #193 Skirt material extruder selection (upstream `prusa3d/PrusaSlicer#12752`)

Base = master `d61f8241ca`. Head = `ffec1b4e5a` (branch `epic/21-skirt-support-extruder`).
Decision A on #193, scope A2: from the second skirt layer on, the whole skirt goes to the
"Support material/raft/skirt extruder" when support material is generated for the first object,
the extruder is not 0 and it prints on the layer. A raft alone does not count. Otherwise the skirt stays
split between the extruders of the layer, as on base. The first layer keeps the priming split.

## Test
`tests/fff_print/test_multi.cpp`, "With support, the skirt above the first layer uses the support
material/raft/skirt extruder". One build tree; the base run swaps in the base `GCode.cpp` only (the
other changed files, `Print.cpp`, `Print.hpp` and `PrintObject.cpp`, move an existing predicate and do not change behaviour).
- `test-head.txt`: head, all 1027 assertions pass.
- `test-base.txt`: base `GCode.cpp`, 198 of 1027 assertions fail: the section "The skirt extruder
  takes the whole skirt on the layers it prints" (`test_multi.cpp:847`, skirt extruder 1 and 2) and
  "Support on the first object" (`:906`). The "stays split" sections (no support, a raft alone,
  enforcers only without an enforcer, skirt extruder 0, support on the second object only) and the
  tool change counts pass on base as well, as they should.
- `ctest-head.txt`: full ctest of the head, 22/22 suites passed.

## Corpus
`scripts/gen.py` makes the projects from the issue's project, the public upstream attachment
`R50-R53_phonemount_LHD_ballmount-bossed-draft.zip` (not committed here), with two changes so that
3.0 loads it as the 5-tool XL: `printer_settings_id` and `printer_model` (`XLIS` -> `XL5IS`), and
ASCII G-code. The `t2h*` projects keep its printer and settings, replace the model by two boxes
(20 x 20 x 20 mm on extruder 1, 20 x 20 x 30 mm on extruder 2), set 2 skirt loops on every layer
(`skirt_height` 200, no draft shield) and vary the support:

| project | support | skirt extruder | expected | layers with another skirt tool | other differences |
|---|---|---|---|---|---|
| `i193` | enforcers only, painted enforcers (the issue's project, draft shield, interface extruder 2) | 1 | changes | 6 | 0 |
| `t2h` | off | 1 | unchanged | 0 | 0 |
| `t2h-wt` | off, wipe tower on | 1 | unchanged | 0 | 0 |
| `t2h-enf2` | enforcers only, no enforcer | 2 | unchanged | 0 | 0 |
| `t2h-raft2` | off, raft 3 layers | 2 | unchanged | 0 | 0 |
| `t2h-sup0` | everywhere | 0 | unchanged | 0 | 0 |
| `t2h-sup1` | everywhere (none needed) | 1 | changes | 99 | 0 |
| `t2h-sup2` | everywhere (none needed) | 2 | changes | 99 | 0 |

Each project was sliced by the CLI with the head and with the base `GCode.cpp` (`scripts/corpus.sh`).
- `corpus/ana-<project>.txt` (`scripts/ana.py`): per layer, the extruded E of the skirt per tool,
  base and head, for the layers whose skirt tool changed. "Other differences" compares, per layer,
  the number of tool changes, the tools that print, the E per role and tool outside the skirt, the
  order of the non-skirt roles and tools, and the skirt E total: 0 everywhere. E is summed from
  G1, G2 and G3 moves (arcs carry their E), relative or absolute E.
- `corpus/diff-<project>.txt`: the plain `diff` base vs head.
- `corpus/changed-layers.txt` (`scripts/hunks.py`): the diff lines per layer, without the M73
  progress lines and the metadata.

Unchanged projects (`t2h`, `t2h-wt`, `t2h-enf2`, `t2h-raft2`, `t2h-sup0`): the diff has 16 lines,
the timestamp, the `"time"` field, the random `config_id` and the random material ids of the
metadata. Nothing else differs: prints without support, with a raft alone, with enforcers only and
no enforcer, or with skirt extruder 0 are byte-identical to master apart from the metadata.

Changed projects, every difference:
- `i193`: the skirt (draft shield) of layers 59, 61, 63, 85, 87, 89 (0-based) is printed with T0
  (ASA, the skirt extruder) instead of T1 (PLA, the interface extruder that ended the previous
  layer), 9.54 mm of E each. T1 skirt E: 57.24 -> 0. The skirt is now printed at the start of T0's
  turn of the layer, after the support interface of T1, so the travels and wipes around it change
  on those layers. The interface then directly continues the role of the previous layer, so its
  `;TYPE` line is not repeated (`ana.py` carries the role over the layer change).
  The other lines are `M104.1` predictive preheat lines (same tools and temperatures, moved or with
  a slightly different time `P`) on the layers before the tool changes (54-58, 60, 62, 80-84, 86,
  88), M73 progress lines, identical lines that `diff` shows moved next to an M73 line (layers 224,
  317, 363, 406, 450), and the filament used summary at the end (layer 477). 12 tool changes on
  base and head.
- `t2h-sup1` / `t2h-sup2`: layers 1-99, where both extruders print, put both skirt loops on T0 /
  T1 instead of one loop each; layers 100-149 print with T1 only and are unchanged in tools; layer 0
  keeps one loop per extruder (the predictive preheat lines on layer 0 move, see
  `changed-layers.txt`). 101 tool changes on base and head.

## Single-layer excerpts (review r1 N5)
`excerpts/` holds one changed layer, base and head, cut from the corpus G-code from its `;LAYER_CHANGE` to the next one, and an outline with the `;TYPE` and tool lines of each (line numbers in the excerpt files).
- `i193-layer59-{base,head}.gcode` (0-based layer 59 of the issue's project, Z 12, draft shield). Base: the layer continues with T1 (PLA) from layer 58, prints the skirt (excerpt lines 23-65), the support interface (`;TYPE:Support material interface`, line 66), then `T0` (line 181), the support and the object. Head: the support interface comes first, continuing the role of layer 58, so its `;TYPE` line is not repeated (lines 1-134), then `T0` (line 135) and the skirt in ASA (line 149), then the same support and object regions.
- `t2h-sup2-layer5-{base,head}.gcode` (layer 5 of `t2h-sup2`, skirt extruder 2 = T1, both boxes printing). Base: one skirt loop with T1 (line 21), the T1 box, `T0` (line 160), the second skirt loop with T0 (line 174), the T0 box. Head: both skirt loops with T1 (lines 21-87), the T1 box, `T0` (line 188), the T0 box without a skirt. One tool change on both.

No hardware print test (`needs-print-test`).

## Merge result (master merges before merging the PR)
The branch merges master twice on top of the reviewed fix commit `ffec1b4e5a`, without changing it:
- `1155ba3cd3` merges master `018bf7cbe4`. Master (#771) added the same `PrintObject::is_support_generated()`; the merge keeps master's declaration, definition and `Print.cpp`, so the support alert, the vase check, the support spots warning and the skirt code call one function. The PR's diff against master is `GCode.cpp` and `tests/fff_print/test_multi.cpp` only, line for line the reviewed change.
- `f4ddde69c0` merges master `1b03eec937`, without conflicts.

`merge-result/` was produced on the `018bf7cbe4` merge (`1155ba3cd3`). `018bf7cbe4..1b03eec937` (#832, #842) touches none of the PR's files, so it was not built again.
- `ctest.txt`: full ctest, 22/22 suites passed.
- `test-head.txt`: the new test, 1027 assertions pass. `test-multi.txt`: `fff_print_tests "[Multi]"`, 2898 assertions in 21 test cases pass.
- `ana-i193.txt`, `diff-i193.txt`, `changed-layers.txt`: the issue's project, sliced with the merge and with master's `GCode.cpp` in the same build tree (same loader on both sides), analysed as above. Same result as against `d61f8241ca`: the skirt of layers 59, 61, 63, 85, 87, 89 moves from T1 to T0, T1 skirt E 57.24 -> 0, 12 tool changes on both sides, no other difference per layer; the rest of the diff is the travels around the moved skirt, the predictive preheat lines, M73, and the filament and time summary at the end.
