# #348 Inner brim missing with several instances (`prusa3d/PrusaSlicer#13559`)

Fix: branch `epic/44-inner-brim-instances`, commit `2e5555e849` (`Fix #13559: Brim: Keep the inner brim of an object with several instances`).
Base: `master` `3eb457e631`. Release builds of base and head from the same tree, which differ only in
`src/libslic3r/src/libslic3r/Brim.cpp` (base = master's file, head = the fix).

## Root cause

`Brim.cpp`: `has_polygons_nothing_inside()` numbered the first-layer polygons instance by instance
(all ExPolygons of instance 0, then instance 1, ...), `inner_brim_area()` reads the flags ExPolygon by
ExPolygon (each ExPolygon for all instances). The orders agree only for one instance or one ExPolygon.
With several instances of an object that has an island inside a hole, the flags were read for the
wrong holes: the innermost hole lost its inner brim in every instance, and the hole that contains the
island was treated as innermost. The fix numbers the polygons in `has_polygons_nothing_inside()` in
the order `inner_brim_area()` uses.

## Unit test (`tests/fff_print/test_skirt_brim.cpp`, "Inner brim of an object with several instances")

Generated tube-in-tube mesh (D30/26 tube with a D14/10 tube in its hole), `brim_type outer_and_inner`,
brim width 3 mm, 1 and 2 instances placed 50 mm apart. Checks: brim inside the innermost hole of every
instance equals the single-instance value, total brim length of 2 instances equals 2 x single.

- base: [tests/new-test-base.txt](tests/new-test-base.txt): 3 failed assertions: innermost hole brim `0.0` vs `110.1` mm in both instances, total `1758.5` vs `2115.0` mm.
- head: [tests/new-test-head.txt](tests/new-test-head.txt): all 8 assertions pass.
- `[SkirtBrim]` tag: base 1 of 3 test cases failed (the new one), head all pass ([skirtbrim-base](tests/skirtbrim-base.txt), [skirtbrim-head](tests/skirtbrim-head.txt)).
- Full ctest on head: 22/22 suites passed ([tests/ctest-head-summary.txt](tests/ctest-head-summary.txt)).

## Corpus (CLI, base vs head)

Profiles `Prusa MK4 0.4`, `0.20mm SPEED @MK4 0.4`, `Prusament PLA @MK4 0.4`, text G-code. The generated
models come from [scripts/genmodels.py](scripts/genmodels.py) (`cube.stl` 10 mm cube, `tube.stl` D20/14,
`tube_in_tube.stl` D30/26 + D14/10). `duplo` and `oo` are the public attachments of
`prusa3d/PrusaSlicer#13559` (the duplo project and `oo.zip`), copied with
[scripts/prep3mf.py](scripts/prep3mf.py) `--mk4 [--instances N]`: the project printer (not a Prusa model,
which the 3.0 CLI cannot load) is replaced by the MK4, print settings untouched (brim width 3, separation 0.3,
`outer_and_inner` for duplo, `inner_only` for oo). Command lines: [scripts/run-corpus.sh](scripts/run-corpus.sh).
Metrics from [scripts/compare.py](scripts/compare.py) with [scripts/gana.py](scripts/gana.py); G2/G3 arcs are sampled
into points, so arc fitting does not distort lengths. Layer 0 is the only layer with brim.

| case | brim mm base | brim mm head | brim paths base / head | innermost holes base | head | hole between tubes base | head | non-brim extrusions equal | G-code equal |
|---|---|---|---|---|---|---|---|---|---|
| cube-default | 0.0 | 0.0 | 0 / 0 | - | - | - | - | yes | yes |
| cube-oi-n2 | 571.7 | 571.7 | 12 / 12 | - | - | - | - | yes | yes |
| tube-oi-n2 | 1280.0 | 1280.0 | 24 / 24 | - | - | - | - | yes | yes |
| tt-oi-n1 | 1189.9 | 1189.9 | 18 / 18 | 140.1 | 140.1 | 436.8 | 436.8 | yes | yes |
| tt-oi-n2 | 2109.2 | 2379.7 | 24 / 36 | 0.0 / 0.0 | 140.1 / 140.1 | 441.7 / 441.7 | 436.8 / 436.8 | yes | no |
| tt-oi-n3 | 3163.8 | 3569.6 | 36 / 54 | 0.0 / 0.0 / 0.0 | 140.1 / 140.1 / 140.1 | 441.7 / 441.7 / 441.7 | 436.8 / 436.8 / 436.8 | yes | no |
| tt-io-n2 | 883.3 | 1153.9 | 12 / 24 | 0.0 / 0.0 | 140.1 / 140.1 | 441.7 / 441.7 | 436.8 / 436.8 | yes | no |
| tt-oo-n2 | 1225.8 | 1225.8 | 12 / 12 | 0.0 / 0.0 | 0.0 / 0.0 | 0.0 / 0.0 | 0.0 / 0.0 | yes | yes |
| tt-nobrim-n2 | 0.0 | 0.0 | 0 / 0 | 0.0 / 0.0 | 0.0 / 0.0 | 0.0 / 0.0 | 0.0 / 0.0 | yes | yes |
| duplo-n1 | 2177.3 | 2177.3 | 30 / 30 | - | - | - | - | yes | yes |
| duplo-n3 | 5809.1 | 6520.4 | 41 / 89 | - | - | - | - | yes | no |
| oo-n1 | 1423.9 | 1423.9 | 14 / 14 | - | - | - | - | yes | yes |
| oo-n2 | 1848.1 | 2847.8 | 14 / 28 | - | - | - | - | yes | no |

Columns: total layer-0 brim length (mm) and number of brim paths; for the tube-in-tube cases the brim
length inside the innermost hole (r < 5 mm) and inside the hole of the outer tube (7 < r < 13 mm), per
instance; whether all non-brim extrusions are identical (sorted multiset of paths with coordinates); whether
the whole G-code is identical apart from the time stamps and the random UUIDs of the embedded config.

### Every changed output explained

- Unchanged (byte-identical apart from time stamps/UUIDs): single instance (`tt-oi-n1`, `duplo-n1`, `oo-n1`),
  several instances with one ExPolygon each (`cube-oi-n2`, `tube-oi-n2`), `outer_only` with 2 instances
  (`tt-oo-n2`: no inner brim is generated, the flags are not used), no brim (`cube-default`, `tt-nobrim-n2`).
- Changed: only objects with several instances and an island inside a hole, with an inner brim type
  (`tt-oi-n2`, `tt-oi-n3`, `tt-io-n2`, `duplo-n3`, `oo-n2`). In all of them only brim paths change; every
  non-brim extrusion is identical.
  - Tube-in-tube: on base every instance has `0.0` mm in the innermost hole and `441.7` mm in the hole of the
    outer tube (that hole was wrongly treated as innermost); on head every instance has exactly the
    single-instance values `140.1` and `436.8` mm. Totals become n x single: `tt-oi-n2` 2379.7 (2 x 1189.9 = 2379.8),
    `tt-oi-n3` 3569.6 (3 x 1189.9 = 3569.7). `tt-io-n2` (inner_only) gains 270.6 mm, the same change per hole: 2 x 140.1 mm in the innermost holes, 2 x 4.9 mm less in the holes of the outer tubes (rounded values).
  - `oo-n2`: 2847.8 = 2 x 1423.9 (base 1848.1: the inner 'O' had no brim in either instance).
  - `duplo-n3`: 6520.4 vs 3 x 2177.3 = 6531.9 (base 5809.1: the hole inside the cylinder had no brim in any instance).
    The remaining 11.5 mm are not a defect: the outer brims of the two right-hand instances meet at y of about 115 mm
    (reporter's arrangement, see the plot) and are clipped against each other; the same happens on base.

## Plots (layer 0, brim red)

| | base | head |
|---|---|---|
| tube-in-tube, 2 instances | ![](png/base-tt-oi-n2.png) | ![](png/head-tt-oi-n2.png) |
| reporter's duplo project, 3 instances | ![](png/base-duplo-n3.png) | ![](png/head-duplo-n3.png) |
| reporter's `oo` project, 2 instances | ![](png/base-oo-n2.png) | ![](png/head-oo-n2.png) |

Plots by [scripts/plot.py](scripts/plot.py) (matplotlib).
