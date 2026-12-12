# #224 policy, review round 1

Head c94de12ab9 ("Print: Check the first layer width over a raft, allow 1.5 times exactly") on 5995dc91a1.

- **Base:** `Print.cpp` and `DisplayStrings.cpp` of 5995dc91a1, with the head tests.
- Both were built in one Release build dir (`build`). Script: `scripts/job.sh`.

## Catch2 (`tests/fff_print/test_print.cpp`)

| test case | base (5995dc91a1) | head |
|---|---|---|
| Validation warns about an unusual layer height or extrusion width | 1 of 42 assertions fails | 42/42 |
| Validation allows a layer height of exactly 1.5 times the nozzle diameter | 16 of 16 fail | 16/16 |
| A layer height up to 1.5 times the nozzle diameter slices | 24/24 | 24/24 |
| Validation skips the widths of features not printed (#901) | 17/17 | 17/17 |

- **Validation:** the failing base assertion is the new raft case. Over a raft, a first layer width of 0.45 at a 0.5 layer height validates on the base. The head gives `InsufficientExtrusionWidth` on `first_layer_extrusion_width`. A width of 0.55 validates on both.
- **Exactly 1.5 times:** the nozzles are 0.15, 0.3, 0.35 and 0.6 mm, each at 1.5 times as layer height and as first layer height. On the base, 1.5 times the nozzle in double is below the typed value, so every case is an error.
- **Slicing:** this case now includes a raft with a first layer width (0.65) just above the layer height (0.6), for classic and Arachne. It slices on both; it is a control for the new check.

Full `ctest` on the head: 22/22 suites passed (`tests/head-ctest.log`).

## Command line

These runs slice a 20 mm cube with the MK4S 0.4 HF profiles over a raft (2 layers): layer height 0.6, first layer height 0.3, every width 0.7. Script: `scripts/run-cli.sh`; transcripts: `cli/base`, `cli/head`.

| first layer width | base | head |
|---|---|---|
| 0.5 (below the layer height) | warning, sliced | error: width too low, `first_layer_extrusion_width, layer_height` |
| 0.65 (above the layer height) | warning, sliced | warning, sliced |

On the base the 0.5 case sliced this cube without the `Flow::with_spacing()` exception. Whether it throws depends on whether the fill shrinks the spacing. The head refuses it by the rule of the decision: an extrusion width not above its layer height is an error.
