# #140: Bridge lines printed as external perimeter

Triage on master `01f85b6718`. The project (`i140-Prusa2.7.0bridgeissue`) slices to binary G-code with its own MK4 configuration, so it is sliced with the XL profile plus the settings that matter here (`--no-thick-bridges --perimeter-generator arachne --overhangs`; the project has 2 perimeters, 0.45 mm widths and 15 % infill, as the XL profile).

Layer 19 (z 3.8): four bars one extrusion wide span 58 mm each between pillars, with nothing below them on layer 18. On master they are `External perimeter`, 58 mm each, as in 2.9.7. The wider bars of layer 18 are `Overhang perimeter` and `Bridge infill`.

`sheets/layer-19.png`: 2.9.7 with the project's own configuration (left), master (right).

## Cause
The bars of layer 19 rest on bars of layer 18 with a V cross-section: layer 18 (z 3.6) is sliced at z 3.5, where the bar is 0.031 mm wide, and layer 19 at z 3.7, where it is 0.431 mm wide, one extrusion. Arachne doesn't print a feature thinner than `min_feature_size` (25 % of the nozzle, 0.1 mm), so layer 18 has nothing printed under the bar. The sliver is still in the lower slices, though. `PerimeterGenerator` detects overhangs against the lower slices grown by half the nozzle diameter (`lower_slices_polygons_cache`). The grown 0.031 mm sliver covers the whole bar, so the bar counts as supported and is printed as `External perimeter`, at full speed and without the overhang cooling.

The classic generator drops these bars from layer 19 entirely, because they are thinner than its perimeters, so the issue is Arachne's.

2.9.7 gives the same as master (`sheets/layer-19.png`), so this is new behaviour, not parity.

## Fix
Branch `epic/16-overhangs-over-unprinted`, head `62699b0582` (on master `0f0072fd7f`). `r1/` holds the tests and the targeted corpus on this head. The rest of this README (except the corrections marked r1) describes the first version, `0a79c4eb36`.

Before growing them, the lower slices used for overhang detection are opened by half `min_feature_size`, resolved as `Arachne::WallToolPaths` does (a percentage of the smallest nozzle diameter). The opened shape is used only when the opening leaves something out (a tolerance of 0.01 mm absorbs the rounding of the two offsets). A layer without parts too thin to print keeps exactly `offset(lower, nozzle/2)`, as on master. This is in a helper `lower_slices_for_overhangs` used by both generators.

First version (`0a79c4eb36`): `offset2(lower, -mfs/2, mfs/2 + nozzle/2)` on every layer. The opening moved the outlines of every layer by rounding, which flipped the anchors of #777 on models without slivers (see the r1 correction under the corpus).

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

`--overhangs --extra-perimeters-on-overhangs` (`changed-files-extra-perimeters.txt`), which shows the effect on the bridge anchors of #777: on the first version, 14 of 108 change. Besides the files above, the change is in `i131-BridgeTestQuad` z 2.6, a ring of bridged segments, and under 25 mm in `i136-Variera_Lid_bigger_2` (classic) and `i160-magnet_bar` (Arachne). `sheets/i131-z2.6-classic.png`, `sheets/i131-z2.6-Arachne.png`: master left, first version right, bridge infill in blue.

**Correction (r1).** These three changes did not come from slivers. The opening moved the outlines of every layer by rounding, and the verdicts of #777 flip on changes that small (follow-up #834). With the r1 head they are gone.

## r1: head `62699b0582`
Run on `0f0072fd7f` (`r1/`):
- the scenario: master 2 of 6 assertions fail (`test-on-master.txt`), first version and head 6 pass (`test-on-r0.txt`, `test-on-head.txt`);
- `[Perimeters]` 415 pass, `[Bridging]` 214 pass, ctest all 22 test suites pass;
- the 10 models the first version changed, sliced with master and the head, classic and Arachne, as above: with `--overhangs` (`changed-files-overhangs.txt`) and with `--extra-perimeters-on-overhangs` added (`changed-files-extra-perimeters.txt`), 9 of 20 G-code files change each time: the reclassifications of the table above, with the same lengths, except the 1 mm of classic `i151-pi3b-hextop` (3MF), which no longer changes. `i131`, `i136` and `i160-magnet_bar` no longer change either.

The full 54-model corpus was not re-run on r1: corpus sweeps are on hold while the build servers are short of memory. The 44 models the first version left unchanged are not expected to change: r1 only drops the rounding of the first version, and the opened shape is still used only where a sliver is removed.

