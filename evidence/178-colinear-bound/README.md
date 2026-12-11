# #178: Arachne outer wall on long, gently curved sides

Before Arachne builds its skeleton, `removeColinearEdges()` in `Arachne/WallToolPaths.cpp` removes the outline
vertices where the outline turns by less than 0.005 rad. The rule looked only at the angle. On a long, gently curved
side every vertex qualified, so the chords grew to about 0.005 times the radius. From a radius of about 3.5 m the
outer wall left the model by more than Arachne's own simplification limit, `meshfix_maximum_deviation` (0.025 mm),
and at 20 m a 150 mm arc became a single chord.

The fix keeps a vertex that continues the outline forward if it lies further than `meshfix_maximum_deviation` from
the line through its neighbours. The angle rule and every constant stay as they were, and a near spike, where the
outline turns back, is still removed. The owner chose not to tie Arachne simplification to `gcode_resolution`
(#182 and #183 closed as wontfix); this change only enforces Arachne's own limit.

- **Base:** master `204ad33829` with the new tests (`67ce1b6c12`). **Head:** `2ae8fa6f07`. Both built as `build/`.
- **Settings:** MK3S 0.4 nozzle, `0.20mm QUALITY @MK3 0.4` (G-code resolution 0.0125 mm), Generic PLA, arc fitting
  off, skirt off, centred at (125, 105). Exceptions are in `scripts/cases_178.txt`.
- All models are generated (`scripts/gen_models.py`, `scripts/gen_arcs.py`). No reporter geometry is used.

## Tests

`tests/libslic3r/test_arachne.cpp`, tag `[ArachneArcDeviation178]`, default configuration, the outline simplified
to the G-code resolution first as the perimeter generator does:

- **A 150 mm bar whose top side is an arc of R = 4000 or 10000 mm** (0.3 mm facets): every sample of the outer
  wall on the arc side must be within 0.025 mm + 1 µm of the ideal bead centre line.
- **Guard:** the R = 1875 mm bar and a D40 cylinder (2048 facets) keep the outer walls they had on master
  (16 and 129 points).

| | result |
|---|---|
| base (`results/test_base.log`) | `test cases: 2 \| 1 passed \| 1 failed`, `assertions: 24 \| 22 passed \| 2 failed`: R = 4000 is 0.0440 mm off (8 points), R = 10000 is 0.0703 mm off (6 points) |
| head (`results/test_head.log`) | `All tests passed (30 assertions in 2 test cases)`: R = 4000 is 0.0112 mm off (12 points), R = 10000 is 0.0176 mm off (8 points) |
| guard, base and head | R = 1875 bar 16 points, 0.0231 mm; cylinder 129 points, 0.0120 mm |
| head, `ctest -j4` on `libslic3r_tests` and `fff_print_tests` (`results/ctest_head.log`) | `100% tests passed, 0 tests failed out of 2` |

## Arc-bar sweep (`results/compare_178.md`)

150 × 8 mm bars with a top side of radius R (`scripts/gen_arcs.py`), sliced with `scripts/sweep.sh`. Measured on
the external perimeter at z = 2.0, on the arc side away from the corners (|x − 125| < 70 mm), sampled every 0.02 mm
against the arc offset inwards by half the external perimeter width (`scripts/arc_dev.py`).

| R (mm) | longest arc segment before → after (mm) | max deviation before → after (mm) |
|---|---|---|
| 1000, 1500, 1875, 2500, 3000, 3250 | unchanged (byte-identical) | 0.0085, 0.0076, 0.0234, 0.0178, 0.0149, 0.0139 |
| 3500 | 26.85 → 26.55 | 0.0284 → 0.0281 |
| 3750 | 35.85 → 17.55 | 0.0460 → 0.0121 |
| 4000 | 36.15 → 17.55 | 0.0441 → 0.0113 |
| 5000 | 36.15 → 17.55 | 0.0351 → 0.0093 |
| 7500 | 73.43 → 36.15 | 0.0938 → 0.0236 |
| 10000 | 73.43 → 36.15 | 0.0702 → 0.0180 |
| 20000 | 148.20 → 36.15 | 0.1403 → 0.0090 |
| 50000 | 148.20 → 73.59 | 0.0561 → 0.0137 |

- **R = 3500** stays 0.028 mm off. Arachne now keeps its own step within 0.025 mm of the outline it receives, but
  that outline was already simplified to the G-code resolution before Arachne ran, so the two deviations add up.
  The longest chord, 26.55 mm, alone has a sagitta of 26.55² / (8 × 3500) = 0.025 mm against the arc. Getting the
  total under 0.025 mm would need a tighter bound than Arachne's own constant.
- **Classic** (R = 1875, 4000, 10000): the external perimeters are unchanged. R = 1875 is byte-identical. At
  R = 4000 and 10000 a few solid-infill moves change (`results/role_diff.md`), because the solid infill that ensures
  the vertical shell thickness (`FillEnsuring`) also runs Arachne's `WallToolPaths`, in Classic mode too.
- **Variance:** a second run of the head binary gives identical G-code for all 17 sweep outputs.

## Corpus subset (`results/compare_178.md`)

23 cases, each sliced with Classic and with Arachne: the #879 subset (the walls plate as in the triage and with
the profile infill at 0°, 5° and 45°, tubes, ring, square frame, hooks, tapered fin, wedge, bulge box, gear,
triangle lattice, D40 cylinder, necks) and the G-code resolution cases of the E19 work (the 150 mm long curve of R = 1876 mm at
G-code resolutions 0.00625, 0.0125, 0.025 and 0.0625 mm; the cylinder, gear and lattice at 0.0625 mm).

- **Run-to-run variance:** two runs of the base binary give identical G-code in all 46 outputs. The comparison
  ignores only the date, the time estimates, and the random `id` and `config_id` of the embedded print metadata.
- **Byte-identical before and after:** 44 of 46.
- **Changed:** the long curve with Arachne at G-code resolutions 0.00625 and 0.0125 mm. Only the solid infill of one
  layer (z = 3.0) changes, again through `FillEnsuring`; the perimeters are unchanged (`results/role_diff.md`).

## Reproduce

From a directory holding `models/` (`python3 -B scripts/gen_models.py models`), `models879/`
(`python3 -B scripts/gen_arcs.py models879 1000 1500 1875 2500 3000 3250 3500 3750 4000 5000 7500 10000 20000 50000`)
and `scripts/`:

```sh
GENS="classic arachne" CASES=scripts/cases_178.txt OUT=out178_before scripts/run30.sh <base>/build/src/slic3r-app-launcher/slic3r-app-launcher
GENS="classic arachne" CASES=scripts/cases_178.txt OUT=out178_rerun  scripts/run30.sh <base>/build/src/slic3r-app-launcher/slic3r-app-launcher
GENS="classic arachne" CASES=scripts/cases_178.txt OUT=out178_after  scripts/run30.sh <head>/build/src/slic3r-app-launcher/slic3r-app-launcher
scripts/sweep.sh <base>/build/src/slic3r-app-launcher/slic3r-app-launcher sweep178_before
scripts/sweep.sh <head>/build/src/slic3r-app-launcher/slic3r-app-launcher sweep178_after
python3 -B scripts/compare_178.py out178_before out178_rerun out178_after sweep178_before sweep178_after compare_178.md
python3 -B scripts/role_diff.py <before G-code> <after G-code>
```

`gen_models.py`, `gen_arcs.py` and `arc_dev.py` need numpy (`gen_models.py` also shapely).
