# #228: changing the infill density has no effect (check)

Upstream report `prusa3d/PrusaSlicer#16240`, with a project attached to the upstream issue. The
project is not copied here; take it from the upstream issue.

## What the project contains
- The project's only object has its own `fill_density = 10%` in its object settings.
- The print settings have `fill_density = 15%`, and the tool print settings have 3% for all five
  tools. The reporter changed this 3% value, which is shown in the right-hand panel.

`fill_density` overrides in the order tool print → object → volume, so the object's 10% wins over
any value in the print and tool print settings.

## Check
`make-variants.py <project.3mf> <dir>` writes four variants of the project, changing only
`Metadata/PrusaSlicer3_project.json`:

| variant | object override | tool print value |
|---|---|---|
| A-as-is (the unchanged attachment) | 10% | 3% |
| B-tool-50 (what the reporter did) | 10% | 50% |
| C-no-object-override | removed | 3% |
| D-no-object-override-tool-50 | removed | 50% |

`run.sh <launcher binary>` slices each one with the PrusaSlicer 3.0 CLI of fork master
`c951518897` plus the #223 branch (which does not touch slicing): `--export-gcode -o X.gcode X.3mf`.
For each slice it prints:
- the `fill_density` line of the config block and the filament used;
- the filament extruded per feature type. This is the sum of the positive `E` values of G1/G2/G3
  moves, which are relative (M83), per `;TYPE:` section.

## Result (`result.txt`)
| variant | total filament used | internal infill extruded |
|---|---|---|
| A | 734.56 g | 110086.4 mm |
| B | 734.56 g | 110086.4 mm |
| C | 579.46 g | 51744.9 mm |
| D | 1566.22 g | 408133.8 mm |

- A and B give identical G-code figures: with the object override in place, changing the tool
  print value has no effect, as reported.
- Without the object override, the tool print value is used: 3% (C) and 50% (D) change the infill
  as expected.
- So the slicer behaves as designed, and the object's own 10% is what the user has to change.

Side observation: the `; fill_density` line in the G-code config block shows the tool print value
(3% in A, 50% in B), not the 10% the object is actually printed with.
