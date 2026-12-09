# #133: Bridges between ribs run along the long side (not reproducible)

Model: the project `Saxhållare.3mf` attached upstream (`prusa3d/PrusaSlicer#13574`), sliced with its own configuration in 2.9.7 and in 3.0 master `9aad4e85e6`.

`Saxhallare-z16.89-297-vs-master.png`, z 16.89, the layer of the report (blue: bridge infill; red: infill of the layer below). In both versions the wedges between the ribs are bridged at 112–117 degrees, across the ribs, which run at about 30 degrees: the short direction. The two versions print this layer the same.

The bridge-direction fixes of epic #15 (#684, #685) do not change this model (`../e15-corpus/`). The behaviour reported upstream does not show on 2.9.7 or 3.0.
