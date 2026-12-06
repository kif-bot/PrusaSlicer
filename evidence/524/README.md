# #524 Modal dialogs: movable, content dialogs resizable (Effective values)

Scripted GUI run under Xvfb (1600x1000, software GL), the same script on master 8e7238a5ff ("before") and on the E73 dialog stack ("after"). Geometry [x, y, w, h] in canvas pixels, read from the UI tree. Reproducer: [522/reproducer](../522/reproducer) (`run.sh <script> <out>` in the build environment). Scripts: `geom.py`, `drag.py` (recording in [523](../523)).

| step | before | after |
|---|---|---|
| open | [565, 391, 380, 200], tabs fill the header, no drag area | [565, 391, 380, 200], drag area and maximize button |
| header drag by (-250, +60) | [565, 391, 380, 200] | [315, 451, 380, 200] |
| resize (min 300x150) | [565, 391, 380, 200] | [315, 451, 300, 150] → [235, 451, 500, 190] |
| maximize | not available | [315, 45, 899, 926] |

The dialog stays modal (owner decision 3).

## Review round 1: minimum width

The minimum width of Effective values is now the table width (one column per tool) plus the padding, with 300 fpx as the lower limit. A shrink with the grip stops there, so no tool column is cut off. Run: `r1.py` (`ONLY=mmu`) on the 5-slot test project `wipe_tower.3mf`, at the top of the E73 stack (56c4cfab1e), so the header shows the #541 title. The run opens the dialog for Perimeters. That key has no override history, so the dialog shows only its description, and the smallest size is the 300 fpx lower limit.

| step | after |
|---|---|
| open | [565, 380, 380, 200] |
| grip dragged far up and left | [565, 380, 300, 150] |

![](after/524-2-effective-values-narrowest.png)
