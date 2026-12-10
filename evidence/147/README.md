# #147: Top solid infill in mid-air at 0 % infill

Triage on master `01f85b6718`, project `i147-TPUDuckNoInfillBugSample` with its own configuration.

Layer 161 (z 16.2): 1.7 mm of `Top solid infill` in two short lines, 1.5 mm inside the inner perimeter. The layer below has only perimeters there (0 % infill), so the lines have nothing under them.

`sheets/layer-161.png` (the layer below in grey).
