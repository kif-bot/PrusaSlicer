# #185: organic support coverage of the toad egg, 3.0 against 2.9.7

The model is the project from the upstream report (`prusa3d/PrusaSlicer#10223`): its mesh and its painted support
enforcers. The model is not included here.

The project's Ender 5 printer can't be loaded by 3.0 (#658). The project file was therefore changed in one value only,
`printer_model` set to `MK3S`, so that 3.0 loads it. Two setups were sliced:

1. **MK4 profile:**
   - 3.0 uses printer `Prusa MK4 0.4`, print `0.20mm SPEED @MK4 0.4` and material `Prusament PLA @MK4 0.4`.
   - The project's support settings are passed on the command line: organic, enforcers only, threshold 45°, contact
     distance 0.1 mm, no interface layers, branch diameter 2 mm, tip 0.8 mm, angle 40°/25°, top rate 15 %.
   - 2.9.7 is given the configuration of the 3.0 output (`mkini297.py`), so the bed (250 × 210 mm), speeds,
     perimeters, infill and support settings match.
2. **Project settings:** the project's own Ender 5 print settings, with the Ender 5 bed of 220 × 220 mm, on both
   versions.

Each setup was sliced in repeated runs: 3 on 3.0 and 2 on 2.9.7.

## Coverage (`coverage.py`, threshold 45)

The overhang of layer N is its filled cross-section minus layer N-1 grown by layer height / tan(45°). It is covered
where support lies within 1.2 mm in XY and was printed in the 0.45 mm below. The raster is 0.1 mm, and G2/G3 arcs are
split into chords.

| Setup | 3.0 | 2.9.7 |
|---|---|---|
| MK4 profile | 132.8 of 200.8 mm² (66.1 %) | 132.8 of 200.8 mm² (66.1 %) |
| Project settings | 133.8 of 189.7 mm² (70.5 %) | 133.8 of 189.7 mm² (70.5 %) |

- Every run gives the same numbers.
- The two versions print slightly different support paths: with the MK4 profile, 22093 mm on 3.0 and 22048 mm on
  2.9.7. They cover the same overhang area.
- Most of the uncovered overhang is below Z 10, and both versions print no support there.

The per-band numbers are in `coverage.txt`.

## Floating support (`floating2.py`, 1.5 mm, 0.45 mm)

| Setup | 3.0 | 2.9.7 |
|---|---|---|
| MK4 profile | 0.0 mm (3 runs) | not measured |
| Project settings | 0.5 mm (3 runs) | 0.5 mm (2 runs) |

The per-run numbers are in `floating.txt`.
