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
- PETG V0, Magnetite, TPU (multiplier above 1): the moves whose speed the volumetric cap limits are slower by the factor of the multiplier (e.g. Magnetite external perimeter F10200 -> F9466 = 10200 / 1.09 within rounding, TPU F1842 -> F1675 = / 1.1). The flow of those moves goes from cap x multiplier to the cap: Magnetite max 15.26 -> 14.00 mm3/s (cap 14), V0 p99 10.40 -> 10.00 (cap 10), TPU p99 2.75 -> 2.50 (cap 2.5). Moves not limited by the cap keep their speed (internal infill F9000/F6600, top solid F6000).
- The remaining maximum of 12.83 mm3/s in several files is the purge line of the start G-code (role Custom, F800), which the slicer does not cap; it is the same before and after.
- The line counts change by a few lines: the `M73` progress lines (remaining time) move and change because the estimated time grows, and standalone feed-rate lines (`G1 F...`) appear or disappear where the capped speed now equals or differs from the speed of the neighbouring move. With the feed rates and the M73 lines removed, the files have the same moves.
- The tube with Magnetite and V0 is unchanged (3 metadata lines): the cap does not bind on its thin walls.

## Test
`before-unit-test.txt`: the new test case "The max volumetric speed limits the flow including the extrusion multiplier" on the base. Head: `fff_print_tests` passed in the full ctest.
