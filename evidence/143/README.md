# #143: Perimeters instead of a bridge over a hole made by a negative volume

Triage on master `01f85b6718`. The project (`i143-perimetersAndBridges`) uses a printer that 3.0 has no profile for, so it is sliced with the XL profile plus `--perimeters 8` (the project's count).

The first layers over the two holes (z 9.4 and 10.0):
- 2.9.7: concentric `Overhang perimeter` loops over both holes, as in the report;
- master: `Bridge infill` over both holes (620 and 592 mm).

`sheets/z9.4-z10.png`: 2.9.7 with the project's own configuration (left), master (right). The straight chords on master are arc moves (G2/G3) drawn as lines by the plotting tool.

Lengths count the arc moves (G2/G3) by their arc length (`../e15-corpus/tools/roles_arc.py`). The first version of this note counted only G1 moves and gave slightly lower lengths.
