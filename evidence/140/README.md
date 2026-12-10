# #140: Bridge lines printed as external perimeter

Triage on master `01f85b6718`. The project (`i140-Prusa2.7.0bridgeissue`) slices to binary G-code with its own MK4 configuration, so it is sliced with the XL profile plus the settings that matter here (`--no-thick-bridges --perimeter-generator arachne --overhangs`; the project has 2 perimeters, 0.45 mm widths and 15 % infill, as the XL profile).

Layer 19 (z 3.8): four bars one extrusion wide span 58 mm each between pillars, with nothing below them on layer 18. On master they are `External perimeter`, 58 mm each, as in 2.9.7. The wider bars of layer 18 are `Overhang perimeter` and `Bridge infill`.

`sheets/layer-19.png`: 2.9.7 with the project's own configuration (left), master (right).
