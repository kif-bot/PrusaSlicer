# #236: First-layer support missing under interface layers when a brim is on

## Result
Reproduced on master `d77966b7fb` and fixed by the PR for #236 (branch
`epic/25-first-layer-support-under-brim`). Not a 2.9.7 problem: 2.9.7 prints the first layer.

With a brim, `generate_raft_base` (`SupportCommon.cpp`) filters the first support layer. Since 3.0
it keeps only the islands that touch the *second base layer*. In the project of #236 (snug support,
the object 1 mm above the bed) the support is:
- the first layer, a base layer;
- two interface layers at 0.4 and 0.6 mm;
- the top contact at 0.8 mm.

The base layer at 0.4 mm exists but is empty. Every island failed the test, so the interfaces were
printed in the air.

The fix keeps an island when any support layer printed right above it overlaps it: base,
interface, base interface or top contact. Islands with nothing on top are still removed. When
nothing is removed, the first layer is left exactly as it was.

## Project of #236 (first layer, z 0.2)
| master | fix |
|---|---|
| ![before](before/i236-first-layer.png) | ![after](after/i236-first-layer.png) |

First-layer support: 0 mm on master, 2753 mm with the fix. The interface layers above it are
unchanged.

## Test
`tests/fff_print/test_support_material.cpp`, "SupportMaterial: Brim keeps the first layer under
interface layers". It calls `generate_raft_base` with a sliced object that has a brim and
synthetic support layers, the layout of #236:
- a 10x10 mm column with a first base layer, an empty second base layer, interfaces and a top
  contact;
- a stray first-layer island with nothing above it.

The column's first layer must stay and the stray island must go. It fails on master
(`master-test.txt`) and passes with the fix (`head-test.txt`).

## G-code corpus
`changed-layers.txt` compares the G-code layer by layer:
- the eight issue projects of epic #25 as saved;
- nine standard test models with snug, grid and organic support and a 5 mm outer brim;
- three of them also with support on the build plate only and a 3 mm brim.

Changed outputs:
- `issue-i236_bed1`: the fix, plus layer 1 reordered (it starts where the new first layer ends).
- `issue-i234` (layers 27–28), `issue-i236_bed2` (layer 35) and `extruder_idler-grid` (116
  layers): master itself is not deterministic there. Two master runs of the same file differ in the
  same layers. Three runs of `extruder_idler-grid` on master gave two different outputs, and the
  fix gives one of them every time.
- Everything else is identical.

Print test: not done (label `needs-print-test`). The change only restores the first layer that
2.9.7 prints.
