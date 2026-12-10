# #140: Bridge lines printed as external perimeter

Triage on master `01f85b6718`. The project (`i140-Prusa2.7.0bridgeissue`) slices to binary G-code with its own MK4 configuration, so it is sliced with the XL profile plus the settings that matter here (`--no-thick-bridges --perimeter-generator arachne --overhangs`; the project has 2 perimeters, 0.45 mm widths and 15 % infill, as the XL profile).

Layer 19 (z 3.8): four bars one extrusion wide span 58 mm each between pillars, with nothing below them on layer 18. On master they are `External perimeter`, 58 mm each, as in 2.9.7. The wider bars of layer 18 are `Overhang perimeter` and `Bridge infill`.

`sheets/layer-19.png`: 2.9.7 with the project's own configuration (left), master (right).

## Cause
The bars of layer 19 rest on bars of layer 18 with a V cross-section: layer 18 (z 3.6) is sliced at z 3.5, where the bar is 0.031 mm wide, and layer 19 at z 3.7, where it is 0.431 mm wide, one extrusion. Arachne doesn't print a feature thinner than `min_feature_size` (25 % of the nozzle, 0.1 mm), so layer 18 has nothing printed under the bar. The sliver is still in the lower slices, though. `PerimeterGenerator` detects overhangs against the lower slices grown by half the nozzle diameter (`lower_slices_polygons_cache`). The grown 0.031 mm sliver covers the whole bar, so the bar counts as supported and is printed as `External perimeter`, at full speed and without the overhang cooling.

The classic generator drops these bars from layer 19 entirely, because they are thinner than its perimeters, so the issue is Arachne's.

2.9.7 gives the same as master (`sheets/layer-19.png`), so this is new behaviour, not parity.

## Fix
Branch `epic/16-overhangs-over-unprinted`, head `0a79c4eb36` (on master `0f0072fd7f`). The tests and the corpus below ran on the same change on master `6602255a79` (after #777); `rebased/` holds the tests on the head.

Before growing them, the lower slices used for overhang detection are opened by half `min_feature_size`, resolved as `Arachne::WallToolPaths` does (a percentage of the smallest nozzle diameter). This is `offset2(lower, -mfs/2, mfs/2 + nozzle/2)` in place of `offset(lower, nozzle/2)`, in a helper `lower_slices_for_overhangs` used by both generators.

Only the overhang-detection cache changes; no other consumer of the lower slices is touched. That cache feeds:
- the overhang classification of perimeters (`traverse_loops_classic`, `traverse_extrusions`);
- the anchors of `generate_extra_perimeters_over_overhangs` (#777), called from `process_arachne` and `process_classic`.

## Tests
`tests/fff_print/test_perimeters.cpp`, "A perimeter resting only on a part too thin to print overhangs", Arachne. Two posts 60 mm apart, joined by a bar with a diamond cross-section 2 mm wide and high. The test measures the perimeters of layer 6.4 over the gap.
- The layer below holds a 0.03 mm sliver: the bar must be an overhang perimeter. Fails on master (60 mm of perimeters, 0 mm of overhang perimeters).
- The layer below holds a 0.13 mm sliver, just above the minimum feature size, which Arachne prints: the bar must stay mostly a plain perimeter. This guards the threshold. It fails on a variant that opens by 1.5 times the minimum feature size (`test-on-wider-opening.txt`: 0 mm of perimeters, 59.6 mm of overhang perimeters).
- The layer below holds a printed line, 0.43 mm: a plain perimeter (a guard).

Transcripts, each built with the test of the head:
- `test-on-master.txt`: 2 of 6 assertions fail;
- `test-on-wider-opening.txt`: 2 fail;
- `test-on-head.txt`: 6 pass;
- `perimeters-tests-on-head.txt`: `[Perimeters]`, 415 pass;
- `bridging-tests-on-head.txt`: `[Bridging]`, 214 pass.

On the head rebased onto `0f0072fd7f` (`rebased/`): the scenario 6 pass, `[Perimeters]` 415, `[Bridging]` 214, ctest all 22 test suites pass.

## G-code corpus
The 54 models of the E15 corpus (`../e15-corpus/`), sliced with the XL profile, `--overhangs --arc-fitting disabled`, master `6602255a79` against the head. `i135` and `i148` fail to slice with this profile on both.

`--overhangs` (`changed-files-overhangs.txt`), 10 of 108 G-code files change:

| Model | Classic | Arachne |
|---|---|---|
| `i140-Prusa2.7.0bridgeissue` | unchanged | +238 mm overhang perimeter (z 3.8, the bars of this issue) |
| `i156-Soap_Stand` | unchanged | +132 mm (z 2.8 and 7.8) |
| `i151-pi3b-hextop` (STL and 3MF) | +1 / +11 mm | +32 / +42 mm |
| `i159-TestModels` | +2 mm | +3 mm |
| `i160-SWSpacerRevB`, `i160-03chamferaddedSWSpacerRevB` | unchanged | +1 mm each |

In every case, `External perimeter` is reclassified as `Overhang perimeter`, and the total length doesn't change. `sheets/i140-z3.8.png`: master left, head right, overhang perimeters in red.

`--overhangs --extra-perimeters-on-overhangs` (`changed-files-extra-perimeters.txt`), which shows the effect on the bridge anchors of #777: 14 of 108 change. Besides the files above, the change is in `i131-BridgeTestQuad` z 2.6, a ring of bridged segments resting on thin bars:
- Classic: 0 → 1067 mm of bridge infill. On master the whole ring had overhang perimeters; on the head four segments are bridged.
- Arachne: 1164 → 714 mm. Three segments that were bridged get overhang perimeters.

The anchors and the floating edge test of #777 are computed from these lower slices. Without the slivers of the thin bars, the verdict of several segments changes, in opposite directions for the two generators. The results of the two generators move closer together, but they still differ. I haven't traced each segment's verdict.

`sheets/i131-z2.6-classic.png`, `sheets/i131-z2.6-Arachne.png`: master left, head right, bridge infill in blue. The other changes are under 25 mm: `i136-Variera_Lid_bigger_2` (classic) and `i160-magnet_bar` (Arachne).
