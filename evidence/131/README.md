# #131: Bridges between pillars do not run pillar to pillar (not reproducible)

Model: `BridgeTestQuad.stl`, attached upstream by a commenter (`prusa3d/PrusaSlicer#3414`); the model of the original 2019 report is not attached. Sliced with the XL profile (3.0 master `9aad4e85e6`: `0.20mm STRUCTURAL @XL 0.4`; 2.9.7: `0.20mm QUALITY @XL 0.4`, `Generic PLA @XL`, no skirt).

`BridgeTestQuad-z2.6-297-vs-master.png`, z 2.6, the bridge layer of the ring (blue: bridge infill; red: infill of the layer below). In both 2.9.7 and 3.0 master every long segment of the ring is bridged from pillar to pillar, along the segment. Only the shortest segments (about 6 x 4 mm) get lines that are not clearly along them, where the two directions give similar spans. The object is placed differently on the bed by the two versions.

The bridge-direction fixes of epic #15 (#684, #685) do not change this layer (`../e15-corpus/`, `../132/changed-layers.txt`). The behaviour reported upstream does not show on 2.9.7 or 3.0.
