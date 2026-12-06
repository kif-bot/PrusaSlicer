# #524 Modal dialogs: movable, content dialogs resizable (Effective values)

Scripted GUI run under Xvfb (1600x1000, software GL), the same script on master 8e7238a5ff ("before") and on the E73 dialog stack ("after"). Geometry [x, y, w, h] in canvas pixels, read from the UI tree. Reproducer: [522/reproducer](../522/reproducer) (`run.sh <script> <out>` in the build environment). Scripts: `geom.py`, `drag.py` (recording in [523](../523)).

| step | before | after |
|---|---|---|
| open | [565, 391, 380, 200], tabs fill the header, no drag area | [565, 391, 380, 200], drag area and maximize button |
| header drag by (-250, +60) | [565, 391, 380, 200] | [315, 451, 380, 200] |
| resize (min 300x150) | [565, 391, 380, 200] | [315, 451, 300, 150] → [235, 451, 500, 190] |
| maximize | not available | [315, 45, 899, 926] |

The dialog stays modal (owner decision 3).
