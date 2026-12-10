# #207 Max volumetric speed with the extrusion multiplier

## Corpus before/after
`cor207.sh` slices four models (20 mm cube, 6 mm cylinder, wedge, tube) with "Prusa MK4 0.4", "0.20mm SPEED @MK4 0.4" and four Prusament materials, each with the profile's arc fitting and with arc fitting disabled (`-noarc`, used for the flow numbers):

| material | extrusion multiplier | filament max volumetric speed |
|---|---|---|
| Prusament PLA | 1 | 15 |
| Prusament PETG V0 | 1.04 | 10 |
| Prusament PETG Magnetite 40% | 1.09 | 14 |
| Prusament TPU 95A | 1.1 | 2.5 |

Before = base `330ddd5f00`, after = head. `cmpcorpus.py before after --flow` gives `corpus-compare.txt`: per file the number of differing lines, the maximum feed rate per `;TYPE:` role where it changed, and the maximum and 99th percentile of the volumetric flow of G1 extrusions longer than 0.5 mm (filament volume, so including the extrusion multiplier).

Every changed region explained:
- PLA (multiplier 1): 3 differing lines in every file, the generation timestamp and two random ids in the metadata block. No G-code change.
- PETG V0, Magnetite, TPU (multiplier above 1): the flow of the capped moves goes from cap x multiplier to the cap: Magnetite max 15.26 -> 14.00 mm3/s (cap 14), V0 p99 10.40 -> 10.00 (cap 10), TPU p99 2.75 -> 2.50 (cap 2.5). Each move is explained by the paired check below; the per-role maxima above compare different moves and are only a summary.
- The remaining maximum of 12.83 mm3/s in several files is the purge line of the start G-code (role Custom, F800), which the slicer does not cap; it is the same before and after.
- The line counts change by a few lines: the `M73` progress lines (remaining time) move and change because the estimated time grows, and standalone feed-rate lines (`G1 F...`) appear or disappear where the capped speed now equals or differs from the speed of the neighbouring move. With the feed rates and the M73 lines removed, the files have the same moves.
- The tube with Magnetite and V0 is unchanged with the profile's cooling (3 metadata lines): the cooling slowdown keeps its short layers below the cap in both versions. Without cooling (`*-nocool-tube`) 12693 of its 12955 moves are capped and change; see the paired check below.

## Paired check, move by move
`pairf.py before after` pairs the extruding G1 moves of the `-noarc` files one to one (the files have the same moves, only F differs) and classifies each pair by its real volumetric flow (E x filament area / length x F, so with the multiplier) against the cap (the lower of `filament_max_volumetric_speed` and `max_volumetric_speed`). Output: `corpus-paired.txt`.

`cor207b.sh` adds a multiplier below 1 (Prusament PLA with `--extrusion-multiplier 0.85`, cap 15, `em085`) and runs PETG V0, Magnetite and the 0.85 PLA again with `--no-cooling` (`*-nocool`), on the base and the head.

Without the cooling slowdown (`*-nocool`) every extruding move is in one of these classes, and none is "other":
- unchanged;
- multiplier above 1: slower, now at the cap, was over it (V0 1473 of 3793 moves of the cube, Magnetite 1461, all of their capped perimeters and solid infill);
- multiplier 0.85: faster, now at the cap, was below it at cap x 0.85 (tube perimeters 6370 moves);
- multiplier 0.85: faster, was at cap x 0.85, now limited by the role speed below the cap (cube internal infill 2024 moves, F11054 -> F12000 = 200 mm/s);
- 2 to 4 moves of the start G-code purge line (role Custom), over the cap and unchanged in both versions.

With the profile's cooling (the original `-noarc` files and `em085-noarc`) the same classes appear, plus "other" moves in V0 and Magnetite: 0.2% to 1% faster, below the cap, all in layers which the cooling slowdown stretches to the minimum layer time (`slowdown_below_layer_time = 9`). The capped moves now take longer, so the cooling slows the other moves of the layer less. They disappear with `--no-cooling`. The 0.85 PLA has no such moves. Its tube, like the V0 and Magnetite tubes, is unchanged with cooling: the slowdown keeps those thin layers below the cap in both versions, and they change only with `--no-cooling`.

TPU tube: 49 external perimeter moves change by exactly 1 / 1.1 and stay 1.2% below the cap (2.72 -> 2.47 mm3/s). They are one move per layer (layers 2 to 50) with E 0.03684 mm per mm, while the other external perimeter moves have 0.03723: they are extruded with 1% less material than the path's cross-section, at the feed rate the cap gives for that cross-section. The offset is the same before (2.72 = 2.5 x 1.1 x 0.989) and after (2.47 = 2.5 x 0.989).

## Test
Head 2e55f68724 (round 2): the test runs the extrusion multipliers 1, 1.5 and 0.8 in each section.
- `before-unit-test-r2.txt`: on the base all three sections fail, at 1.5 (flow 3.0 against the cap 2) and at 0.8 (flow 1.6, the cap is not reached).
- `without-autospeed-hunk-test.txt`: the head with the automatic speed limit not divided by the multiplier fails only the automatic speed section at 0.8, so the test covers that hunk.
- `after-unit-test-r2.txt`: the head passes.
- `before-unit-test.txt`: the round 1 test on the base.

## Merge result
Head 2e55f68724 merged into master 701b134337 (merge `3dc928e048`): full build and ctest, 22/22 suites passed (`merge-result-ctest.txt`). Master has since gained only #793 (export name placeholder, slic3r-shared); `git merge-tree` with ca14416d59 is clean and touches no file of this PR.
