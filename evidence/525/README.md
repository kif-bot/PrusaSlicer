# #525 Layer range settings: resize and pin like Override settings

Scripted GUI run under Xvfb (1600x1000, software GL), the same script on master 8e7238a5ff ("before") and on the E73 dialog stack ("after"). Geometry [x, y, w, h] in canvas pixels, read from the UI tree. Reproducer: [522/reproducer](../522/reproducer) (`run.sh <script> <out>` in the build environment). Scripts: `geom.py`, `drag.py` (recording in [523](../523)).

| step | before | after |
|---|---|---|
| open | [834, 289, 380, 439], fixed | [834, 281, 380, 455] |
| header drag by (-250, +60) | [834, 289, 380, 439] | [584, 341, 380, 455] |
| resize (min 350x300) | [834, 289, 380, 439] | [584, 341, 350, 375] → [504, 341, 550, 415] |
| pinned, closed, reopened | not available | [684, 321, 420, 435] → [684, 321, 420, 435] |
