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

The fix keeps an island when a support layer printed right on top of the first layer overlaps
it: a base, interface, base interface or top contact layer whose bottom is at the top of the
first layer. Support columns may have layers of different heights, so these layers may end at
different heights. Islands with nothing on top are still removed. When nothing is removed, the
first layer is left exactly as it was.

The first revision of the PR (`bef7d1e9d5`) took only the layers ending at the lowest height
above the first layer. That removed the first layer of a column whose next layer ends higher
(review r1). The fix `10798909b9` takes every layer starting on top of the first layer.

## Project of #236 (first layer, z 0.2)
| master | fix |
|---|---|
| ![before](before/i236-first-layer.png) | ![after](after/i236-first-layer.png) |

First-layer support: 0 mm on master, 2753 mm with the fix. The second layer has the same
extrusions (positions and E amounts) in another order, and from the third layer up the G-code is
identical to master (`layer-checks.txt`, `repeat-runs.txt`).

## Test
`tests/fff_print/test_support_material.cpp`, "SupportMaterial: Brim keeps the first layer under
interface layers". It calls `generate_raft_base` with a sliced object that has a brim and
synthetic support layers, four 10x10 mm squares on the first layer (0.2 mm):
- `under_interfaces`: an empty base layer at 0.4 mm, interfaces at 0.4 and 0.6 mm, the top
  contact at 0.8 mm (the layout of #236);
- `under_contact`: a top contact at 0.3 mm, 0.1 mm high;
- `under_base`: a base layer at 0.475 mm, 0.275 mm high;
- `stray`: only an interface at 0.8 mm, with a gap below it.

The first three must keep their first layer, the stray one must lose it.

| build | result |
|---|---|
| master `d77966b7fb` | 3 failures: all three columns lose their first layer (`master-test.txt`) |
| r1 `bef7d1e9d5` | 2 failures: only the column under the 0.3 mm contact keeps it (`r1-test.txt`) |
| fix `10798909b9` | passes (`head-test.txt`) |

All 22 ctest suites pass with the fix.

## G-code corpus
`changed-layers.txt` compares the G-code layer by layer, one run of master against one run of
the fix:
- the issue projects of epic #25 as saved (i233 crashes on load on both, a separate problem);
- nine standard test models with snug, grid and organic support and a 5 mm outer brim;
- three of them also with support on the build plate only and a 3 mm brim.

Changed outputs: `issue-i236_bed1` (the fix) and five outputs where master does not give the
same G-code every run. `repeat-runs.txt` lists, for each of them, the distinct results of
repeated runs of master and of the fix, hashed by `runhash.py`:

| output | master runs | fix runs |
|---|---|---|
| `issue-i236_bed1` | 7, all the same | 4, all the same; from the third layer up identical to master |
| `A_upsidedown-grid` | 4, two results | 4, the common master result 3 times, a third result once |
| `overhang-snug`, `overhang-snug-bp` | 4, two results | 4, the common master result every time |
| `issue-i230` | 4, two results | 4, both master results and a third one |
| `issue-i234` | 7, two results | 4, both master results |
| `issue-i236_bed2` | 7, two results, same extrusions in another order | 4, both master results |
| `extruder_idler-grid` | 15, two results | 4, the common master result; r1 also gave the rare one |

`issue-i230` has no brim, so the changed code does not run for it at all. The changed code only
touches the first support layer. Restoring a first support layer could still change the later
layers indirectly, through the numbering of support layers, which sets for example the
alternating fill angles of the grid pattern. The one result not also seen on master,
`A_upsidedown-grid` with the fix, has its first two layers identical to the common master result
and differs from layer 111 up, like the other master result (`layer-checks.txt`). It is
consistent with run-to-run variation, though that is not proven.

Repeated runs, the same settings as the corpus: `extruder_idler` and `A_upsidedown` with grid
support, `overhang` with snug support (also on the build plate only with a 3 mm brim), a 5 mm
outer brim otherwise, and the projects of #230, #234 and #236 as saved.

Print test: not done (label `needs-print-test`). The change only restores the first layer that
2.9.7 prints.
