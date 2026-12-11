# #879: Classic gap fill inside the last perimeter

Classic perimeters run one pass after the last perimeter to find the gaps inside it, unless gap fill is off or the
region has no infill. Since `5c25799d0f`, whether there is infill was read only from `params.perimeter_regions`.
That list holds only the other regions that share the slices, so for an object with one region it is empty, and
the pass was always skipped. With two perimeters, walls of 1.75–2.05 mm lost the gap fill between their inner
perimeters.

The fix (`PerimeterGenerator::process_classic()`) reads the infill density of the region itself first, at its infill
extruder, as 2.9.7 did, keeps the loop over the other regions, and computes the flag once before the perimeter loop.

- **Base:** master `a7338c879c` with the new test (`ecfaef9f03`). **Head:** `51a7666e38`. Both built as `build/`.
  Review round 2 only added a `Fork-Issue` trailer to the commits (formerly `669991c3bf` and `e7fe1bbeb7`); the
  trees are unchanged, so the corpus below was not rerun.
- **2.9.7:** the Classic G-code of the E19 triage (`evidence/19-triage/`), built from the public tag `version_2.9.7`.
- **Settings:** MK3S 0.4 nozzle, `0.20mm QUALITY @MK3 0.4`, Generic PLA, arc fitting off, skirt off, centred at
  (125, 105). Exceptions are in `scripts/cases_879.txt`.
- All models are generated (`scripts/gen_models.py`). No reporter geometry is used.

## Tests

`tests/libslic3r/test_perimeters_gap_fill.cpp`, tag `[ClassicGapFill879]`:

- **A wall 1.75, 1.8, 1.9, 2.0 or 2.05 mm wide**, Classic, two perimeters, 15% infill, one region: gap fill must cover
  at least half of the gap the perimeters leave.
- **The same 1.9 mm wall with 0% infill:** no gap fill, as in 2.9.7, because the pass after the last perimeter
  is still skipped without infill.

| | result |
|---|---|
| base (`results/test_base.log`) | `test cases: 2 \| 1 passed \| 1 failed`, `assertions: 27 \| 17 passed \| 10 failed`: every width has 2 loops and no gap fill |
| head (`results/test_head.log`) | `All tests passed (27 assertions in 2 test cases)` |
| head, `ctest -j4` on `libslic3r_tests` and `fff_print_tests` (`results/ctest_head.log`) | `100% tests passed, 0 tests failed out of 2` |
| head `51a7666e38` (round 2, trailers only; `results/test_head_r2.log`, `results/ctest_libslic3r_r2.log`) | `All tests passed (27 assertions in 2 test cases)`; `ctest -j4` on `libslic3r_tests`: `100% tests passed, 0 tests failed out of 1` |

## Corpus (`results/compare_879.md`, `.json`)

16 cases, each sliced with Classic and with Arachne: the walls plate (as in the triage with 100% rectilinear, and
with the profile infill, at 0°, 5° and 45°), tubes, ring, square frame, hooks, tapered fin, wedge, bulge box, gear,
triangle lattice, D40 cylinder and necks.

- **Run-to-run variance:** two runs of the base binary give identical G-code in all 32 outputs. The comparison
  ignores only the date, the time estimates, and the random `id` and `config_id` of the embedded print metadata.
- **Arachne:** all 16 outputs are byte-identical before and after.
- **Classic, unchanged:** 6 of 16 (ring, square frame, hooks, bulge box, gear, cylinder).
- **Classic, changed:** 10 of 16. Every change adds gap fill inside the last perimeter:

| case | gap-fill runs | gap fill mm | other lengths that change |
|---|---|---|---|
| walls, 100% rectilinear | 147 → 286 | 2076.9 → 3927.8 | solid infill 1528.8 → 1347.1, top solid 201.9 → 189.8 |
| walls, profile infill (0°, 5°, 45°) | 147/140/140 → 286/279/279 | about +1850 each | solid and top solid infill, as above |
| tubes (0°, 5°) | 60 → 120 | 2119.8 → 4047.9 | solid infill 1539.4 → 1318.2 |
| tapered fin | 35 → 70 | 1050.0 → 2100.0 | internal infill 10579.1 → 10482.7, solid infill 2117.6 → 2207.3 |
| wedge | 20 → 40 | 90.5 → 180.9 | solid infill 179.3 → 164.6, top solid 25.5 → 24.7 |
| triangle lattice | 40 → 533 | 45.5 → 1637.9 | internal 634.5 → 575.9, solid 2285.5 → 2134.2, top solid 302.4 → 290.1 |
| necks | 208 → 632 | 171.5 → 442.5 | bridge 1468.3 → 1447.1; internal, solid and top solid infill slightly shorter; uncovered area 521.567 → 521.954 mm² |

Perimeters and external perimeters are unchanged in every case. The infill changes slightly where gap fill now
covers the gap and the infill area is reduced by it, as in 2.9.7. It is mostly shorter, but the tapered fin's solid
infill gets longer (2117.6 → 2207.3 mm). On the walls plate, solid layers
(`results/walls_layers.md`, z = 0.4 and 3.8) show this wall by wall: in the 2.00 and 2.05 mm walls, the 13 mm
solid-infill line becomes a 13.3 mm gap-fill line, exactly as 2.9.7 prints it.

## Walls plate against 2.9.7

`results/compare_879.md` (z = 2.0, per wall) and `results/compare_297.md` (all layers):

- **Gap fill:** the 1.75–2.05 mm walls get one 13.3 mm gap-fill line each, as in 2.9.7. All other walls are
  unchanged. Over all layers, gap fill is 3927.8 mm after the fix and in 2.9.7, against 2076.9 mm before.
- **Uncovered area, z = 2.0** (`results/uncovered_z2.md`, `scripts/uncovered.py`): 29.58 mm² before, 9.61 mm² after,
  6.72 mm² in 2.9.7. The 2.9.7 and base rows match the triage's `evidence/19-triage/results/metrics.csv`. The rest is the infill shortfall in
  the 2.10–2.50 mm walls, which is the same before and after this fix and is tracked in #887.
- **Wedge and triangle lattice** (same settings in the triage): gap fill after the fix is 180.9 and 1637.9 mm,
  against 180.9 and 1637.2 mm in 2.9.7.

The infill lengths still differ from 2.9.7 in all three cases, before and after the fix (#887).

## Reproduce

From a directory holding `models/` (written by `python3 -B scripts/gen_models.py models`) and `scripts/`:

```sh
GENS="classic arachne" CASES=scripts/cases_879.txt OUT=out879_before scripts/run30.sh <base>/build/src/slic3r-app-launcher/slic3r-app-launcher
GENS="classic arachne" CASES=scripts/cases_879.txt OUT=out879_rerun  scripts/run30.sh <base>/build/src/slic3r-app-launcher/slic3r-app-launcher
GENS="classic arachne" CASES=scripts/cases_879.txt OUT=out879_after  scripts/run30.sh <head>/build/src/slic3r-app-launcher/slic3r-app-launcher
cd scripts
python3 -B compare_879.py ../models ../out879_before ../out879_rerun ../out879_after compare_879.json compare_879.md <2.9.7 walls G-code>
python3 -B compare_297.py ../out879_before ../out879_after <2.9.7 G-code dir> compare_297.md
python3 -B walls_layer.py 0.4 1.65 2.25 before=<before walls G-code> after=<after walls G-code> 2.9.7=<2.9.7 walls G-code>
python3 -B uncovered.py ../models/walls_r0.json 2.0 before=<before walls G-code> after=<after walls G-code> 2.9.7=<2.9.7 walls G-code>
```

`gcode_metrics.py` (uncovered area) needs numpy, scipy and shapely.
