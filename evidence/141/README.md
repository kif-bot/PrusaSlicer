# #141: Extra perimeters on overhangs replace a bridge with a concentric fill

Triage on master `01f85b6718`. The project (`i141-extra_perimeters_on_overhangs`, an Ender 3 profile) is sliced with the XL profile plus `--perimeter-generator classic --overhangs` and either `--extra-perimeters-on-overhangs` or `--no-extra-perimeters-on-overhangs`.

z 24.0, the ceiling of a closed box, anchored on all four walls:
- off: 4388 mm of `Bridge infill`;
- on: 4416 mm of `Overhang perimeter` in concentric loops, no bridge infill.

`sheets/z24.png`: on (left), off (right).

Lengths count the arc moves (G2/G3) by their arc length (`../e15-corpus/tools/roles_arc.py`). The first version of this note counted only G1 moves and gave slightly lower lengths.
